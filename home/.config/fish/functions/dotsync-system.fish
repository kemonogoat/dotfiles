function dotsync-system --description 'Copia los archivos esenciales de /etc a ~/dotfiles/system'
    set R ~/dotfiles
    set sys
    # sudoers.d no se puede leer sin root: se queda como está en el repo
    for f in etc/X11/xorg.conf.d etc/environment etc/iwd/main.conf \
            etc/systemd/network etc/systemd/resolved.conf.d etc/systemd/system/getty@tty1.service.d
        test -e /$f; and set -a sys $f
    end
    mkdir -p $R/system
    test (count $sys) -gt 0; and tar -C / -cf - $sys 2>/dev/null | tar -C $R/system --overwrite -m -xf -
end
