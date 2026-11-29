#!/bin/sh
set -eu

theme_dir="$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)"
tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT
mkdir -p "$tmp/config"
XDG_DATA_HOME="$tmp/data" sh "$theme_dir/install.sh"

cc -std=c11 -Wall -Wextra -Werror $(pkg-config --cflags gtk4) \
    "$theme_dir/tests/smoke.c" -o "$tmp/smoke" $(pkg-config --libs gtk4)

export XDG_DATA_HOME="$tmp/data"
export XDG_CONFIG_HOME="$tmp/config"
export GSK_RENDERER=cairo
export GTK_A11Y=none
export G_DEBUG=fatal-warnings
export GSETTINGS_BACKEND=keyfile

mkdir -p "$XDG_CONFIG_HOME/gtk-4.0"
settings="$XDG_CONFIG_HOME/gtk-4.0/settings.ini"
cat > "$settings" <<'EOF'
# Keep this comment and the animation preference.
[Settings]
gtk-enable-animations=false
gtk-theme-name=Adwaita
gtk-interface-color-scheme=light
EOF
sh "$theme_dir/apply.sh"
sed -e 's/^gtk-theme-name=Adwaita$/gtk-theme-name=Mothership-Analog/' \
    -e 's/^gtk-interface-color-scheme=light$/gtk-interface-color-scheme=dark/' \
    "$settings".mothership-backup.* > "$tmp/expected.ini"
cmp "$tmp/expected.ini" "$settings"
sh "$theme_dir/apply.sh"
cmp "$tmp/expected.ini" "$settings"

interface=org.gnome.desktop.interface
if command -v gsettings >/dev/null &&
    gsettings range "$interface" color-scheme >/dev/null 2>&1; then
    test "$(gsettings get "$interface" color-scheme)" = "'prefer-dark'"
    test "$(gsettings get "$interface" gtk-theme)" = "'Mothership-Analog'"
fi

GTK_THEME=Mothership-Analog-Framed "$tmp/smoke" framed
rm -- "$settings"
GTK_THEME=Mothership-Analog "$tmp/smoke" analog
GTK_THEME=Mothership-Analog:dark "$tmp/smoke" analog
GTK_THEME=Mothership-Analog-Framed "$tmp/smoke" framed
cp -- "$tmp/expected.ini" "$settings"
(unset GTK_THEME; "$tmp/smoke" analog)
GTK_THEME=Adwaita "$tmp/smoke" normal
printf '%s\n' 'Verified GTK4 theme discovery, dark appearance, the applied default, the Framed layout, native rendering, menu transparency, and the stock GTK baseline.'
