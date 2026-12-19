#!/bin/bash
set -o pipefail
export TERM=linux


sudo mount -o remount,max=4096 /dev/pts
BUILD_LOG=/media/lain/hdd/hollowos/build.log
# build-hollow.sh
#
# Fast by default (RAM-disk build, gzip squashfs + gzip initramfs, persistent
# xbps cache). Env switches:
#   RELEASE=1        use mklive's default xz/xz compression (slow, smallest ISO)
#   SQFS_COMP=<c>    squashfs compressor for fast builds (default: gzip)
#   INITRD_COMP=<c>  initramfs compressor for fast builds (default: gzip)
#                    NOTE: lz4 needs the `lz4` package inside the rootfs, which
#                    is not in PACKAGES, so it is not the default.

HOLLOW_DIR=/media/lain/hdd/hollowos
BUILD_TMP=/mnt/build
CACHE_DIR="$HOLLOW_DIR/mklive-cache"
FINAL_ISO="$HOLLOW_DIR/hollow-os-x86_64.iso"
TMP_ISO="$BUILD_TMP/hollow-os-x86_64.iso"

PACKAGES="
    xfce4
    xfce4-plugins
    xfwm4
    labwc
    xorg-server-xwayland
    wlr-randr
    xfce4-terminal
    kitty
    terminus-font
    cairo
    libdrm
    freetype
    freefont-ttf
    pam
    seatd
    arc-theme
    arc-icon-theme
    pipewire
    wireplumber
    NetworkManager
    apparmor
    firejail
    dnscrypt-proxy
    tor
    keepassxc
    bleachbit
    gnupg2
    macchanger
    wireguard-tools
    flatpak
    void-repo-nonfree
    void-repo-multilib
    void-repo-multilib-nonfree
    dialog
    git
    neovim
    htop
    bash
    zsh
    fish-shell
    cryptsetup
    parted
    rsync
    curl
    openssl
    util-linux
    xterm
    xinit
    xorg-minimal
    xf86-video-fbdev
    xf86-video-vesa
    xf86-video-amdgpu
    xf86-video-intel
    xf86-video-nouveau
    mesa
    mesa-dri
    setxkbmap
    dbus
    elogind
    polkit
    fastfetch
    Waybar
    kanshi
    wtype
    wdisplays
    gtk-layer-shell
    python3-gobject
    greetd
    cage
    grim
    slurp
    swappy
    mako
    swaybg
    libnotify
    wl-clipboard
    foot
    Thunar
    pavucontrol
    xfce4-taskmanager
    linux6.18-hollow-headers
    hde
    opendoas
    zfs-hollow
"

PKG_ARGS=()
for pkg in $PACKAGES; do
    PKG_ARGS+=(-p "$pkg")
done

# --- hollow kernel: local xbps repo with linux-hollow (our audited kernel) ---
# built from ~/void-packages (./xbps-src pkg linux6.18-hollow; pkg linux-hollow);
# copy the three .xbps files into hollow-repo/ and run: xbps-rindex -a hollow-repo/*.xbps
[ -f "$HOLLOW_DIR/hollow-repo/x86_64-repodata" ] || {
    echo "ERROR: $HOLLOW_DIR/hollow-repo is missing, copy it over from ~/rescue/hollowos/hollow-repo"; exit 1; }

# --- hde desktop: refresh the staged copy in rootfs-overlay -----------------
"$HOLLOW_DIR/stage-hde.sh" || { echo "ERROR: stage-hde.sh failed"; exit 1; }

# --- RAM-disk build dir: mount tmpfs only if not already mounted -------------
sudo mkdir -p "$BUILD_TMP"
if ! mountpoint -q "$BUILD_TMP"; then
    sudo mount -t tmpfs -o size=20G,mode=755 tmpfs "$BUILD_TMP" \
        || { echo "ERROR: could not mount tmpfs on $BUILD_TMP"; exit 1; }
fi
sudo rm -f "$TMP_ISO"

# --- sweep leaked build dirs out of RAM --------------------------------------
# hollow-post.sh chattr +i's $ROOTFS/etc/resolv.conf and leaves it that way, so
# mklive's exit trap ("rm -rf --one-file-system $BUILDDIR") fails with
# "Operation not permitted" and strands the whole ~4G rootfs. On the HDD that
# was only wasted disk; in tmpfs it is wasted RAM that accumulates until a
# later build dies in mkfs.ext4/cp looking like a hardware fault.
sweep_builddirs() {
    local d found=0
    for d in "$BUILD_TMP"/mklive-build.*; do
        [ -d "$d" ] || continue
        found=1
        sudo chattr -i "$d/image/rootfs/etc/resolv.conf" 2>/dev/null || true
        sudo rm -rf --one-file-system "$d" 2>/dev/null \
            || echo ">>> WARNING: could not remove leaked build dir $d"
    done
    [ "$found" = 1 ] && echo ">>> swept leaked mklive build dir(s) out of $BUILD_TMP"
    return 0
}
sweep_builddirs

