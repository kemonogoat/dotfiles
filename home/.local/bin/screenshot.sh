#!/bin/sh
DIR="$HOME/Pictures/Screenshots"
FILE="$DIR/screenshot-$(date +%Y%m%d-%H%M%S).png"
mkdir -p "$DIR"
scrot -s -o "$FILE" && xclip -selection clipboard -t image/png -i "$FILE"
