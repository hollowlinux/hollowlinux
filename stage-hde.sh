#!/bin/bash
# stage-hde.sh: copy the hde desktop into rootfs-overlay so build-hollow.sh ships it in the ISO.
# source of truth stays ~/.config/waybar-test (override with HDE_SRC); re-run any time, it rebuilds the staged copy.
set -e
SRC="${HDE_SRC:-$HOME/.config/waybar-test}"
HOLLOW="$(cd "$(dirname "$(readlink -f "$0")")" && pwd)"
OV="$HOLLOW/rootfs-overlay"
DEST="$OV/usr/share/hde"
[ -f "$SRC/hde-config" ] || { echo "stage-hde: no hde at $SRC" >&2; exit 1; }

rm -rf "$DEST"; mkdir -p "$DEST"
rsync -a --exclude '__pycache__' --exclude '*.bak*' --exclude 'HANDOFF.md' --exclude 'current-theme' \
      --exclude '/tools' --exclude 'start-menu.xml' "$SRC"/ "$DEST"/

# paths: the project lives in ~/.config/waybar-test while developing, /usr/share/hde once installed
grep -rIl '/home/lain/.config/waybar-test' "$DEST" | xargs -r sed -i 's|/home/lain/.config/waybar-test|/usr/share/hde|g'

# desktop right-click menu for the real session: the test menu minus the dry-run/test-config wrappers
sed -e 's|env HDE_RC=/home/lain/.config/labwc-test/rc.xml ||' -e 's|env HDE_DRY_RUN=1 ||' \
    -e 's|/home/lain/.config/waybar-test|/usr/share/hde|g' "$HOME/.config/labwc-test/menu.xml" > "$DEST/menu.xml"
if grep -q '/home/lain' "$DEST/menu.xml"; then echo "stage-hde: menu.xml still has /home/lain" >&2; exit 1; fi

# labwc window themes, one per hde theme (labwc reads /usr/share/themes)
mkdir -p "$OV/usr/share/themes"
for t in "$DEST"/themes/*/; do
    n=$(basename "$t"); [ -f "$t/theme.conf" ] || continue
    [ -d "$HOME/.local/share/themes/$n" ] || { echo "stage-hde: no labwc theme for $n" >&2; exit 1; }
    rm -rf "$OV/usr/share/themes/$n"; mkdir -p "$OV/usr/share/themes/$n"; rsync -a --exclude "*.bak*" "$HOME/.local/share/themes/$n/" "$OV/usr/share/themes/$n/"
done

# commands on PATH
mkdir -p "$OV/usr/local/bin"
for f in "$DEST"/hde-*; do
    [ -f "$f" ] && [ -x "$f" ] && ln -sfn "/usr/share/hde/$(basename "$f")" "$OV/usr/local/bin/$(basename "$f")"
done
echo "stage-hde: staged $(ls "$DEST/themes" | grep -c -v '\.css$') themes, $(find "$DEST" -type f | wc -l) files -> $DEST"
