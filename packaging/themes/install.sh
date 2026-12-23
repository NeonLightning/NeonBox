#!/bin/sh
# Install only the data for this user. Preserve any existing theme or custom copy.
set -eu
cd "$(dirname "$0")"
data=${XDG_DATA_HOME:-"$HOME/.local/share"}
config=${XDG_CONFIG_HOME:-"$HOME/.config"}
copy_themes() {
    mkdir -p "$2"
    for src in "$1"/*; do
        dest="$2/${src##*/}"
        if [ -e "$dest" ] || [ -L "$dest" ]; then
            printf 'Kept existing %s\n' "$dest"
        else
            cp -R "$src" "$dest"
            printf 'Installed %s\n' "$dest"
        fi
    done
}
copy_themes styles "$HOME/.fluxbox/styles"
copy_themes palettes "$config/qt6ct/colors"
copy_themes themes "$data/themes"
copy_themes color-schemes "$data/color-schemes"
copy_themes icons "$data/icons"
