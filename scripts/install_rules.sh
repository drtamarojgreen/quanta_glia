#!/bin/sh
# Copies the project's rules.xml to $GLIA_HOME (default ~/.glia), where glia reads it.
# Run by the build. A different existing copy is kept as rules.xml.bak.
# Usage: sh scripts/install_rules.sh <source rules.xml>
set -e

source_file="$1"
home="${GLIA_HOME:-$HOME/.glia}"
case "$home" in
    "~"|"~/"*) home="$HOME${home#\~}" ;;
esac
dest="$home/rules.xml"

mkdir -p "$home"
if [ -f "$dest" ]; then
    cmp -s "$source_file" "$dest" && exit 0
    cp "$dest" "$dest.bak"
    echo "Updated $dest (previous copy saved as $dest.bak)"
else
    echo "Installed $dest"
fi
cp "$source_file" "$dest"
