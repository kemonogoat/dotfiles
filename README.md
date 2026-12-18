# dotfiles

Configuración esencial de un escritorio Linux basado en Arch (CachyOS) con **dwm**, lista para reinstalar el sistema en un solo paso.

## Contenido

- `packages.txt`, `pkglist-native.txt`, `pkglist-aur.txt`: paquetes del sistema (repositorios oficiales y AUR).
- `home/`: archivos de configuración del usuario.
- `system/etc/`: configuración del sistema.
- `src/dwm`, `src/st`: dwm y st con parches y configuración propios.
- `src/netpanel`: panel de red.
- `dconf.ini`: ajustes de dconf.

## Instalación

```sh
./install.sh
```

El script instala los paquetes, copia la configuración de usuario y del sistema, compila dwm, st y netpanel, y aplica el tema de iconos y las fuentes.

## Licencia

Distribuido bajo la [Apache License 2.0](LICENSE), «tal cual», sin garantías de ningún tipo. dwm y st son obra de suckless.org y conservan su licencia MIT (`src/dwm/LICENSE`, `src/st/LICENSE`).
