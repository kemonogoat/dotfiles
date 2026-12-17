#!/bin/sh
"$HOME"/.local/bin/set-wallpaper &
export QT_QPA_PLATFORMTHEME=qt5ct
dbus-update-activation-environment --systemd DISPLAY XAUTHORITY DBUS_SESSION_BUS_ADDRESS
# Bluetooth: arrancar el servicio al iniciar si no está apagado con el interruptor
for d in /sys/class/rfkill/rfkill*; do [ "$(cat "$d/type")" = bluetooth ] && [ "$(cat "$d/soft")" = 0 ] && sudo -n systemctl start bluetooth; done
# Keyring (Secret Service) para que Discord y otras apps guarden la sesion
eval "$(gnome-keyring-daemon --start --components=secrets)"
export GNOME_KEYRING_CONTROL
exec dwm
