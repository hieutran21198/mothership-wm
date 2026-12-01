#!/bin/sh
set -eu

test_dir="$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)"
theme_dir="$test_dir/../classic"
tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT
mkdir -p "$tmp/config"
go build -tags gtk -o "$tmp/theme" ./cmd/mothership-theme
XDG_DATA_HOME="$tmp/data" "$tmp/theme" install "$theme_dir"

cc -std=c11 -Wall -Wextra -Werror $(pkg-config --cflags gtk4) \
    "$test_dir/smoke.c" -o "$tmp/smoke" $(pkg-config --libs gtk4)

export XDG_DATA_HOME="$tmp/data"
export XDG_CONFIG_HOME="$tmp/config"
export GSK_RENDERER=cairo
export GTK_A11Y=none
export G_DEBUG=fatal-warnings
export GSETTINGS_BACKEND=keyfile
export GDK_DEBUG=default-settings

mkdir -p "$XDG_CONFIG_HOME/gtk-4.0"
settings="$XDG_CONFIG_HOME/gtk-4.0/settings.ini"
cat > "$settings" <<'EOF'
# Keep this comment and the animation preference.
[Settings]
gtk-enable-animations=false
gtk-theme-name=Adwaita
gtk-interface-color-scheme=light
EOF
"$tmp/theme" apply "$theme_dir"
sed -e 's/^gtk-theme-name=Adwaita$/gtk-theme-name=Mothership-Analog/' \
    -e 's/^gtk-interface-color-scheme=light$/gtk-interface-color-scheme=dark/' \
    "$settings".mothership-backup.* > "$tmp/expected.ini"
cmp "$tmp/expected.ini" "$settings"
"$tmp/theme" apply "$theme_dir"
cmp "$tmp/expected.ini" "$settings"

interface=org.gnome.desktop.interface
if command -v gsettings >/dev/null &&
    gsettings range "$interface" color-scheme >/dev/null 2>&1; then
    test "$(gsettings get "$interface" color-scheme)" = "'prefer-dark'"
    test "$(gsettings get "$interface" gtk-theme)" = "'Mothership-Analog'"
fi

smoke() {
    pack="$1"
    shift
    # Read the expected colors from the source, independently of GTK CSS.
    colors="$(python3 -c 'import json,sys; colors=json.load(open(sys.argv[1]))["shell"]["colors"]; print(colors["well"],colors["glass"],colors["focus"])' "$pack/pack.json")"
    "$tmp/smoke" "$@" $colors
}

GTK_THEME=Mothership-Analog-Framed smoke "$theme_dir" framed
rm -- "$settings"
GTK_THEME=Mothership-Analog smoke "$theme_dir" analog
GTK_THEME=Mothership-Analog:dark smoke "$theme_dir" analog
GTK_THEME=Mothership-Analog-Framed smoke "$theme_dir" framed
cp -- "$tmp/expected.ini" "$settings"
(unset GTK_THEME; smoke "$theme_dir" analog)
GTK_THEME=Adwaita smoke "$theme_dir" normal
"$tmp/theme" apply "$theme_dir/../atlas"
GTK_THEME=Mothership-Atlas THEME_TEST_MOTION=1 smoke "$theme_dir/../atlas" analog
GTK_THEME=Mothership-Atlas-Framed GDK_SCALE=2 smoke "$theme_dir/../atlas" framed

# Confirm the shared stylesheet and artwork follow an edited pack palette.
cp -R "$theme_dir" "$tmp/custom"
python3 - "$tmp/custom/pack.json" <<'PY'
import json
import sys
from pathlib import Path

manifest = Path(sys.argv[1])
pack = json.loads(manifest.read_text())
pack.update(id="theme-smoke", gtk_theme="Mothership-Theme-Smoke")
pack["shell"]["colors"].update(glass="#232038", focus="#F29DFF")
manifest.write_text(json.dumps(pack))
PY
"$tmp/theme" install "$tmp/custom"
GTK_THEME=Mothership-Theme-Smoke smoke "$tmp/custom" analog
printf '%s\n' 'Verified GTK4 discovery, Framed layout, palette rendering, popup fill and transparency, spinner motion, and the stock baseline.'
