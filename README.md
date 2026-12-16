# Orbit — a modern launcher for PSP / PSP Go

[![Build](https://github.com/FireZenk/Orbit/actions/workflows/build.yml/badge.svg)](https://github.com/FireZenk/Orbit/actions/workflows/build.yml)
[![Release](https://img.shields.io/github/v/release/FireZenk/Orbit)](https://github.com/FireZenk/Orbit/releases/latest)
[![License: MIT](https://img.shields.io/badge/license-MIT-blue.svg)](LICENSE)

**English** · [Español](README.es.md)

![Orbit](docs/screenshot.png)

A fast homebrew launcher that replaces the XMB for playing games: an animated
horizontal carousel, dynamic backgrounds built from each game's artwork
(blurred, moving PIC1/ICON0, Ken Burns over the art, particles tinted with the
dominant colour) and direct boot through the CFW.
It sounds too: synthesised navigation effects and each game's soundtrack
snippet (`SND0.AT3`, like the XMB) when you stop on it.

![Info sheet](docs/info.png)

## What it reads

| Format | Path | Boot |
|---|---|---|
| ISO / CSO (v1) | `ms0:/ISO`, `ef0:/ISO` (+1 level of subfolders, except `VIDEO`) | Inferno, apitype UMDEMU |
| PSN EBOOT (`EG`) | `*/PSP/GAME/*/EBOOT.PBP` | NP9660/UMD |
| PS1 / POPS (`ME`) | `*/PSP/GAME/*/EBOOT.PBP` | POPS |
| Homebrew (`MG`) | `*/PSP/GAME/*/EBOOT.PBP` | MS2 / EF2 |
| ROMs of 20 consoles (GB, GBA, NES, SNES, Mega Drive...) | `*/ROMS/**` (up to 3 levels) | RetroArch core ([Emulators](#emulators)) |

`ef0:` is the PSP Go internal storage; `ms0:` is the M2 card.

## Controls

| Button | Action |
|---|---|
| ←/→ (or stick) | Move (hold = accelerated scroll) |
| ↑/↓ | Jump to the previous/next letter (in *Recent*, *Added* and *Continue*: ±5) |
| L / R | Tab: Continue · All · PSP · PS1 · one per console (GB, GBA, NES...) · Homebrew · Favorites (consoles with no games are hidden; the bar scrolls when they don't fit) |
| ○ | Game info: PIC0, region, size, last save |
| ✕ | Play |
| START | Options. Per game: favorite, CPU speed, plugins, rename, hide, delete. Orbit: USB connection, background, sort, sounds, music, show hidden, clock, night mode, language; free space |
| △ | Toggle favorite |
| □ | Sort: A-Z · Recent (played) · Added |
| SELECT | Search (system keyboard) |
| HOME / PS | Exit to the XMB (also with the plugin) |

*Continue* shows the last 8 games launched from Orbit.

**What the XMB doesn't do** (and Orbit does):
- **Search** (SELECT): type part of the name; case, accents, spaces and
  punctuation don't matter (`pokemon` finds *Pokémon*), and the disc ID or the
  original name of a renamed game work too. Results show up in a "search" tab
  (L/R to leave); an empty search removes it.
- **New games**: Orbit records in `seen.txt` when it first saw each game (the
  file date is useless: the computer keeps it when copying). Games copied in
  the last 3 days and not yet played get a *NEW* badge, the *Added* sort puts
  them first, and after a USB session Orbit tells you how many there are and
  focuses the newest.
- **Battery %** next to the icon, and the time left (or *charging* /
  *plugged in*) in the START menu.
- **Long titles** in full: if they don't fit, they scroll after a moment on
  the game instead of being cut.
- **Play time** per game ("12 h 30 min" in the info sheet and the *Continue*
  tab). `orbitboot.prx` (in `game.txt` / `pops.txt`) measures how long the
  game really ran, leaving out the time the console was suspended, and leaves
  it in `playtime.pending`; Orbit adds it to `playtime.txt`
  (`<seconds>\t<path>`) the next time it starts. Only games started from
  Orbit (and EBOOTs started from the XMB) are counted; sessions over 24 h are
  discarded as bogus. `playtime.last` keeps the last sessions it added.

**Per-game CPU speed** (Auto · 222 · 266 · 333 MHz) is applied by
`orbitboot.prx` when the game starts, so it needs the line in `game.txt` /
`pops.txt`; *Auto* keeps the CFW's. When it applies it, the plugin writes to
`cpu.log` the speed before, right after and 10 s into the game.

**Per-game plugins.** PRO only has one list for every game
(`seplugins/game.txt`, `pops.txt` for PS1). In *Options → Plugins* you turn
each plugin on or off for the focused game (`*` = differs from the CFW); it is
saved in `ORBIT/plugins.txt`. Right before launching, Orbit backs up the CFW
list (`plugbak*.txt`) and rewrites it with those changes; when you come back to
Orbit (or if the launch fails) it restores the original. `orbitboot.prx` is
never listed or touched.

**Rename** opens the system keyboard; the name is saved in `ORBIT/titles.txt`
and leaving it empty restores the original. **Delete** asks for confirmation
(✕ Delete / ○ Cancel) and removes the ISO/CSO or ROM, or the whole
`PSP/GAME/<game>` folder for EBOOTs; save data is kept.

**Language**: Spanish or English; *System* follows the PSP language.

**USB connection** (START → Orbit): the PSP storage shows up on the computer
without leaving to the XMB (on the PSP Go, the internal `ef0:`; the M2 card if
present). It loads the firmware USB drivers with kubridge, like the ARK-4
menu. While it is active Orbit doesn't touch the storage (preloading and music
pause); leaving with ○ rescans and the copied games appear. Eject the PSP on
the computer before leaving. What each step returned is logged in `usb.log`.

## Install on the PSP Go

1. Download `Orbit-<version>.zip` from [Releases](https://github.com/FireZenk/Orbit/releases/latest)
   (or the artifact of the latest build in [Actions](https://github.com/FireZenk/Orbit/actions)).
2. Copy `PSP/GAME/ORBIT/EBOOT.PBP` from the zip to the internal storage
   (`ef0:`) or the M2 card (`ms0:`), at the same path.
3. Open *Game → Orbit* from the XMB.

The first run scans everything and creates `cache.txt` in its folder; after
that it starts almost instantly. It stores `orbit.cfg` (settings, last game)
`meta.txt` (favorites, last played) and `playtime.txt` (time played).

Requires **ARK-4** or **PRO/PRO-C** CFW (same `SystemCtrlForUser` NIDs).
Without a CFW it shows a warning instead of booting games.

## Emulators

Orbit lists the ROMs in `ms0:/ROMS` and `ef0:/ROMS` and opens them with
**RetroArch for PSP**: it launches the core directly
(`<RetroArch>/CORES/<core>_libretro.PBP`) passing it the ROM, skipping the
RetroArch menu. Leaving the emulator brings you back to Orbit (with the
`orbitboot.prx` plugin). Each console gets its own tab once it has games.

A folder named after a console (case, spaces, `-` and `_` don't matter:
`ROMS/Mega Drive`, `ROMS/megadrive`) decides for everything inside it, up to
3 levels deep (`ROMS/GB/Eris Games/...`); that is how shared extensions
(`.bin`, `.dsk`, `.rom`, `.zip`) are told apart. Outside such a folder only
the unambiguous extensions count; the ones in brackets below only work inside the console's folder.

| Console | Folder names | Extensions | Cores (first found wins) |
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
| Arcade (MAME 2003) | Arcade · MAME | only `.zip` | `mame2003_plus`, `mame2003` |
| PICO-8 | PICO8 | `.p8` `.p8.png` | `retro8` |
| WASM-4 | WASM4 | `.wasm` | `wasm4` |

1. Install RetroArch PSP in `PSP/GAME/RetroArch/` with the cores you want in
   `CORES/` (the official package ships all of the above). Orbit looks in any
   `PSP/GAME/*/CORES`. To force a core, add `core_<id>=<path>` to `orbit.cfg`,
   with the id from `src/systems.c` (`gb`, `gba`, `nes`, `snes`, `md`, `sms`,
   `gg`, `pce`, `ngp`, `ws`, `lynx`, `a7800`, `coleco`, `msx`, `zx`, `cpc`,
   `c64`, `arcade`, `pico8`, `wasm4`), e.g.
   `core_gba=ms0:/PSP/GAME/RetroArch/CORES/gpsp_libretro.PBP`.
   `gambatte` is the last resort for GB: on the PSP Go (RetroArch 1.22.2) it
   reboots the console when starting a game.
2. Copy the ROMs to `ROMS/`, better uncompressed. `.zip` is only taken inside
   a console folder; arcade sets must match MAME 2003 (0.78).
3. Some cores need BIOS files in `PSP/RETROARCH/SYSTEM` (Lynx, ColecoVision,
   MSX, among others): see the core's page on docs.libretro.com.
4. Artwork (optional), with the same name as the ROM:
   `boxart/<name>.png` (or `Named_Boxarts/`, or next to the ROM) for the
   carousel, and `snap/<name>.png` (or `Named_Snaps/`) for the info sheet.
   libretro thumbnail packs work as is; large images are scaled down
   automatically (max. 2048 px, 2 MB). Without artwork a card in the console's
   colour is drawn. A PICO-8 `.p8.png` cart is its own cover.

Only Game Boy, Game Boy Color and Game Boy Advance have been tried on a real
PSP Go so far; the other cores are the ones RetroArch ships for PSP, and how
well they run is up to each one.

The title comes from the file name without tags (`(Europe)`, `[!]`,
numbering); the region from those tags or the GBA code. A `.gb` with a colour
header counts as GBC. The info sheet shows the last RetroArch save
(`PSP/RETROARCH/SAVEFILES/**.srm` or `SAVESTATES/**.state`, any core folder).

## Closed-slider clock (PSP Go)

When you close the slider, Orbit switches to a matching clock: hand-drawn
digits that redraw themselves when the minute changes, a "moon" that orbits
once per minute, date and battery, over the focused game's colours. While
closed it lowers the CPU to 222 MHz and draws at 30 fps. Opening it goes back
to the carousel.

| Strokes | Analog |
|---|---|
| ![Strokes](docs/clock.png) | ![Analog](docs/clock-analog.png) |
| **Flip** | **Minimal** |
| ![Flip](docs/clock-flip.png) | ![Minimal](docs/clock-minimal.png) |

**Night mode** (Options): from 22:00 to 07:00, or always, the clock switches
to warm tones, lowers the brightness and drops the particles.

With the slider closed: **L / R** changes the style. When plugged in, it shows
a charge bar and a full-charge notice. After 2 minutes without touching L/R
the screen fades to black and turns off the backlight (L/R or opening wakes
it up).

Only the kernel can see the slider state: `kmod/orbitctl.prx` (embedded in the
EBOOT) is extracted next to Orbit and loaded with the CFW's kubridge. Without
a CFW or on other models it does nothing.

To try it in an emulator: `make DEMO_SLIDE=1`; SELECT simulates closing/opening
and the screen turns off after 12 s.

## Replace the XMB (return to Orbit when leaving a game)

`plugin/orbitboot.prx` is a VSH plugin: every time the XMB starts (enabling
the CFW, leaving a game…) it opens Orbit instead.

1. Copy `plugin/orbitboot.prx` (in the Release zip: `seplugins/orbitboot.prx`)
   to `ef0:/seplugins/orbitboot.prx`.
2. Add this line to `ef0:/seplugins/vsh.txt`, `game.txt` and `pops.txt`
   (create them if they don't exist):
   ```
   ef0:/seplugins/orbitboot.prx 1
   ```
3. In the PRO recovery menu, check that VSH plugins are enabled.

To get to the XMB:
- **HOME → Yes** inside Orbit: leaves `xmb.flag` and the plugin lets the XMB through once.
- Hold **L** while the XMB starts: skips Orbit that time.
- Hold **R** while the XMB starts: PRO loads no VSH plugin at all (rescue).

In `vsh.txt` it opens Orbit instead of the XMB; in `game.txt` / `pops.txt` it
makes "Exit game" (HOME) go straight to Orbit without starting the XMB first.
Hold **L** when leaving the game to go to the XMB. It also applies the CPU
speed chosen for the game in the START menu and measures the play time.

On start, Orbit draws the list saved in `cache.txt` instantly and checks the
storage in the background; if games were added or removed, the list updates
itself. Processed icons are kept in `icons/` and generated sounds in `sfx.bin`
(delete it to regenerate them).

After checking the list, Orbit prepares in the background, game by game and
only while you aren't moving, everything it needs: icon (`icons/`), pre-blurred
background (`art/`, about 280 KB per game) and SND0 music copied out of the
ISO/CSO (`snd/`). So from the first pass nothing is decompressed on the fly.
The music of the two neighbouring games stays in RAM so it plays as soon as
you arrive. Anything belonging to games that are gone is deleted, and when it
finishes it writes `precache.log` with what it generated and how long it took.
`boot.log` keeps the timings of the last start.

To uninstall, remove the line from the three files or change `1` to `0`.

## Build

Needs the [pspdev](https://github.com/pspdev/pspdev) toolchain (it includes
`libintrafont`, `libpng`, `zlib` and `kubridge`). On macOS with Homebrew in
`/usr/local` (Intel) use the `pspdev-macos-*-intel-x86_64` build; the ARM one
expects libraries in `/opt/homebrew`.

```bash
export PSPDEV=~/pspdev PATH=~/pspdev/bin:$PATH
make                 # EBOOT.PBP (rebuilds kmod/orbitctl.prx when it changes)
make -C plugin       # plugin/orbitboot.prx
```

Or with Docker, nothing to install:

```bash
docker run --rm -v "$PWD":/src -w /src pspdev/pspdev:latest sh -c "make -C plugin && make"
```

Every push to `main` builds in GitHub Actions; a `vX.Y` tag publishes a
Release with a ready-to-copy zip (`PSP/GAME/ORBIT/EBOOT.PBP` +
`seplugins/orbitboot.prx`).

`tools/make_assets.py` regenerates the launcher's own icon/background.

## Test in PPSSPP

```bash
python3 tools/make_testdata.py /tmp/orbit-ms   # made-up test games (ISO, CSO, PSN, PS1, homebrew)
mkdir -p /tmp/orbit-ms/PSP/GAME/ORBIT && cp EBOOT.PBP /tmp/orbit-ms/PSP/GAME/ORBIT/
/Applications/PPSSPPSDL.app/Contents/MacOS/PPSSPPSDL --memstick=/tmp/orbit-ms \
  --nand=/Applications/PPSSPPSDL.app/Contents/Resources/assets /tmp/orbit-ms/PSP/GAME/ORBIT/EBOOT.PBP
```

`--nand` is needed so the emulator finds the `flash0` fonts.
PPSSPP has no CFW: everything works except launching games.
Default keys: ✕=Z, △=S, □=A, L=Q, R=W, SELECT=Enter, START=Space.

## Layout

```
src/main.c      startup, callbacks, CPU at 333 MHz
src/ui.c        carousel, backgrounds, bars, input, animations
src/gfx.c       GU rendering (2D), rounded 9-slice, glows, intraFont text
src/image.c     PNG → texture, rounded corners, ambient blur, accent colour
src/loader.c    scan thread + async icon/art loading around the focus
src/games.c     ms0/ef0 scan, PARAM.SFO, PBP, cache
src/iso.c       ISO9660 + CSO v1 (deflate) reader
src/launch.c    boot via sctrlKernelLoadExecVSHWithApitype
src/sctrl.S     SystemCtrlForUser imports
src/clockface.c clock digits (strokes + animation)
src/slide.c     slider state via kmod/orbitctl.prx
src/osk.c       system on-screen keyboard (rename, search)
src/plugins.c   per-game plugins (rewrites game.txt/pops.txt and restores it)
src/usb.c       USB mode (firmware usbstor* drivers via kubridge)
```

## To do / ideas

- Test real booting on ARK-4 and PRO-C (the emulator only validates the UI).
- ZSO/DAX, physical UMD (the PSP Go has none). See [ROADMAP.md](ROADMAP.md) (Spanish).

## License

[MIT](LICENSE) © 2026 Jorge Garrido
