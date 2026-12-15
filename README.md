# Orbit — launcher moderno para PSP / PSP Go

![Orbit](docs/screenshot.png)

Lanzador homebrew rápido que sustituye la navegación por el XMB para jugar:
carrusel horizontal animado, fondos dinámicos generados a partir de la carátula
de cada juego (PIC1/ICON0 desenfocado y en movimiento, Ken Burns sobre el arte,
partículas teñidas con el color dominante) y arranque directo vía CFW.

## Qué lee

| Formato | Ruta | Arranque |
|---|---|---|
| ISO / CSO (v1) | `ms0:/ISO`, `ef0:/ISO` (+1 nivel de subcarpetas, excepto `VIDEO`) | Inferno, apitype UMDEMU |
| EBOOT PSN (`EG`) | `*/PSP/GAME/*/EBOOT.PBP` | NP9660/UMD |
| PS1 / POPS (`ME`) | `*/PSP/GAME/*/EBOOT.PBP` | POPS |
| Homebrew (`MG`) | `*/PSP/GAME/*/EBOOT.PBP` | MS2 / EF2 |

`ef0:` es la memoria interna de la PSP Go; `ms0:` la tarjeta M2.

## Controles

| Botón | Acción |
|---|---|
| ←/→ (o stick) | Mover (mantener = scroll acelerado) |
| ↑/↓ | Saltar a la letra anterior/siguiente (en *Recientes*: ±5) |
| L / R | Categoría: Todos · PSP · PS1 · Homebrew · Favoritos |
| ✕ / START | Jugar |
| △ | Marcar/desmarcar favorito |
| □ | Orden A-Z / Recientes |
| SELECT | Fondo: Dinámico · Ambiente · Minimal |
| HOME / PS | Salir al XMB (también con el plugin) |

## Instalar en la PSP Go

1. Copia `EBOOT.PBP` a `PSP/GAME/ORBIT/EBOOT.PBP` en la memoria interna
   (`ef0:`) o en la tarjeta M2 (`ms0:`).
2. Abre *Juego → Orbit* desde el XMB.

La primera vez escanea todo y crea `cache.txt` en su carpeta; las siguientes
arranca casi al instante. Guarda `orbit.cfg` (ajustes, último juego) y
`meta.txt` (favoritos, última partida).

Requiere CFW **ARK-4** o **PRO/PRO-C** (mismas NIDs de `SystemCtrlForUser`).
Sin CFW muestra un aviso en vez de arrancar.

## Reloj con la tapa cerrada (PSP Go)

Al cerrar el slider, Orbit pasa a un reloj a juego: dígitos trazados a mano
que se reescriben al cambiar el minuto, una "luna" que da una vuelta de órbita
por minuto, fecha y batería, sobre los colores del juego enfocado. Mientras
está cerrado baja la CPU a 222 MHz y dibuja a 30 fps. Al abrir vuelve al
carrusel.

![Reloj](docs/clock.png)

El estado del slider solo lo ve el kernel: `kmod/orbitctl.prx` (va incrustado
en el EBOOT) se extrae junto a Orbit y se carga con kubridge del CFW. Sin CFW
o en otros modelos no hace nada.

Para probarlo en un emulador: `make DEMO_SLIDE=1` y SELECT simula cerrar/abrir.

## Sustituir el XMB (volver a Orbit al salir de un juego)

`plugin/orbitboot.prx` es un plugin VSH: cada vez que arranca el XMB (activar
el CFW, salir de un juego…) abre Orbit en su lugar.

1. Copia `plugin/orbitboot.prx` a `ef0:/seplugins/orbitboot.prx`.
2. Añade esta línea a `ef0:/seplugins/vsh.txt` (créalo si no existe):
   ```
   ef0:/seplugins/orbitboot.prx 1
   ```
3. En el menú de recuperación de PRO, comprueba que los plugins VSH están activados.

Para ir al XMB:
- **HOME → Sí** dentro de Orbit: deja `xmb.flag` y el plugin deja pasar al XMB una vez.
- Mantener **L** mientras arranca el XMB: salta Orbit esa vez.
- Mantener **R** mientras arranca el XMB: PRO no carga ningún plugin VSH (rescate).

Para desinstalar, borra la línea de `vsh.txt` o pon `0` en lugar de `1`.

Compilar el plugin: `cd plugin && make`.

## Compilar

Necesita el toolchain [pspdev](https://github.com/pspdev/pspdev) en `~/pspdev`.
En este Mac (Homebrew Intel en `/usr/local`) funciona el build
`pspdev-macos-15-intel-x86_64`; el ARM pide librerías en `/opt/homebrew`.

```bash
export PSPDEV=~/pspdev PATH=~/pspdev/bin:$PATH
make
```

`tools/make_assets.py` regenera el icono/fondo del propio launcher.

## Probar en PPSSPP

```bash
python3 tools/make_testdata.py /tmp/orbit-ms   # juegos de prueba inventados (ISO, CSO, PSN, PS1, homebrew)
mkdir -p /tmp/orbit-ms/PSP/GAME/ORBIT && cp EBOOT.PBP /tmp/orbit-ms/PSP/GAME/ORBIT/
/Applications/PPSSPPSDL.app/Contents/MacOS/PPSSPPSDL --memstick=/tmp/orbit-ms \
  --nand=/Applications/PPSSPPSDL.app/Contents/Resources/assets /tmp/orbit-ms/PSP/GAME/ORBIT/EBOOT.PBP
```

`--nand` hace falta para que el emulador encuentre las fuentes de `flash0`.
En PPSSPP no hay CFW: todo funciona salvo arrancar juegos.
Teclas por defecto: ✕=Z, △=S, □=A, L=Q, R=W, SELECT=Enter, START=Espacio.

## Estructura

```
src/main.c     arranque, callbacks, CPU a 333 MHz
src/ui.c       carrusel, fondos, barras, entrada, animaciones
src/gfx.c      render GU (2D), 9-slice redondeado, glows, texto intraFont
src/image.c    PNG → textura, esquinas redondeadas, blur ambiental, color de acento
src/loader.c   hilo de escaneo + carga asíncrona de iconos/arte alrededor del foco
src/games.c    escaneo ms0/ef0, PARAM.SFO, PBP, caché
src/iso.c      lector ISO9660 + CSO v1 (deflate)
src/launch.c   arranque vía sctrlKernelLoadExecVSHWithApitype
src/sctrl.S    imports SystemCtrlForUser
src/clockface.c dígitos del reloj (trazos + animación)
src/slide.c    estado del slider vía kmod/orbitctl.prx
```

## Pendiente / ideas

- Probar arranque real en ARK-4 y PRO-C (en emulador solo se valida la UI).
- ZSO/DAX, UMD físico (la PSP Go no tiene), sonidos de navegación, búsqueda.
