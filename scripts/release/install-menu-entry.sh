#!/bin/sh
# Puts Wizzwar with its icon into the menu of your desktop, for your user only. No admin rights are needed.
#   ./install-menu-entry.sh            adds the entry. Run it again if you move this folder
#   ./install-menu-entry.sh --remove   takes it away again
set -eu
here=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd -P)
share=${XDG_DATA_HOME:-$HOME/.local/share}
entry=$share/applications/wizzwar.desktop
sizes="16 32 48 64 128 256 512"

refresh() { # desktops notice it by themselves, some of them only later
    if command -v update-desktop-database >/dev/null 2>&1; then update-desktop-database -q "$share/applications" 2>/dev/null || true; fi
    if [ -d "$share/icons/hicolor" ]; then touch "$share/icons/hicolor"; fi
}

case ${1:-} in
--remove)
    rm -f "$entry"
    for s in $sizes; do rm -f "$share/icons/hicolor/${s}x$s/apps/wizzwar.png"; done
    refresh
    echo "The menu entry is removed. The game itself is still in $here"
    exit ;;
"") ;;
*) echo "usage: $0 [--remove]" >&2; exit 2 ;;
esac

[ -x "$here/wizzwar" ] || { echo "wizzwar is not next to this script" >&2; exit 1; }
# Inside the quotes of Exec, \ " ` $ need a backslash, which itself has to be doubled, and % is written twice
program=$(printf '%s' "$here/wizzwar" | sed -e 's/\\/\\\\\\\\/g' -e 's/["`$]/\\\\&/g' -e 's/%/%%/g')
mkdir -p "$share/applications"
cat >"$entry" <<END
[Desktop Entry]
Type=Application
Name=Wizzwar
Comment=A chaotic wizard arena for 1 to 8 friends
Exec="$program"
Icon=wizzwar
Terminal=false
Categories=Game;ActionGame;
StartupWMClass=wizzwar
END
for s in $sizes; do
    mkdir -p "$share/icons/hicolor/${s}x$s/apps"
    cp "$here/assets/icon/$s.png" "$share/icons/hicolor/${s}x$s/apps/wizzwar.png"
done
refresh
echo "Wizzwar is now in the menu of your desktop, under Games."
