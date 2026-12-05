#!/bin/sh
set -e
cd "$(dirname "$0")"
sudo pacman -S --needed - < packages.txt
cp -a home/. "$HOME"/
for p in dwm st; do sudo make -C src/$p install; done
make -C src/netpanel install
H=$(command -v paru || command -v yay || true)
[ -n "$H" ] && $H -S --needed --noconfirm papirus-folders && sudo papirus-folders -C green --theme Papirus-Dark || true
dconf load /org/nemo/ < home/.config/nemo.dconf || true
fc-cache -f
[ -d system/etc ] && sudo cp -a system/etc/. /etc/ || true
echo listo
