# Orbit · Hoja de ruta

Esfuerzo: ● bajo · ●● medio · ●●● alto. Marca `[x]` al terminar.

## Launcher

### Alto impacto
- [x] **L1 · Música del juego al enfocarlo** ●● — reproducir `SND0.AT3` (fragmento de la banda sonora, como el XMB) con fundido al cambiar de juego. *Pendiente de probar con un AT3 real.*
- [x] **L2 · Sonidos de navegación** ● — tic al mover, *whoosh* al cambiar de categoría, sonido al lanzar. Desactivables.
- [x] **L3 · Ficha del juego** (○) ●● — PIC0, tamaño, región, ID, "jugado hace 3 días" y progreso leído de las partidas guardadas ("Capítulo 4 – 12:30 h").
- [x] **L4 · Continuar** ● — pestaña con los 8 últimos juegos lanzados (L desde *Todos*).
- [ ] **L5 · Menú rápido (START)** ●● — por juego: CPU 222/266/333, plugins on/off, ocultar, favorito. Global: estilo, sonidos, idioma.

- [x] **L15 · Emuladores GB / GBA** ●● — ROMs en `/ROMS`, pestañas GB y GBA, arranque directo del núcleo de RetroArch (Gearboy / gpSP), carátulas libretro, partidas en la ficha. Probado en PSP Go con RetroArch 1.22.2 (Gambatte reinicia la consola: descartado).

### Medio
- [ ] **L6 · Iconos animados** ●●● — vídeo `ICON1.PMF` en el foco.
- [ ] **L7 · Vista en cuadrícula** ●● — alternativa al carrusel para bibliotecas grandes.
- [ ] **L8 · Búsqueda** ●● — teclado rápido, además del salto por letra.
- [ ] **L9 · Colecciones** ● — subcarpetas de `ISO/` como pestañas.
- [x] **L10 · Arranque instantáneo** ●● — lista desde `cache.txt` al instante con verificación en segundo plano, caché de iconos procesados (`icons/`), y salida de los juegos directa a Orbit sin pasar por el XMB.
- [ ] **L11 · Espacio libre** ● — memoria interna y M2 en la barra superior.

### Extras
- [ ] **L12 · Paralaje** ● — fondo y portada con distinta profundidad al desplazarse.
- [ ] **L13 · Color de acento fijo** ● — tema elegido en vez de dinámico.
- [ ] **L14 · Gestión de juegos** ●● — borrar y renombrar con confirmación.

## Pantalla con la tapa cerrada

### Alto impacto
- [x] **C1 · Apagar pantalla tras N minutos** ●● — retroiluminación desde el módulo de kernel; L/R la despierta. *Pendiente de probar en la PSP.*
- [x] **C2 · Estilos de reloj** ●● — trazos, analógico, flip clock, minimal. Cambio con L/R. *Comprobar en la PSP que L/R se pulsan con la tapa cerrada.*
- [x] **C3 · Animación de carga** ● — barra de energía con destello, onda al enchufar, aviso "Carga completa".
- [ ] **C4 · Modo noche** ●● — desde cierta hora: tonos cálidos, menos brillo, sin partículas.

### Medio
- [ ] **C5 · Último juego** ● — icono pequeño + "Wipeout Pulse · hace 2 h".
- [ ] **C6 · Fondo en diapositivas** ●● — PIC1 de favoritos rotando con fundido lento.
- [ ] **C7 · Movimiento antiquemado** ● — el reloj se desplaza unos píxeles cada minuto.
- [ ] **C8 · Aviso de batería baja** ● — reloj teñido de rojo.

### Extras
- [ ] **C9 · Mini calendario del mes** ● — al pulsar L/R.
- [ ] **C10 · Segundos visibles** ● — opcional.
- [ ] **C11 · Hora en palabras** ● — "Son las cinco menos diez".

## Hecho
- Carrusel con fondos dinámicos, categorías, favoritos, orden, salto por letra.
- Sin duplicados en PSP Go (alias `ms0:` → `ef0:`).
- Plugin VSH `orbitboot.prx`: Orbit sustituye al XMB.
- Reloj de tapa cerrada (trazos + órbita).
