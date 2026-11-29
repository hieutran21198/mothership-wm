#!/bin/sh
set -eu

source_dir="$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)"
themes_dir="${XDG_DATA_HOME:-${HOME:?Set HOME or XDG_DATA_HOME}/.local/share}/themes"
theme_dir="$themes_dir/Mothership-Analog"
framed_dir="$themes_dir/Mothership-Analog-Framed"

mkdir -p -- "$theme_dir"
cp -R -- "$source_dir/index.theme" "$source_dir/gtk-4.0" "$theme_dir/"
printf 'Installed Mothership Analog in %s\n' "$theme_dir"

mkdir -p -- "$framed_dir"
cp -R -- "$source_dir/framed/index.theme" "$source_dir/gtk-4.0" "$framed_dir/"
cp -- "$source_dir/framed/settings.ini" "$framed_dir/gtk-4.0/settings.ini"
printf 'Installed Mothership Analog Framed in %s\n' "$framed_dir"
