#!/usr/bin/env bash
# Install a launcher for this copy only. No elevated privileges required.
set -euo pipefail
here=$(cd -- "$(dirname -- "$0")" && pwd -P)
root=$(cd -- "$here/.." && pwd -P)
launcher="$root/play.sh"
if [[ ! -f $launcher ]]; then launcher="$root/run.sh"; fi
if [[ ! -f $launcher ]]; then
    echo 'Run this script from the desktop folder of the player or source tree.' >&2
    exit 1
fi
data=${XDG_DATA_HOME:-"$HOME/.local/share"}
applications="$data/applications"
icons="$data/icons/hicolor"
install -d "$applications"
for image in "$here"/icons/apex-relay-*.png; do
    size=${image##*-}
    size=${size%.png}
    install -Dm644 "$image" "$icons/${size}x${size}/apps/apex-relay.png"
done
# Escape the quoted desktop Exec argument, including literal field codes.
if [[ $launcher == *$'\n'* || $launcher == *$'\r'* ]]; then
    echo 'The launcher path cannot contain line breaks.' >&2
    exit 1
fi
quoted=$(printf '%s' "$launcher" | sed -e 's/\\/\\\\\\\\/g' -e 's/["$`]/\\\\&/g' -e 's/%/%%/g')
entry="$applications/apex-relay.desktop"
cat > "$entry" <<EOF
[Desktop Entry]
Type=Application
Name=Apex Relay
Comment=Drive Glassport and race at Northstar Motor Park
Exec=/usr/bin/env bash "$quoted"
Icon=apex-relay
StartupWMClass=apex-relay
Categories=Game;SportsGame;
Terminal=false
EOF
chmod 644 "$entry"
if command -v gtk-update-icon-cache >/dev/null; then
    gtk-update-icon-cache -fq -t "$icons" || true
fi
if [[ ${1:-} == --desktop ]]; then
    target=$(xdg-user-dir DESKTOP 2>/dev/null || printf '%s/Desktop' "$HOME")
    install -Dm755 "$entry" "$target/apex-relay.desktop"
fi
printf 'Installed %s\n' "$entry"
