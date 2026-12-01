#!/bin/sh
set -eu

theme=${1:?GTK theme name required}
scheme=${2:?GTK appearance required}
theme_dir="${XDG_DATA_HOME:-${HOME:?Set HOME or XDG_DATA_HOME}/.local/share}/themes/$theme"
settings_dir="${XDG_CONFIG_HOME:-${HOME:?Set HOME or XDG_CONFIG_HOME}/.config}/gtk-4.0"
settings="$settings_dir/settings.ini"

if [ ! -r "$theme_dir/gtk-4.0/gtk.css" ]; then
    printf '%s\n' 'Install the paired pack first with task theme:install.' >&2
    exit 1
fi

if [ -L "$settings" ] || { [ -e "$settings" ] && [ ! -f "$settings" ]; }; then
    printf 'Set gtk-theme-name=%s and gtk-interface-color-scheme=%s through the configuration that manages %s\n' "$theme" "$scheme" "$settings" >&2
    exit 1
fi

mkdir -p -- "$settings_dir"
updated="$(mktemp "$settings_dir/.settings.ini.XXXXXX")"
trap 'rm -f -- "$updated"' EXIT
input=/dev/null
if [ -f "$settings" ]; then
    input=$settings
fi

awk -v theme="$theme" -v scheme="$scheme" '
    function finish_settings() {
        if (!theme_written) print "gtk-theme-name=" theme
        if (!scheme_written) print "gtk-interface-color-scheme=" scheme
        theme_written = scheme_written = 1
    }
    /^[[:space:]]*\[/ {
        if (in_settings) finish_settings()
        in_settings = ($0 ~ /^[[:space:]]*\[Settings\][[:space:]]*$/)
        if (in_settings) found_settings = 1
    }
    in_settings && /^[[:space:]]*gtk-theme-name[[:space:]]*=/ {
        if (!theme_written) print "gtk-theme-name=" theme
        theme_written = 1
        next
    }
    in_settings && /^[[:space:]]*gtk-interface-color-scheme[[:space:]]*=/ {
        if (!scheme_written) print "gtk-interface-color-scheme=" scheme
        scheme_written = 1
        next
    }
    { print }
    END {
        if (!found_settings) {
            if (NR) print ""
            print "[Settings]"
        }
        finish_settings()
    }
' "$input" > "$updated"

if cmp -s -- "$input" "$updated"; then
    printf '%s is already selected in %s\n' "$theme" "$settings"
else
    if [ "$input" = "$settings" ]; then
        backup="$(mktemp "$settings.mothership-backup.XXXXXX")"
        cp -p -- "$settings" "$backup"
        chmod --reference="$settings" "$updated"
        printf 'Previous GTK4 settings saved in %s\n' "$backup"
    fi
    mv -fT -- "$updated" "$settings"
    printf 'Selected %s with %s appearance in %s\n' "$theme" "$scheme" "$settings"
fi

interface=org.gnome.desktop.interface
if ! command -v gsettings >/dev/null ||
    ! gsettings range "$interface" color-scheme >/dev/null 2>&1; then
    printf '%s\n' 'GTK4 settings applied. The Settings portal needs GNOME desktop GSettings schemas to publish the preference.' >&2
    exit 0
fi

set_interface_setting() {
    key=$1
    value=$2
    previous="$(gsettings get "$interface" "$key")"
    if [ "$previous" = "'$value'" ]; then
        return
    fi
    gsettings set "$interface" "$key" "$value"
    if [ "$(gsettings get "$interface" "$key")" != "'$value'" ]; then
        printf 'GTK4 settings applied, but GSettings did not save %s.\n' "$key" >&2
        return 1
    fi
    printf 'Set %s %s to %s (previously %s)\n' "$interface" "$key" "$value" "$previous"
}

set_interface_setting color-scheme "prefer-$scheme"
set_interface_setting gtk-theme "$theme"
