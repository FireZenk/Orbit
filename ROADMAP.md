# Orbit · Hoja de ruta

Esfuerzo: ● bajo · ●● medio · ●●● alto. Marca `[x]` al terminar.

## Launcher

### Alto impacto
- [x] **L1 · Música del juego al enfocarlo** ●● — reproducir `SND0.AT3` (fragmento de la banda sonora, como el XMB) con fundido al cambiar de juego.
- [x] **L2 · Sonidos de navegación** ● — tic al mover, *whoosh* al cambiar de categoría, sonido al lanzar. Desactivables.
- [x] **L3 · Ficha del juego** (○) ●● — PIC0, tamaño, región, ID, "jugado hace 3 días" y progreso leído de las partidas guardadas ("Capítulo 4 – 12:30 h").
- [x] **L4 · Continuar** ● — pestaña con los 8 últimos juegos lanzados (L desde *Todos*).
- [x] **L5 · Menú rápido (START)** ●● — por juego: favorito, CPU Auto/222/266/333 (la aplica `orbitboot.prx`), ocultar. Global: fondo, orden, sonidos, música, mostrar ocultos, estilo de reloj. Comprobado en la PSP Go: 333/166 MHz se mantiene en juego (`cpu.log`). Añadido después: plugins on/off por juego (reescribe `game.txt`/`pops.txt` antes de lanzar y lo restaura al volver) e idioma español/inglés (o el del sistema). *Probar plugins en la PSP.*

- [x] **L15 · Emuladores GB / GBA** ●● — ROMs en `/ROMS`, pestañas GB y GBA, arranque directo del núcleo de RetroArch (Gearboy / gpSP), carátulas libretro, partidas en la ficha. Probado en PSP Go con RetroArch 1.22.2 (Gambatte reinicia la consola: descartado).
- [x] **L22 · Más emuladores** ●● — tabla de 20 consolas en `src/systems.c` (carpeta + extensión → consola, núcleos por orden), una pestaña por consola con juegos, `core_<id>=` en `orbit.cfg`, partidas de cualquier carpeta de núcleo. Solo GB/GBC/GBA probados en PSP Go

### Medio
- [ ] **L6 · Iconos animados** ●●● — vídeo `ICON1.PMF` en el foco.
- [ ] **L7 · Vista en cuadrícula** ●● — alternativa al carrusel para bibliotecas grandes.
- [x] **L8 · Búsqueda** ●● — SELECT abre el teclado del sistema; coincidencia sin mayúsculas, tildes ni signos (título, original o ID), resultados en una pestaña propia. El fondo pasa al menú START.
- [x] **L18 · Juegos nuevos** ● — `seen.txt` guarda cuándo apareció cada juego (Finder conserva la fecha del archivo); etiqueta *NUEVO* 3 días, orden *Añadidos* (□), aviso y foco al último tras la conexión USB.
- [x] **L19 · Batería en %** ● — número junto al icono y tiempo restante en el menú START (el XMB solo muestra el icono).
- [x] **L20 · Títulos largos** ● — se desplazan en vez de cortarse con "…".
- [x] **L21 · Tiempo de juego** ●● — `orbitboot.prx` cuenta en el juego (pasos de 1 s del RTC; un paso con aviso de suspensión de `scePowerRegisterCallback` o un salto de más de 10 s no cuenta) y lo escribe en `playtime.pending` cada 5 min y al salir; Orbit lo suma a `playtime.txt` al arrancar (sesiones > 24 h descartadas). Fila *Tiempo* en la ficha y en la línea de *Continuar*. Probado en PPSSPP con un `playtime.pending` escrito a mano. *Probar en la PSP Go: suspender a mitad, salir con HOME y con L, juego PS1, RetroArch.*
- [ ] **L9 · Colecciones** ● — subcarpetas de `ISO/` como pestañas (la barra ya se desplaza: caben las que hagan falta).
- [x] **L10 · Arranque instantáneo** ●● — lista desde `cache.txt` al instante con verificación en segundo plano, caché de iconos procesados (`icons/`), y salida de los juegos directa a Orbit sin pasar por el XMB. Después: precarga en segundo plano de iconos, fondos (`art/`) y música (`snd/`) de todos los juegos tras el primer escaneo, música de los vecinos en RAM y limpieza de lo huérfano. *Probar música en la PSP.*
- [x] **L16 · Barra de pestañas desplazable** ● — tira entre L y R que se desplaza para mantener visible la pestaña activa, con flechas si hay más; deja sitio a más emuladores y colecciones.
- [x] **L17 · Conexión USB** ● — desde START, sin salir al XMB: drivers `usbstor*` del firmware vía kubridge (lista de ARK-4), loader en pausa mientras el ordenador tiene la memoria y reescaneo al salir. *Probar en la PSP Go (`usb.log`).*
- [x] **L11 · Espacio libre** ● — memoria interna y M2, al pie del menú START (la barra superior ya no tiene sitio).

### Extras
- [x] **L12 · Paralaje** ● — fondo y portada con distinta profundidad al desplazarse. Capas lejanas por posición en la lista y con retraso al desplazarse; las partículas, más cerca, se mueven más.
- [ ] **L13 · Color de acento fijo** ● — tema elegido en vez de dinámico.
- [x] **L14 · Gestión de juegos** ●● — borrar y renombrar con confirmación. Renombrar con el teclado del sistema (`titles.txt`, vacío = original); borrar ISO/CSO/ROM o la carpeta del EBOOT, conserva partidas, la lista se rehace sola.

## Pantalla con la tapa cerrada

### Alto impacto
- [x] **C1 · Apagar pantalla tras N minutos** ●● — retroiluminación desde el módulo de kernel; L/R la despierta.
- [x] **C2 · Estilos de reloj** ●● — trazos, analógico, flip clock, minimal. Cambio con L/R.
- [x] **C3 · Animación de carga** ● — barra de energía con destello, onda al enchufar, aviso "Carga completa".
- [x] **C4 · Modo noche** ●● — desde cierta hora: tonos cálidos, menos brillo, sin partículas. Opción Auto (22–7 h) / Siempre / No; tinte multiplicado sobre todo el reloj.

### Medio
- [x] **C5 · Último juego** ● — icono pequeño + "Wipeout Pulse · hace 2 h".
- [ ] **C6 · Fondo en diapositivas** ●● — PIC1 de favoritos rotando con fundido lento.
- [x] **C7 · Movimiento antiquemado** ● — el reloj se desplaza unos píxeles cada minuto.
- [x] **C8 · Aviso de batería baja** ● — reloj teñido de rojo (≤ 15 % sin cargador). *Probar en la PSP.*

### Extras
- [ ] **C9 · Mini calendario del mes** ● — al pulsar L/R.
- [ ] **C10 · Segundos visibles** ● — opcional.
- [ ] **C11 · Hora en palabras** ● — "Son las cinco menos diez".

## Hecho
- Carrusel con fondos dinámicos, categorías, favoritos, orden, salto por letra.
- Sin duplicados en PSP Go (alias `ms0:` → `ef0:`).
- Plugin VSH `orbitboot.prx`: Orbit sustituye al XMB.
- Reloj de tapa cerrada (trazos + órbita).
