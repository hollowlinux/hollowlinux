#!/bin/bash
# hollow-post.sh — hollow linux post-install script for void-mklive
# hollowlinux.cc
set -e
ROOTFS="$1"

##
## BRANDING
##
rm -f "$ROOTFS/etc/os-release"
cat > "$ROOTFS/etc/os-release" << 'OSEOF'
NAME="hollow linux"
PRETTY_NAME="hollow linux"
ID=hollowos
ID_LIKE=linux
ANSI_COLOR="1;30"
HOME_URL="https://hollowlinux.cc"
SUPPORT_URL="https://hollowlinux.cc"
BUG_REPORT_URL="https://hollowlinux.cc"
OSEOF

cat > "$ROOTFS/etc/issue" << 'ISSEOF'
hollow linux -- hollowlinux.cc
ISSEOF

cat > "$ROOTFS/etc/motd" << 'MOTEOF'
  if nobody saw you, were you ever really there?
  https://hollowlinux.cc
MOTEOF

sed -i 's/Welcome to Void!/Welcome to hollow linux!/g' "$ROOTFS/etc/runit/1" 2>/dev/null || true
sed -i 's/Void Linux/hollow linux/g'                   "$ROOTFS/etc/runit/1" 2>/dev/null || true

rm -f  "$ROOTFS/etc/void-release"        2>/dev/null || true
rm -rf "$ROOTFS/usr/share/void"          2>/dev/null || true
rm -f  "$ROOTFS/usr/share/pixmaps/void"* 2>/dev/null || true
rm -rf "$ROOTFS/usr/share/doc/void"*     2>/dev/null || true
rm -f  "$ROOTFS/usr/lib/os-release"      2>/dev/null || true
ln -sf /etc/os-release "$ROOTFS/usr/lib/os-release"
find "$ROOTFS/var/db/xbps" -name "*void*" -delete 2>/dev/null || true

echo "hollow-live" > "$ROOTFS/etc/hostname"

##
## SYSCTL HARDENING
## (removed kernel.hidepid=2 — requires special fstab mount on 6.x kernels,
##  causes boot error. hidepid is set via fstab proc mount instead.)
##
mkdir -p "$ROOTFS/etc/sysctl.d"
cat > "$ROOTFS/etc/sysctl.d/99-hollow-hardening.conf" << 'SYSCTLEOF'
kernel.kptr_restrict=2
kernel.dmesg_restrict=1
kernel.printk=3 3 3 3
kernel.perf_event_paranoid=3
kernel.sysrq=0
kernel.kexec_load_disabled=1
net.core.bpf_jit_enable=0
kernel.unprivileged_bpf_disabled=1
net.core.bpf_jit_harden=2
kernel.unprivileged_userns_clone=0
kernel.core_pattern=|/bin/false
fs.suid_dumpable=0
kernel.yama.ptrace_scope=2
net.ipv4.tcp_syncookies=1
net.ipv4.tcp_rfc1337=1
net.ipv4.conf.all.rp_filter=1
net.ipv4.conf.default.rp_filter=1
net.ipv4.conf.all.accept_redirects=0
net.ipv4.conf.default.accept_redirects=0
net.ipv4.conf.all.secure_redirects=0
net.ipv4.conf.default.secure_redirects=0
net.ipv6.conf.all.accept_redirects=0
net.ipv6.conf.default.accept_redirects=0
net.ipv4.conf.all.send_redirects=0
net.ipv4.conf.default.send_redirects=0
net.ipv4.conf.all.accept_source_route=0
net.ipv4.conf.default.accept_source_route=0
net.ipv6.conf.all.accept_source_route=0
net.ipv6.conf.default.accept_source_route=0
net.ipv4.conf.all.log_martians=1
net.ipv4.conf.default.log_martians=1
net.ipv4.icmp_echo_ignore_broadcasts=1
net.ipv4.icmp_ignore_bogus_error_responses=1
net.ipv6.conf.all.accept_ra=0
net.ipv6.conf.default.accept_ra=0
net.ipv4.tcp_timestamps=0
net.ipv4.ip_forward=0
net.ipv6.conf.all.forwarding=0
kernel.randomize_va_space=2
fs.protected_symlinks=1
fs.protected_hardlinks=1
fs.protected_fifos=2
fs.protected_regular=2
SYSCTLEOF