# --- refuse to start without room in RAM -------------------------------------
# Measured peak for this package list is ~13.5G (rootfs + ext4 image + squashfs
# + ISO). Bail out early rather than OOM halfway through.
TMPFS_FREE_M=$(df -Pm "$BUILD_TMP" | awk 'NR==2 {print $4}')
if [ "${TMPFS_FREE_M:-0}" -lt 15360 ]; then
    echo "ERROR: only ${TMPFS_FREE_M}MB free on $BUILD_TMP, need ~15G."
    echo "       If this is a leftover mount, free it with:"
    echo "         sudo umount $BUILD_TMP"
    exit 1
fi
echo ">>> $BUILD_TMP: ${TMPFS_FREE_M}MB free"

# --- persistent xbps download cache ------------------------------------------
mkdir -p "$CACHE_DIR"

# --- compression: fast by default, RELEASE=1 -> mklive defaults (xz/xz) ------
if [ "${RELEASE:-0}" = "1" ]; then
    COMP_ARGS=()
    echo ">>> RELEASE=1: using mklive default compression (xz squashfs, xz initramfs)"
else
    COMP_ARGS=(-s "${SQFS_COMP:-gzip}" -i "${INITRD_COMP:-gzip}")
    echo ">>> fast build: squashfs=${SQFS_COMP:-gzip} initramfs=${INITRD_COMP:-gzip} (RELEASE=1 for xz)"
fi

# Timer starts here so the sudo password prompt isn't counted.
SECONDS=0

echo ""
echo ">>> NOTE: during package install you may see once:"
echo ">>>   dracut-install: Failed to find module 'zfs'"
echo ">>> That is expected. It comes from the kernel package's own dracut run,"
echo ">>> before hollow-post.sh runs depmod. The real initramfs is built at"
echo ">>> [9/13] and should NOT show that error. If [9/13] does, then it's a real problem."
echo ""
cd /media/lain/hdd/hollowos/void-mklive || exit 1
# mklive.sh ignores TMPDIR for its work dir (mktemp --tmpdir="$(pwd)"), but it
# has a built-in ROOTDIR hook for exactly this, so pass both.
# -c/-H both point at the cache: mklive's defaults already share one dir.
sudo env TERM=linux TMPDIR="$BUILD_TMP" ROOTDIR="$BUILD_TMP" ./mklive.sh \
    -a x86_64 \
    -k gb \
    -l en_GB.UTF-8 \
    -r "$HOLLOW_DIR/hollow-repo" \
    -v linux-hollow \
    "${PKG_ARGS[@]}" \
    -T "hollow linux" \
    -I /media/lain/hdd/hollowos/rootfs-overlay \
    -x /media/lain/hdd/hollowos/hollow-post.sh \
    -C "console=tty0 loglevel=3 rootdelay=5" \
    -c "$CACHE_DIR" \
    -H "$CACHE_DIR" \
    "${COMP_ARGS[@]}" \
    -o "$TMP_ISO" \
    2>&1 | tee "$BUILD_LOG"
BUILD_RC=${PIPESTATUS[0]}
BUILD_SECS=$SECONDS

# --- copy ISO out of RAM only if the build succeeded --------------------------
FINAL_RC=$BUILD_RC
if [ "$BUILD_RC" -eq 0 ] && sudo test -s "$TMP_ISO"; then
    echo ">>> Build OK. Copying ISO to $FINAL_ISO ..."
    if sudo cp -f "$TMP_ISO" "$FINAL_ISO"; then
        sudo rm -f "$TMP_ISO"   # free the RAM
        echo ">>> ISO written: $(ls -lh "$FINAL_ISO" | awk '{print $5, $9}')"
    else
        echo ">>> ERROR: copy failed. ISO is still at $TMP_ISO (lost on reboot!)"
        FINAL_RC=1
    fi
else
    echo ">>> BUILD FAILED (mklive exit code $BUILD_RC). Not touching $FINAL_ISO."
    [ "$BUILD_RC" -eq 0 ] && FINAL_RC=1
    echo ">>> If this looks like random segfaults / odd errors that vanish on rerun,"
    echo ">>> suspect the DDR4-3600 DOCP overclock: run memtester / MemTest86+ first."
fi

# --- timing -------------------------------------------------------------------
TOTAL_SECS=$SECONDS

# Reclaim RAM now, not on the next run (see sweep_builddirs above).
sweep_builddirs

# Timings are appended to the build log as well as printed, so they can be read
# back out of build.log after the fact.
{
    printf '>>> mklive build time: %dm %02ds\n' $((BUILD_SECS/60)) $((BUILD_SECS%60))
    printf '>>> TOTAL time (build + copy): %dm %02ds\n' $((TOTAL_SECS/60)) $((TOTAL_SECS%60))
    printf '>>> %s: %sMB free after build\n' "$BUILD_TMP" \
        "$(df -Pm "$BUILD_TMP" | awk 'NR==2 {print $4}')"
} | tee -a "$BUILD_LOG"
exit "$FINAL_RC"
