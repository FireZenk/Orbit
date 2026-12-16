# Orbit — launcher moderno para PSP / PSP Go

[![Build](https://github.com/FireZenk/Orbit/actions/workflows/build.yml/badge.svg)](https://github.com/FireZenk/Orbit/actions/workflows/build.yml)
[![Release](https://img.shields.io/github/v/release/FireZenk/Orbit)](https://github.com/FireZenk/Orbit/releases/latest)
[![License: MIT](https://img.shields.io/badge/license-MIT-blue.svg)](LICENSE)

[English](README.md) · **Español**

![Orbit](docs/screenshot.png)

Lanzador homebrew rápido que sustituye la navegación por el XMB para jugar:
carrusel horizontal animado, fondos dinámicos generados a partir de la carátula
de cada juego (PIC1/ICON0 desenfocado y en movimiento, Ken Burns sobre el arte,
partículas teñidas con el color dominante) y arranque directo vía CFW.
Suena: efectos de navegación sintetizados y el fragmento de banda sonora de
cada juego (`SND0.AT3`, como el XMB) cuando te paras sobre él.

![Ficha](docs/info.png)

## Qué lee

| Formato | Ruta | Arranque |
|---|---|---|
| ISO / CSO (v1) | `ms0:/ISO`, `ef0:/ISO` (+1 nivel de subcarpetas, excepto `VIDEO`) | Inferno, apitype UMDEMU |
| EBOOT PSN (`EG`) | `*/PSP/GAME/*/EBOOT.PBP` | NP9660/UMD |
| PS1 / POPS (`ME`) | `*/PSP/GAME/*/EBOOT.PBP` | POPS |
| Homebrew (`MG`) | `*/PSP/GAME/*/EBOOT.PBP` | MS2 / EF2 |
| ROMs de 20 consolas (GB, GBA, NES, SNES, Mega Drive...) | `*/ROMS/**` (hasta 3 niveles) | Núcleo de RetroArch ([Emuladores](#emuladores)) |

`ef0:` es la memoria interna de la PSP Go; `ms0:` la tarjeta M2.

## Controles

| Botón | Acción |
|---|---|
| ←/→ (o stick) | Mover (mantener = scroll acelerado) |
| ↑/↓ | Saltar a la letra anterior/siguiente (en *Recientes*, *Añadidos* y *Continuar*: ±5) |
| L / R | Pestaña: Continuar · Todos · PSP · PS1 · una por consola (GB, GBA, NES...) · Homebrew · Favoritos (las de consolas sin juegos se ocultan; la barra se desplaza si no caben) |
| ○ | Ficha del juego: PIC0, región, tamaño, última partida guardada |
| ✕ | Jugar |
| START | Opciones. Del juego: favorito, velocidad de CPU, plugins, renombrar, ocultar, borrar. De Orbit: conexión USB, fondo (antes en SELECT), orden, sonidos, música, mostrar ocultos, reloj, modo noche, idioma; espacio libre |
| △ | Marcar/desmarcar favorito |
| □ | Orden: A-Z · Recientes (jugados) · Añadidos |
| SELECT | Buscar (teclado del sistema) |
| HOME / PS | Salir al XMB (también con el plugin) |

*Continuar* muestra los 8 últimos juegos lanzados desde Orbit.

**Lo que el XMB no hace** (y Orbit sí):
- **Buscar** (SELECT): escribe parte del nombre; da igual mayúsculas, tildes,
  espacios o signos (`pokemon` encuentra *Pokémon*), y también vale el ID del
  disco o el nombre original de un juego renombrado. Los resultados salen en
  una pestaña «búsqueda» (L/R para salir); una búsqueda vacía la quita.
- **Juegos nuevos**: Orbit apunta en `seen.txt` cuándo vio cada juego por
  primera vez (la fecha del archivo no sirve: el ordenador la conserva al
  copiar). Los copiados en los últimos 3 días y aún sin jugar llevan la
  etiqueta *NUEVO*, el orden *Añadidos* los pone primero, y al volver de la
  conexión USB se avisa de cuántos hay y se enfoca el último.
- **Batería en %** junto al icono, y en el menú START el tiempo restante
  (o *cargando* / *enchufada*).
- **Títulos largos** completos: si no caben, se desplazan tras un momento
  parado en el juego en vez de quedarse cortados.
- **Tiempo de juego** por juego («12 h 30 min» en la ficha y en *Continuar*).
  `orbitboot.prx` (en `game.txt` / `pops.txt`) mide cuánto ha estado el juego
  en marcha, sin contar la consola suspendida, y lo deja en
  `playtime.pending`; Orbit lo suma a `playtime.txt` (`<segundos>\t<ruta>`)
  la próxima vez que arranca. Solo cuentan los juegos lanzados desde Orbit (y
  los EBOOT lanzados desde el XMB); una sesión de más de 24 h se descarta por
  errónea. `playtime.last` guarda las últimas sesiones sumadas.

**Velocidad de CPU por juego** (Auto · 222 · 266 · 333 MHz): la aplica
`orbitboot.prx` al arrancar el juego, así que necesita la línea en `game.txt`
/ `pops.txt`; *Auto* deja la del CFW. Al aplicarla, el plugin deja en
`cpu.log` la velocidad antes, justo después y a los 10 s de juego.

**Plugins por juego.** PRO solo tiene una lista para todos los juegos
(`seplugins/game.txt`, `pops.txt` en PS1). En *Opciones → Plugins* se
enciende o apaga cada plugin para el juego enfocado (`*` = distinto del CFW);
se guarda en `ORBIT/plugins.txt`. Justo antes de lanzarlo, Orbit copia la
lista del CFW (`plugbak*.txt`) y la reescribe con esos cambios; al volver a
Orbit (o si el arranque falla) deja la original. `orbitboot.prx` no aparece
ni se toca nunca.

**Renombrar** abre el teclado del sistema; el nombre se guarda en
`ORBIT/titles.txt` y dejarlo vacío vuelve al original. **Borrar** pide
confirmación (✕ Borrar / ○ Cancelar) y elimina el ISO/CSO o la ROM, o la
carpeta entera de `PSP/GAME/<juego>` en los EBOOT; las partidas guardadas
se conservan.

**Idioma**: español o inglés; *Del sistema* sigue el idioma de la PSP.

**Conexión USB** (START → Orbit): la memoria de la PSP aparece en el ordenador
sin salir al XMB (en la PSP Go, la interna `ef0:`; la M2 si la hay). Carga los
drivers USB del firmware con kubridge, como el menú de ARK-4. Mientras está
activa Orbit no toca la memoria (para la precarga y la música); al salir con ○
vuelve a escanear y aparecen los juegos copiados. Expulsa la PSP en el
ordenador antes de salir. Lo que devolvió cada paso queda en `usb.log`.

## Instalar en la PSP Go

1. Descarga `Orbit-<versión>.zip` de [Releases](https://github.com/FireZenk/Orbit/releases/latest)
   (o el artefacto de la última build en [Actions](https://github.com/FireZenk/Orbit/actions)).
2. Copia `PSP/GAME/ORBIT/EBOOT.PBP` del zip a la memoria interna (`ef0:`) o a
   la tarjeta M2 (`ms0:`), en la misma ruta.
3. Abre *Juego → Orbit* desde el XMB.

La primera vez escanea todo y crea `cache.txt` en su carpeta; las siguientes
arranca casi al instante. Guarda `orbit.cfg` (ajustes, último juego),
`meta.txt` (favoritos, última partida) y `playtime.txt` (tiempo jugado).

Requiere CFW **ARK-4** o **PRO/PRO-C** (mismas NIDs de `SystemCtrlForUser`).
Sin CFW muestra un aviso en vez de arrancar.

## Emuladores

Orbit lista las ROMs de `ms0:/ROMS` y `ef0:/ROMS` y las abre con **RetroArch
para PSP**: lanza directamente el núcleo
(`<RetroArch>/CORES/<núcleo>_libretro.PBP`) pasándole la ROM, sin pasar por el
menú de RetroArch. Al salir del emulador vuelves a Orbit (con el plugin
`orbitboot.prx`). Cada consola tiene su pestaña en cuanto tiene juegos.

Una carpeta con el nombre de una consola (dan igual mayúsculas, espacios, `-`
y `_`: `ROMS/Mega Drive`, `ROMS/megadrive`) decide por todo lo que hay dentro,
hasta 3 niveles (`ROMS/GB/Eris Games/...`); así se distinguen las extensiones
compartidas (`.bin`, `.dsk`, `.rom`, `.zip`). Fuera de esas carpetas solo
cuentan las extensiones inequívocas; las que van entre paréntesis abajo solo valen dentro de la carpeta de la consola.

| Consola | Nombres de carpeta | Extensiones | Núcleos (gana el primero que exista) |
|---|---|---|---|
| Game Boy / Color | GB · GameBoy · GBC · Game Boy Color | `.gb` `.gbc` `.sgb` | `gearboy`, `tgbdual`, `sameboy`, `gambatte` |
| Game Boy Advance | GBA · Game Boy Advance | `.gba` | `gpsp`, `mgba`, `vba_next`, `vbam` |
| NES / Famicom | NES · FC · Famicom · FDS | `.nes` `.fds` `.unf` | `fceumm`, `quicknes`, `nestopia` |
| Super Nintendo | SNES · SFC · Super Famicom | `.smc` `.sfc` `.swc` `.fig` | `snes9x2005`, `snes9x2005_plus` |
| Mega Drive / Genesis | MD · Mega Drive · Genesis | `.md` `.gen` `.smd` (+ `.bin`) | `picodrive` |
| Master System / SG-1000 | SMS · Master System · SG1000 | `.sms` `.sg` (+ `.bin`) | `picodrive`, `gearsystem`, `smsplus` |
| Game Gear | GG · Game Gear | `.gg` | `picodrive`, `gearsystem`, `smsplus` |
| PC Engine / TurboGrafx-16 | PCE · PC Engine · TG16 · TurboGrafx | `.pce` `.sgx` | `mednafen_pce_fast`, `mednafen_pce` |
| Neo Geo Pocket / Color | NGP · NGPC · Neo Geo Pocket | `.ngp` `.ngc` | `race`, `mednafen_ngp` |
| WonderSwan / Color | WS · WSC · WonderSwan | `.ws` `.wsc` | `mednafen_wswan` |
| Atari Lynx | Lynx | `.lnx` | `handy`, `mednafen_lynx` |
| Atari 7800 | 7800 · Atari7800 | `.a78` | `prosystem` |
| ColecoVision | Coleco · ColecoVision | `.col` `.cv` (+ `.rom` `.bin`) | `gearcoleco` |
| MSX / MSX2 | MSX · MSX2 | `.mx1` `.mx2` (+ `.rom` `.dsk` `.cas`) | `fmsx`, `bluemsx` |
| ZX Spectrum | ZX · Spectrum · ZX Spectrum | `.tzx` `.z80` `.szx` `.trd` (+ `.tap` `.sna` `.dsk`) | `fuse` |
| Amstrad CPC | CPC · Amstrad | `.cdt` (+ `.dsk` `.sna`) | `crocods` |
| Commodore 64 | C64 · Commodore | `.d64` `.t64` `.prg` `.crt` | `frodo` |
| Arcade (MAME 2003) | Arcade · MAME | solo `.zip` | `mame2003_plus`, `mame2003` |
| PICO-8 | PICO8 | `.p8` `.p8.png` | `retro8` |
| WASM-4 | WASM4 | `.wasm` | `wasm4` |

1. Instala RetroArch PSP en `PSP/GAME/RetroArch/` con los núcleos que quieras
   en `CORES/` (el paquete oficial trae todos los de arriba). Orbit busca en
   cualquier `PSP/GAME/*/CORES`. Para forzar un núcleo añade
   `core_<id>=<ruta>` a `orbit.cfg`, con el id de `src/systems.c` (`gb`, `gba`,
   `nes`, `snes`, `md`, `sms`, `gg`, `pce`, `ngp`, `ws`, `lynx`, `a7800`,
   `coleco`, `msx`, `zx`, `cpc`, `c64`, `arcade`, `pico8`, `wasm4`), p. ej.
   `core_gba=ms0:/PSP/GAME/RetroArch/CORES/gpsp_libretro.PBP`.
   `gambatte` queda como último recurso para GB: en la PSP Go (RetroArch
   1.22.2) reinicia la consola al arrancar un juego.
2. Copia las ROMs a `ROMS/`, mejor descomprimidas. Los `.zip` solo cuentan
   dentro de la carpeta de una consola; los de arcade deben ser de MAME 2003
   (0.78).
3. Algunos núcleos necesitan BIOS en `PSP/RETROARCH/SYSTEM` (Lynx,
   ColecoVision, MSX, entre otros): mira la página del núcleo en
   docs.libretro.com.
4. Carátulas (opcional), con el mismo nombre que la ROM:
   `boxart/<nombre>.png` (o `Named_Boxarts/`, o junto a la ROM) para el
   carrusel, y `snap/<nombre>.png` (o `Named_Snaps/`) para la ficha. Valen los
   packs de miniaturas de libretro tal cual; imágenes grandes se reducen solas
   (máx. 2048 px, 2 MB). Sin carátula se dibuja una tarjeta con el color de la
   consola. Un cartucho `.p8.png` de PICO-8 es su propia carátula.

De momento solo Game Boy, Game Boy Color y Game Boy Advance se han probado en
una PSP Go real; el resto de núcleos son los que RetroArch publica para PSP y
cómo van depende de cada uno.

El título sale del nombre del archivo sin etiquetas (`(Europe)`, `[!]`,
numeración); la región, de esas etiquetas o del código GBA. Un `.gb` con
cabecera de color cuenta como GBC. La ficha muestra la última partida de
RetroArch (`PSP/RETROARCH/SAVEFILES/**.srm` o `SAVESTATES/**.state`, de
cualquier carpeta de núcleo).

## Reloj con la tapa cerrada (PSP Go)

Al cerrar el slider, Orbit pasa a un reloj a juego: dígitos trazados a mano
que se reescriben al cambiar el minuto, una "luna" que da una vuelta de órbita
por minuto, fecha y batería, sobre los colores del juego enfocado. Mientras
está cerrado baja la CPU a 222 MHz y dibuja a 30 fps. Al abrir vuelve al
carrusel.

| Trazos | Analógico |
|---|---|
| ![Trazos](docs/clock.png) | ![Analógico](docs/clock-analog.png) |
| **Flip** | **Minimal** |
| ![Flip](docs/clock-flip.png) | ![Minimal](docs/clock-minimal.png) |

**Modo noche** (Opciones): de 22 a 7 h, o siempre, el reloj pasa a tonos
cálidos, baja el brillo y quita las partículas.

Con la tapa cerrada: **L / R** cambia de estilo. Enchufada, muestra una barra
de energía y el aviso de carga completa. Tras 2 minutos sin tocar L/R la
pantalla se funde a negro y apaga la retroiluminación (L/R o abrir la
despiertan).

El estado del slider solo lo ve el kernel: `kmod/orbitctl.prx` (va incrustado
en el EBOOT) se extrae junto a Orbit y se carga con kubridge del CFW. Sin CFW
o en otros modelos no hace nada.

Para probarlo en un emulador: `make DEMO_SLIDE=1`; SELECT simula cerrar/abrir y
la pantalla se apaga a los 12 s.

## Sustituir el XMB (volver a Orbit al salir de un juego)

`plugin/orbitboot.prx` es un plugin VSH: cada vez que arranca el XMB (activar
el CFW, salir de un juego…) abre Orbit en su lugar.

1. Copia `plugin/orbitboot.prx` (en el zip de la Release: `seplugins/orbitboot.prx`)
   a `ef0:/seplugins/orbitboot.prx`.
2. Añade esta línea a `ef0:/seplugins/vsh.txt`, `game.txt` y `pops.txt`
   (créalos si no existen):
   ```
   ef0:/seplugins/orbitboot.prx 1
   ```
3. En el menú de recuperación de PRO, comprueba que los plugins VSH están activados.

Para ir al XMB:
- **HOME → Sí** dentro de Orbit: deja `xmb.flag` y el plugin deja pasar al XMB una vez.
- Mantener **L** mientras arranca el XMB: salta Orbit esa vez.
- Mantener **R** mientras arranca el XMB: PRO no carga ningún plugin VSH (rescate).

En `vsh.txt` abre Orbit en lugar del XMB; en `game.txt` / `pops.txt` hace que
«Salir del juego» (HOME) vaya directo a Orbit sin arrancar antes el XMB.
Mantén **L** al salir del juego para ir al XMB. También aplica la velocidad
de CPU elegida para el juego en el menú START y mide el tiempo de juego.

Al arrancar, Orbit pinta la lista guardada en `cache.txt` al instante y
comprueba la memoria en segundo plano; si hay juegos nuevos o borrados, la
lista se actualiza sola. Los iconos ya procesados se guardan en `icons/` y los
sonidos generados en `sfx.bin` (bórralo para regenerarlos).

Tras comprobar la lista, Orbit prepara en segundo plano, juego a juego y solo
mientras no te mueves, todo lo que necesita: icono (`icons/`), fondo ya
desenfocado (`art/`, unos 280 KB por juego) y música SND0 copiada fuera del
ISO/CSO (`snd/`). Así desde el primer recorrido nada se descomprime al vuelo.
La música de los dos juegos vecinos se mantiene en RAM para que suene al
llegar. Lo que pertenece a juegos que ya no están se borra, y al terminar deja
`precache.log` con lo que ha generado y cuánto ha tardado.
`boot.log` guarda los tiempos del último arranque.

Para desinstalar, borra la línea de los tres archivos o pon `0` en lugar de `1`.

Compilar el plugin: `cd plugin && make`.

## Compilar

Necesita el toolchain [pspdev](https://github.com/pspdev/pspdev) (incluye
`libintrafont`, `libpng`, `zlib` y `kubridge`). En macOS con Homebrew en
`/usr/local` (Intel) usa el build `pspdev-macos-*-intel-x86_64`; el ARM pide
librerías en `/opt/homebrew`.

```bash
export PSPDEV=~/pspdev PATH=~/pspdev/bin:$PATH
make                 # EBOOT.PBP (recompila kmod/orbitctl.prx si cambia)
make -C plugin       # plugin/orbitboot.prx
```

O con Docker, sin instalar nada:

```bash
docker run --rm -v "$PWD":/src -w /src pspdev/pspdev:latest sh -c "make -C plugin && make"
```

Cada push a `main` compila en GitHub Actions; un tag `vX.Y` publica una
Release con el zip listo para copiar (`PSP/GAME/ORBIT/EBOOT.PBP` +
`seplugins/orbitboot.prx`).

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
src/osk.c      teclado en pantalla del sistema (renombrar, buscar)
src/plugins.c  plugins por juego (reescribe game.txt/pops.txt y lo restaura)
src/usb.c      modo USB (drivers usbstor* del firmware vía kubridge)
```

## Pendiente / ideas

- Probar arranque real en ARK-4 y PRO-C (en emulador solo se valida la UI).
- ZSO/DAX, UMD físico (la PSP Go no tiene). Ver [ROADMAP.md](ROADMAP.md).

## Licencia

[MIT](LICENSE) © 2026 Jorge Garrido
