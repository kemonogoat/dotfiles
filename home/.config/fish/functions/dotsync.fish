function dotsync --description 'Sincroniza solo lo esencial a ~/dotfiles y lo sube a GitHub'
    set R ~/dotfiles

    # --- dwm y st (solo código fuente) ---
    mkdir -p $R/src
    tar -C ~/src --exclude=.git --exclude='*.o' --exclude='*.diff' --exclude='*.orig' --exclude='*.rej' --exclude='*.bak*' -cf - dwm st netpanel | tar -C $R/src -xf -
    rm -f $R/src/dwm/dwm $R/src/st/st $R/src/netpanel/dwm-netpanel

    # --- home: lista blanca de lo esencial ---
    set items \
        .xinitrc .xinitrc-dwm .bashrc .bash_profile .Xresources .gtkrc-2.0 \
        .config/gtk-3.0 .config/gtk-4.0 .config/qt5ct .config/qt6ct \
        .config/rofi .config/fastfetch .config/nvim .config/btop \
        .config/mimeapps.list .config/user-dirs.dirs .config/user-dirs.conf \
        .config/fish/config.fish .config/fish/fish_variables .config/fish/functions .config/fish/conf.d \
        .config/systemd/user \
        .local/bin .local/share/nemo .local/share/color-schemes \
        .themes/kemonogoatdark .icons/default Pictures/Wallpaper

    # Lanzadores: solo los del sistema (nada de juegos ni apps)
    for a in logout poweroff reboot nvim nemo net.local.rofi net.local.rofi-2
        set -a items .local/share/applications/$a.desktop
    end

    # Cursor en uso
    set CUR (grep -h 'cursor-theme-name' ~/.config/gtk-3.0/settings.ini 2>/dev/null | cut -d= -f2 | string trim)
    if test -n "$CUR"; and test -d ~/.local/share/icons/$CUR
        set -a items .local/share/icons/$CUR .icons/$CUR
    end

    set existing
    for f in $items
        test -e ~/$f; or test -L ~/$f; and set -a existing $f
    end

    # Se reconstruye desde cero: lo que ya no está en la lista o en tu PC desaparece del repo
    rm -rf $R/home
    mkdir -p $R/home
    tar -C ~ --exclude='*.bak*' --exclude='__pycache__' --exclude=.local/bin/claude --exclude=.local/bin/dwm-netpanel -cf - $existing | tar -C $R/home -xf -
    dconf dump /org/nemo/ >$R/home/.config/nemo.dconf

    # --- paquetes y sistema ---
    pacman -Qqen >$R/pkglist-native.txt
    pacman -Qqem >$R/pkglist-aur.txt
    dotsync-system

    git -C $R add -A
    git -C $R commit -qm "sync "(date +%F); or echo "sin cambios nuevos"
    git -C $R push -q; and echo "subido a GitHub"
end