##
## CORE DUMPS
##
cat >> "$ROOTFS/etc/security/limits.conf" << 'LIMEOF'
* hard core 0
* soft core 0
LIMEOF

##
## /etc/profile
##
cat >> "$ROOTFS/etc/profile" << 'PROFEOF'
umask 0077
export PATH=/usr/local/bin:/usr/bin:/bin
[ -f /etc/locale.conf ] && . /etc/locale.conf && export LANG LC_COLLATE
[ "$(id -u)" = "0" ] && unset HISTFILE && export HISTSIZE=0
trap 'history -c; history -w' EXIT
if [ -x /usr/local/bin/hollow-setup ] && [ -z "$HOLLOW_SETUP_DONE" ]; then
    export HOLLOW_SETUP_DONE=1
    export TERM=linux
    /usr/local/bin/hollow-setup
fi
PROFEOF

##
## "c" is a real program (rootfs-overlay/usr/local/bin/c), so it works in every shell
##
ln -sf doas "$ROOTFS/usr/bin/sudo"

##
## ZFS: load at boot, before sysctl sets kernel.modules_disabled=1
##
for kv in "$ROOTFS"/usr/lib/modules/*; do
    depmod -b "$ROOTFS" "$(basename "$kv")"
done
mkdir -p "$ROOTFS/etc/modules-load.d"
echo zfs > "$ROOTFS/etc/modules-load.d/zfs.conf"
# the ESP is FAT: the installer mounts it after boot, when modules_disabled=1 is
# already set, so vfat and its charset tables must be loaded before the lock
printf "vfat\nnls_cp437\nnls_iso8859_1\nnls_utf8\n" > "$ROOTFS/etc/modules-load.d/hollow-fat.conf"
# the installer always encrypts: dm-crypt is a module, so it must load before the lock too
echo dm-crypt > "$ROOTFS/etc/modules-load.d/hollow-crypt.conf"
# ext4 (/boot and root), xfs and btrfs are modules too: the installer mounts them after the lock
printf "ext4\nxfs\nbtrfs\n" > "$ROOTFS/etc/modules-load.d/hollow-fs.conf"
# iwd (wifi) talks to the kernel crypto API over AF_ALG: algif_* + cmac/ecdh/pkcs8 are modules and
# autoload is refused once modules_disabled=1, so they must be preloaded before the lock
printf "algif_hash\nalgif_skcipher\nalgif_rng\nalgif_aead\ncmac\necdh_generic\npkcs8_key_parser\n" > "$ROOTFS/etc/modules-load.d/hollow-crypto-api.conf"

##
## KERNEL MODULE BLACKLIST
##
mkdir -p "$ROOTFS/etc/modprobe.d"
cat > "$ROOTFS/etc/modprobe.d/hollow-blacklist.conf" << 'MODEOF'
install freevxfs /bin/false
install jffs2 /bin/false
install hfs /bin/false
install hfsplus /bin/false
install dccp /bin/false
install sctp /bin/false
install rds /bin/false
install tipc /bin/false
install n-hdlc /bin/false
install ax25 /bin/false
install netrom /bin/false
install x25 /bin/false
install rose /bin/false
install decnet /bin/false
install econet /bin/false
install af_802154 /bin/false
install ipx /bin/false
install appletalk /bin/false
install psnap /bin/false
install p8023 /bin/false
install p8022 /bin/false
install can /bin/false
install atm /bin/false
install firewire-core /bin/false
install firewire-ohci /bin/false
install firewire-sbp2 /bin/false
install thunderbolt /bin/false
MODEOF

##
## SSH
##
if [ -f "$ROOTFS/etc/ssh/sshd_config" ]; then
    cat > "$ROOTFS/etc/ssh/sshd_config" << 'SSHEOF'
Port 22
Protocol 2
PermitRootLogin no
PasswordAuthentication no
PubkeyAuthentication yes
AuthorizedKeysFile .ssh/authorized_keys
PermitEmptyPasswords no
X11Forwarding no
MaxAuthTries 3
ClientAliveInterval 300
ClientAliveCountMax 2
AllowAgentForwarding no
AllowTcpForwarding no
PermitTunnel no
DebianBanner no
SSHEOF
fi

cat > "$ROOTFS/etc/ssh/ssh_config" << 'SSHCEOF'
Host *
    HashKnownHosts yes
    IdentitiesOnly yes
    PasswordAuthentication no
    ChallengeResponseAuthentication no
    ServerAliveInterval 300
    ServerAliveCountMax 2
    VisualHostKey yes
SSHCEOF

##
## DNSCRYPT-PROXY
##
mkdir -p "$ROOTFS/etc/dnscrypt-proxy"
cat > "$ROOTFS/etc/dnscrypt-proxy/dnscrypt-proxy.toml" << 'DNSEOF'
listen_addresses = ['127.0.0.1:53']
max_clients = 250
ipv4_servers = true
ipv6_servers = false
dnscrypt_servers = true
doh_servers = true
require_dnssec = true
require_nolog = true
require_nofilter = true
force_tcp = false
timeout = 2500
keepalive = 30
log_level = 2
use_syslog = false
# do not wait on a port-53 probe: some networks (VPN kill-switches, strict firewalls) drop all
# outbound dns except their own, which stalled startup. probe over 443 instead.
netprobe_address = '1.1.1.1:443'
netprobe_timeout = 5
# no [sources] block on purpose: with no cached list, a failed download of the public-resolvers list
# is FATAL for dnscrypt-proxy at startup, so it crash-looped on any network that blocks outbound
# port 53 (it needs it to bootstrap raw.githubusercontent.com). static servers need no lookup.
# built-in doh servers, given by ip, so dnscrypt-proxy works with no bootstrap lookup and no
# source download. add more [static.'name'] stamps here if you want other servers.
[static]
  [static.'quad9-unfiltered']
  stamp = 'sdns://AgcAAAAAAAAACDkuOS45LjEwAA9kbnMxMC5xdWFkOS5uZXQKL2Rucy1xdWVyeQ'
  [static.'cloudflare']
  stamp = 'sdns://AgcAAAAAAAAABzEuMS4xLjEAEmNsb3VkZmxhcmUtZG5zLmNvbQovZG5zLXF1ZXJ5'
DNSEOF

# resolvconf rewrites resolv.conf from interface data and wiped the 127.0.0.1 line (leaving only
# its header). pin it to the local dnscrypt-proxy so a 'resolvconf -u' keeps the hardened resolver.
cat > "$ROOTFS/etc/resolvconf.conf" << 'RCEOF'
resolv_conf=/etc/resolv.conf
name_servers=127.0.0.1
resolv_conf_options=edns0
RCEOF

##
## NETWORKMANAGER
##
mkdir -p "$ROOTFS/etc/NetworkManager/conf.d"
cat > "$ROOTFS/etc/NetworkManager/conf.d/hollow.conf" << 'NMEOF'
[main]
connectivity-check-enabled=false
dns=none

[connection]
wifi.cloned-mac-address=random
ethernet.cloned-mac-address=random
connection.stable-id=${CONNECTION}/${BOOT}

[device]
wifi.scan-rand-mac-address=yes
NMEOF

cat > "$ROOTFS/etc/resolv.conf" << 'RESEOF'
nameserver 127.0.0.1
options edns0
RESEOF
chattr +i "$ROOTFS/etc/resolv.conf" 2>/dev/null || true

##
## APPARMOR
##
mkdir -p "$ROOTFS/etc/default"
cat > "$ROOTFS/etc/default/apparmor" << 'AAEOF'
APPARMOR=complain
AAEOF

##
## GRUB defaults (for installed system)
##
mkdir -p "$ROOTFS/etc/default"
cat > "$ROOTFS/etc/default/grub" << 'GRUBEOF'
GRUB_DEFAULT=0
GRUB_TIMEOUT=5
GRUB_DISTRIBUTOR="hollow linux"
GRUB_CMDLINE_LINUX_DEFAULT="quiet loglevel=0 slab_nomerge init_on_alloc=1 init_on_free=1 page_alloc.shuffle=1 pti=on randomize_kstack_offset=on vsyscall=none debugfs=off oops=panic mce=0 random.trust_cpu=off apparmor=1 security=apparmor spectre_v2=on spec_store_bypass_disable=on tsx=off mitigations=auto"
GRUB_CMDLINE_LINUX=""
GRUBEOF

##
## XFCE THEMING
##
mkdir -p "$ROOTFS/etc/xdg/xfce4/xfconf/xfce-perchannel-xml"
cat > "$ROOTFS/etc/xdg/xfce4/xfconf/xfce-perchannel-xml/xsettings.xml" << 'XFCEEOF'
<?xml version="1.0" encoding="UTF-8"?>
<channel name="xsettings" version="1.0">
  <property name="Net" type="empty">
    <property name="ThemeName" type="string" value="Arc-Dark"/>
    <property name="IconThemeName" type="string" value="Arc"/>
  </property>
</channel>
XFCEEOF

cat > "$ROOTFS/etc/xdg/xfce4/xfconf/xfce-perchannel-xml/xfwm4.xml" << 'XFWMEOF'
<?xml version="1.0" encoding="UTF-8"?>
<channel name="xfwm4" version="1.0">
  <property name="general" type="empty">
    <property name="theme" type="string" value="Arc-Dark"/>
  </property>
</channel>
XFWMEOF

##
## GREETD (for installed system — not used in live)
##
mkdir -p "$ROOTFS/etc/greetd"
cat > "$ROOTFS/etc/greetd/config.toml" << 'GREETEOF'
[terminal]
vt = 1
[default_session]
command = "tuigreet --time --greeting 'if nobody can find you, were you ever really there?' --cmd startxfce4"
user = "greeter"
GREETEOF

##
## LIVE USER
##
chroot "$ROOTFS" useradd -m -G wheel,audio,video,network,storage,optical,plugdev \
    -s /bin/bash anon 2>/dev/null || true
# (passwordless by design, doas is nopass) echo "anon:hollow" | chroot "$ROOTFS" chpasswd
# no password, so the screen locker would lock anon out of the live session
rm -f "$ROOTFS/etc/xdg/autostart/xfce4-screensaver.desktop" 2>/dev/null || true
echo "%wheel ALL=(ALL:ALL) NOPASSWD: ALL" > "$ROOTFS/etc/sudoers.d/wheel"
chmod 440 "$ROOTFS/etc/sudoers.d/wheel"
echo "permit nopass :wheel" > "$ROOTFS/etc/doas.conf"
chmod 0400 "$ROOTFS/etc/doas.conf"

mkdir -p "$ROOTFS/home/anon/Desktop"
cat > "$ROOTFS/home/anon/Desktop/hollow-installer.desktop" << 'DESKEOF'
[Desktop Entry]
Version=1.0
Type=Application
Name=install hollow linux
Comment=Install hollow linux to this machine
Exec=bash -c "xterm -e hollow-install"
Icon=system-software-install
Terminal=false
Categories=System;
DESKEOF
chmod +x "$ROOTFS/home/anon/Desktop/hollow-installer.desktop"

# bunnies :D (live user only: the installer excludes /home/anon)
BUNNY_SRC="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/bunnies"
if [ -d "$BUNNY_SRC" ]; then
    mkdir -p "$ROOTFS/home/anon/bunnies :D"
    cp -a "$BUNNY_SRC/." "$ROOTFS/home/anon/bunnies :D/"
fi
chown -R anon:anon "$ROOTFS/home/anon" 2>/dev/null || true

##
## XORG CONFIG — use modesetting (KMS), needed for GPU accel
##
mkdir -p "$ROOTFS/etc/X11/xorg.conf.d"
cat > "$ROOTFS/etc/X11/xorg.conf.d/10-hollow-video.conf" << 'XORGEOF'
Section "Device"
    Identifier "fallback"
    Driver     "modesetting"
EndSection
XORGEOF

##
## AUTOLOGIN tty1
##
mkdir -p "$ROOTFS/etc/sv/agetty-tty1/log"
# agetty-tty1/run is a symlink to ../agetty-generic/run, which tty2-6 share: writing through
# it overwrites the shared script, so all six getties autologin on tty1 and fight over it.
# remove the symlink first so this becomes tty1's own regular file.
rm -f "$ROOTFS/etc/sv/agetty-tty1/run"
cat > "$ROOTFS/etc/sv/agetty-tty1/run" << 'AGETTYEOF'
#!/bin/sh
# pam_elogind needs dbus + elogind up, else the login gets no session
# (no /run/user/N, polkit popup). wait up to 30s for login1 on the bus.
i=0
while [ $i -lt 60 ]; do
    loginctl list-sessions >/dev/null 2>&1 && break
    sleep 0.5
    i=$((i+1))
done
exec agetty --autologin anon --noclear tty1 linux
AGETTYEOF
chmod +x "$ROOTFS/etc/sv/agetty-tty1/run"

cat > "$ROOTFS/etc/sv/agetty-tty1/log/run" << 'AGETTYLOGEOF'
#!/bin/sh
exec vlogger -t agetty-tty1 -p daemon
AGETTYLOGEOF
chmod +x "$ROOTFS/etc/sv/agetty-tty1/log/run"

ln -sf /etc/sv/agetty-tty1 "$ROOTFS/etc/runit/runsvdir/default/agetty-tty1" 2>/dev/null || true

##
## CLEAR hollow-setup-done on each live boot
##
cat >> "$ROOTFS/etc/runit/2" << 'RUNITEOF'
rm -f /home/anon/.hollow-setup-done /root/.hollow-setup-done 2>/dev/null || true
RUNITEOF

##
## EXECUTABLES
##
chmod +x "$ROOTFS/usr/local/bin/hollow-setup"  2>/dev/null || true
chmod +x "$ROOTFS/usr/local/bin/hollow-install" 2>/dev/null || true

##
## RUNIT SERVICES
## dnscrypt-proxy intentionally excluded from live — it needs network first
##
# runit starts elogind; dbus must not activate a second one (orphan broke /run/user/1000)
rm -f "$ROOTFS/usr/share/dbus-1/system-services/org.freedesktop.login1.service" 2>/dev/null || true
for svc in NetworkManager dbus apparmor elogind; do
    if [ -d "$ROOTFS/etc/sv/$svc" ]; then
        # give each service its own log/run so its stdout/stderr gets
        # captured by vlogger instead of bleeding straight onto tty1
        # (this was corrupting the installer's dialog TUI mid-session)
        mkdir -p "$ROOTFS/etc/sv/$svc/log"
        cat > "$ROOTFS/etc/sv/$svc/log/run" << LOGEOF
#!/bin/sh
exec vlogger -t $svc -p daemon
LOGEOF
        chmod +x "$ROOTFS/etc/sv/$svc/log/run"

        ln -sf "/etc/sv/$svc" "$ROOTFS/etc/runit/runsvdir/default/$svc" 2>/dev/null || true
    fi
done

echo "[+] hollow linux post-install complete."

##
## REMOVE VOID-SPECIFIC STUFF
##
rm -f  "$ROOTFS/usr/sbin/void-installer"                    2>/dev/null || true
rm -f  "$ROOTFS/etc/sudoers.d/99-void-live"                 2>/dev/null || true
rm -f  "$ROOTFS/etc/polkit-1/rules.d/void-live.rules"       2>/dev/null || true
rm -rf "$ROOTFS/usr/share/void-artwork"                     2>/dev/null || true
rm -rf "$ROOTFS/usr/share/doc/void-artwork"                 2>/dev/null || true
rm -f  "$ROOTFS/usr/share/pixmaps/void-logo"*               2>/dev/null || true
rm -f  "$ROOTFS/usr/share/pixmaps/void"*                    2>/dev/null || true
rm -rf "$ROOTFS/usr/share/void"                             2>/dev/null || true
rm -f  "$ROOTFS/etc/void-release"                           2>/dev/null || true
find "$ROOTFS/var/db/xbps" -name "*void*" -delete           2>/dev/null || true
find "$ROOTFS/usr/share/applications" -name "*void*" -delete 2>/dev/null || true

##
## HDE-SOCD: build the hde_socd kernel module (dkms source comes from the overlay,
## /usr/src/hde_socd-1.0) for every kernel in the rootfs. needs a compiler for a
## moment, so it follows the same pattern as the systray fork: unlock resolv.conf,
## install the toolchain, build, remove the toolchain, relock resolv.conf.
##
if false; then  # disabled: hde_socd ships signed in the kernel package
    echo "[+] building hde_socd for the shipped kernel(s)..."
    chattr -i "$ROOTFS/etc/resolv.conf" 2>/dev/null || true
    cp /etc/resolv.conf "$ROOTFS/etc/resolv.conf"
    if chroot "$ROOTFS" xbps-install -Sy base-devel; then
        chroot "$ROOTFS" dkms add hde_socd/1.0 2>/dev/null || true
        for kd in "$ROOTFS"/usr/lib/modules/*/; do
            kv=$(basename "$kd")
            [ -e "$kd/build" ] || { echo "[!] no headers for $kv -- hde_socd not built (hde-socd build later)"; continue; }
            chroot "$ROOTFS" dkms install hde_socd/1.0 -k "$kv" \
                || echo "[!] hde_socd build FAILED for $kv -- run hde-socd build after install"
        done
        chroot "$ROOTFS" xbps-remove -Ry base-devel || echo "[!] toolchain removal failed -- ISO will ship build tools"
        chroot "$ROOTFS" xbps-remove -Oy || true
    else
        echo "[!] could not install toolchain -- hde_socd not built (hde-socd build later)"
    fi
    rm -rf "$ROOTFS/var/cache/xbps"/*
    chattr -i "$ROOTFS/etc/resolv.conf" 2>/dev/null || true
    cat > "$ROOTFS/etc/resolv.conf" << 'RESEOF3'
nameserver 127.0.0.1
options edns0
RESEOF3
    chattr +i "$ROOTFS/etc/resolv.conf" 2>/dev/null || true
fi

##
## HOLLOW-SYSTRAY: build our forked xfce4-panel (force-quit tray, collapsed
## icons by default, icons-per-row setting) from source and install it over
## the stock repo package
##
HOLLOW_SRC_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/src/vendor/xfce4-panel"
HOLLOW_FORK_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/src/hollow-systray"
if [ -d "$HOLLOW_SRC_DIR" ]; then
    echo "[+] building hollow-systray fork of xfce4-panel..."

    # the NETWORKMANAGER section above already locked $ROOTFS/etc/resolv.conf
    # to 127.0.0.1 (dnscrypt-proxy's runtime address) and chattr +i'd it --
    # nothing is listening there during this build chroot, so xbps-install
    # can't resolve repo-default.voidlinux.org at all. chroot shares the
    # host's network stack (no netns isolation), so mirror the host's own
    # working resolver config instead of guessing a public IP -- Mullvad's
    # DNS leak protection blocks queries to anything other than the
    # system-configured resolver, so e.g. a hardcoded 9.9.9.9 gets dropped.
    chattr -i "$ROOTFS/etc/resolv.conf" 2>/dev/null || true
    cp /etc/resolv.conf "$ROOTFS/etc/resolv.conf"

    chroot "$ROOTFS" xbps-install -Sy \
        base-devel meson ninja pkg-config git \
        garcon-devel xfconf-devel \
        libxfce4ui-devel libxfce4windowing-devel libxfce4util-devel \
        libwnck-devel exo-devel gtk+3-devel cairo-devel glib-devel \
        libX11-devel dbus-glib-devel \
        || echo "[!] hollow-systray build deps failed to install, skipping fork build"

    rm -rf "$ROOTFS/root/xfce4-panel-src"
    mkdir -p "$ROOTFS/root/xfce4-panel-src"
    cp -a "$HOLLOW_SRC_DIR/." "$ROOTFS/root/xfce4-panel-src/"

    # overlay hollow fork onto stock tree
    if [ -d "$HOLLOW_FORK_DIR" ]; then
        cp -a "$HOLLOW_FORK_DIR/." "$ROOTFS/root/xfce4-panel-src/plugins/systray/"

        # sn-dialog.glade belongs in common/resources/, not plugins/systray/
        if [ -f "$HOLLOW_FORK_DIR/sn-dialog.glade" ]; then
            cp -a "$HOLLOW_FORK_DIR/sn-dialog.glade" "$ROOTFS/root/xfce4-panel-src/common/resources/sn-dialog.glade"
        fi
    else
        echo "[!] $HOLLOW_FORK_DIR not found -- building stock systray, hollow changes NOT included"
    fi

    # /usr/local keeps stock + hollow xfce4-panel both on disk
    chroot "$ROOTFS" /bin/bash -c '
        set -e
        cd /root/xfce4-panel-src
        rm -rf build
        meson setup build --prefix=/usr/local -Dx11=true
        ninja -C build
        ninja -C build install
    ' && echo "[+] hollow-systray fork built and installed" \
      || echo "[!] hollow-systray fork build FAILED -- live ISO will ship stock xfce4-panel instead"

    # restore the hardened resolv.conf for the shipped system regardless of
    # whether the build above succeeded
    chattr -i "$ROOTFS/etc/resolv.conf" 2>/dev/null || true
    cat > "$ROOTFS/etc/resolv.conf" << 'RESEOF2'
nameserver 127.0.0.1
options edns0
RESEOF2
    chattr +i "$ROOTFS/etc/resolv.conf" 2>/dev/null || true

    rm -rf "$ROOTFS/root/xfce4-panel-src"

    ##
    ## STRIP THE BUILD TOOLCHAIN BACK OUT
    ##
    ## The 301-package closure installed above is build-time-only: it costs
    ## ~782MiB installed plus ~338MiB of .xbps files cached inside the rootfs
    ## by the in-chroot xbps-install. Leaving it on a hardened live image also
    ## hands a compiler, linker and headers to anything that gets a shell.
    ##
    ## git is deliberately NOT in this list -- it is a first-class package in
    ## build-hollow.sh's PACKAGES and must survive. xbps-remove -R only takes
    ## packages nothing else still depends on, so the main package list is safe.
    echo "[+] removing build toolchain from rootfs..."
    chroot "$ROOTFS" xbps-remove -Ry \
        base-devel meson ninja pkg-config \
        garcon-devel xfconf-devel \
        libxfce4ui-devel libxfce4windowing-devel libxfce4util-devel \
        libwnck-devel exo-devel gtk+3-devel cairo-devel glib-devel \
        libX11-devel dbus-glib-devel \
        || echo "[!] toolchain removal failed -- ISO will ship build tools"

    # sweep orphaned dependencies the explicit removals left behind
    chroot "$ROOTFS" xbps-remove -Oy || true
    chroot "$ROOTFS" xbps-remove -oy || true

    # drop the in-rootfs download cache (~338MiB of .xbps files)
    rm -rf "$ROOTFS/var/cache/xbps"/*

    if chroot "$ROOTFS" sh -c 'command -v gcc >/dev/null 2>&1'; then
        echo "[!] WARNING: gcc still present in rootfs after toolchain removal"
    else
        echo "[+] toolchain removed (no gcc in rootfs)"
    fi
fi

##
## NO COMPILER ON THE LIVE IMAGE
## gcc is not preinstalled, but stays installable later (xbps-install gcc).
## forced (-F) because the earlier toolchain removal can fail and leave it behind.
##
if chroot "$ROOTFS" sh -c 'command -v gcc >/dev/null 2>&1'; then
    chroot "$ROOTFS" xbps-remove -Fy gcc || true
    chroot "$ROOTFS" xbps-remove -Oy || true
    rm -rf "$ROOTFS/var/cache/xbps"/*
fi
if chroot "$ROOTFS" sh -c 'command -v gcc >/dev/null 2>&1'; then
    echo "[!] WARNING: gcc STILL present in rootfs"
else
    echo "[+] no gcc in rootfs"
fi

##
## POLKIT RULES FOR LIVE SESSION
##
mkdir -p "$ROOTFS/etc/polkit-1/rules.d"
cat > "$ROOTFS/etc/polkit-1/rules.d/49-hollow-live.rules" << 'POLKITEOF'
polkit.addRule(function(action, subject) {
    if (subject.isInGroup("wheel")) {
        return polkit.Result.YES;
    }
});
POLKITEOF


##
## FONT PATH FOR hollow-greet (hardcoded /usr/share/fonts/gnu-free, Void ships TTF/)
##
if [ -d "$ROOTFS/usr/share/fonts/TTF" ] && [ ! -e "$ROOTFS/usr/share/fonts/gnu-free" ]; then
    ln -s TTF "$ROOTFS/usr/share/fonts/gnu-free"
    echo "[+] fonts/gnu-free -> TTF (hollow-greet)"
fi
