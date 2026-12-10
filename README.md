# CasioDoom

A port of the original **DOOM** to the **CASIO fx-9860GIII** graphing
calculator, as an add-in: 128×64 pixels, 1 bit per pixel, no sound.

![Screenshots from the PC test build](docs/screenshots.png)

> **Status: runs on a real fx-9860GIII** (release
> [v0.1.0](https://github.com/aurasscz/CasioDoom/releases/tag/v0.1.0)),
> smoothly according to the first tester(Thanks to ja1pr). The same code also runs in a PC
> test build, which replays the original `DEMO1–3` in sync with the
> original game. Getting there took two fixes after tests on hardware, both
> for *Out of memory*:
>
> - An add-in gets only ≈ 37 KB of heap on the calculator, far less than
>   expected, so the memory layout was reworked (see [Memory](#memory)).
> - The storage memory can split `DOOM.CWD` into pieces. Since `DOOM.CWD`
>   version 4 the add-in reads it in place anyway (see
>   [Fragmented storage](#fragmented-storage)); a file made by an older
>   converter has to be converted again.

## Why

No DOOM port existed for the fx-9860GIII. The machine is a tough target: a
128×64 monochrome LCD, roughly 100 KB of RAM for an add-in and 3 MB of
storage, while the original game wants 4 MB of RAM and a 4–12 MB data file.
This project is an attempt to fit the *real* game into it, original game
logic included, rather than a look-alike.

## Based on

This is a derivative of the original DOOM source code released by
id Software:

- **<https://github.com/id-software/DOOM>** (`linuxdoom-1.10`), © id Software,
  released under the GNU General Public License.

All credit for the game goes to id Software. This repository contains only
source code. **No game data is included**: you need the shareware
`doom1.wad` or a copy of the game you own. DOOM is a registered trademark of
id Software LLC; this is an unofficial fan project, not affiliated with or
endorsed by id Software, Bethesda or CASIO.

The add-in is built on [gint](https://git.planet-casio.com/Lephenixnoir/gint)
and the [fxSDK](https://git.planet-casio.com/Lephenixnoir/fxsdk) by
Lephenixnoir. The idea of reading the WAD straight from flash comes from
CGDoom, the fx-CG port.

## What is kept

- the complete original game logic (monsters, weapons, doors, lifts,
  switches, teleporters, secrets, all five skill levels),
- menus: new game / episode / skill, options, 6 save slots, help, quit,
- status bar with the face, automap (zoom, follow, grid, marks),
- intermission tally and episode map, finale texts, the DOOM II cast,
- the "melt" screen wipe and the title loop with demos,
- cheats: they cannot be typed on a calculator, so they are in
  *Options → Cheats* (IDDQD, IDFA, IDKFA, IDCLIP, IDDT).

Missing: sound and music, colour, multiplayer, demo recording, low detail
mode. The view has two sizes only (with status bar / full screen), and a
saved game is named after its level because there is no way to type a name.

## How it works

**The WAD is never loaded.** The calculator has far too little RAM for even
one level. A converter (`tools/wad2calc.py`) turns a DOOM WAD into a
"calculator WAD", `DOOM.CWD`, in which levels are stored as ready-to-use,
pointer-free structures. At start-up the add-in locates every sector of that
file in the flash chip, which is visible in the CPU's address space, and
then reads level geometry, textures and sprites **directly from flash**.
Only what changes during play lives in RAM (see [Memory](#memory)).

### Memory

On an fx-9860GIII an add-in gets much less RAM than the hardware has: gint
leaves ≈ 4.7 KB of its own 32 KB area, and the system heap gives one block
of 32 KB (the start-up error on the first real test printed exactly that).
The upper half of the 512 KB RAM is used by the OS on these models and is
off limits. So the game spreads its data over several kinds of memory:

| where | what | size |
|---|---|---|
| heap (gint area + system heap) | 128×64 frame buffer + 1-bit copy | 9 KB |
| | sectors, lines, sides, other level state | 9–21 KB depending on the level |
| | HUD, tables, keys… | ≈ 4 KB |
| on-chip XYRAM / ILRAM | renderer per-frame tables (visplanes, drawsegs, openings, clip lists) | ≈ 20 KB |
| SPU memory PRAM0 | things: monsters, items, scenery (`mobj_t`) | 11–60 KB depending on the level and skill |
| static variables | | 6 KB (gint's fixed RAM section, nearly full) |

- **The heap** is every free block of the system heap (it can be split
  into several) plus what is left of gint's area. 12 KB of the system heap
  are given back to the OS: the file system needs them for saving.
- **On-chip memory** (16 KB XYRAM and 4 KB ILRAM inside the CPU) is wiped
  by gint whenever the OS runs (file access, the MENU key), so only tables
  that are rebuilt for every frame are kept there.
- **PRAM0** is 160 KB of program memory of the sound processor, which the
  calculator does not use. It can only be read and written 32 bits at a
  time, so `mobj_t` consists of 32-bit fields only and is copied and
  cleared with word loops (`Z_MallocWords`, `Z_CopyWords` in `z_zone.c`).
  If PRAM0 fails the start-up test the things go to the heap as before
  (then only the smallest levels fit). Hold **`F1`** while the add-in
  starts to skip PRAM0 deliberately. PRAM0 is probably cleared when the
  calculator switches itself off while DOOM is in the background; DOOM
  detects that and stops with a message instead of running on with
  garbage.
- The per-block thing lists of the blockmap are hashed into 256 lists
  (1 KB) instead of one per block (up to 13 KB on large levels).

The loading screen shows how much memory DOOM got, e.g. `RAM 37K PRAM0
159K`. Peak heap use measured in the PC build with the calculator's
amounts: 24–34 KB on E1M1–E1M9, with 11–60 KB of PRAM0.

To make it fit at all the level data is split into a constant part in flash
and a small mutable part in RAM, a pressed switch is one bit per wall side,
scrolling walls are handled by the renderer, the state and monster tables
are constants in ROM, and things that never move use only part of `mobj_t`.
When memory still runs low the game leaves out pure scenery (lamps,
corpses) while loading a level.

### Fragmented storage

The storage memory keeps a file in 512-byte sectors that need not lie one
after another in flash, and *Optimization* does not always make
`DOOM.CWD` contiguous. Until version 3 of the file format, every lump that
crossed a gap between two pieces was copied to the heap, and a single map
lump can be up to 60 KB (E1M6), much more than the whole heap. Version 4
avoids every copy that matters:

- Gaps can only fall on multiples of 512 bytes of the file. The converter
  puts level data, the texture/flat/sprite tables, the light tables and
  wall textures on such a border, and pads them so that no record
  (line, seg, node…), texture column or post list crosses one. The engine
  reads them through a table of sector addresses (`W_LumpSectors`,
  `W_REC` in `w_wad.h`); the tables of a level go to PRAM0.
- Pictures (sprites, status bar, menus, full-screen pages) are laid out so
  that the header with the column table and each column lie in one
  sector; columns past a gap are found with `W_Rebase`.
- Demos are read a few bytes at a time instead of copied (DEMO1 is 20 KB).
- Only a flat (1 KB) that crosses a gap is still copied, and only while it
  is drawn.

The padding costs about 4 % of the file size. The PC build simulates a
scattered file with `-frag N [-fragseed S]`; all levels and demos run the
same in it as with a contiguous file, up to the 64 pieces the add-in
accepts (and far beyond).

**Converter.** It drops sound and music, converts the palette to 64 grey
levels, composes and shrinks wall textures, sprites and flats, and replaces
the font, status bar and menu art with versions made for 128×64.

**Display.** The renderer draws into an 8-bit grey buffer, so distance
lighting works as in the original; the finished frame is then reduced to
1 bit with an 8×8 ordered dither and a contrast stretch. Damage and pickups
briefly darken / brighten the picture instead of changing the palette.

**Fidelity.** The game code is the original; only data access was changed.
The demos in the shareware WAD play back in sync, which is a good test that
the logic is intact.

## Getting it onto the calculator

1. **Convert a WAD** (Python 3, no extra packages):

   ```sh
   python3 tools/wad2calc.py doom1.wad                    # shareware -> DOOM.CWD (2.0 MB)
   python3 tools/wad2calc.py doom.wad  --maps E1M1-E1M9   # one episode only
   python3 tools/wad2calc.py doom2.wad --maps MAP01-MAP06 --shift 2
   ```

   The file has to fit into the 3 MB storage together with the add-in, so
   pick a subset of maps for the registered game or DOOM II.
   `--shift 0/1/2` selects full / half (default) / quarter size graphics.

2. **Build the add-in** with the fxSDK and gint ≥ 2.9:

   ```sh
   fxsdk build-fx          # produces CasioDoom.g1a
   ```

   `.github/workflows/build.yml` does the same on GitHub Actions and
   publishes the `.g1a` as an artifact (*Actions → build → Artifacts*).

3. **Install.** On the calculator run *MEMORY → Storage Memory →
   Optimization* first (recommended: the add-in accepts `DOOM.CWD` in at
   most 64 pieces), then copy `DOOM.CWD` and `CasioDoom.g1a` to the root
   of the storage memory over USB and start the **DOOM** add-in. A
   `DOOM.CWD` made by an older converter is refused with a message: convert
   the WAD again.

Saved games (`DOOMSAV0.DSG`…`DOOMSAV5.DSG`) and settings (`DOOM.CFG`) are
written to the storage memory. Saved games from an older build of the
add-in are not accepted by a newer one when the layout of `mobj_t` or the
`DOOM.CWD` version changed.

## Controls

| key | action |
|---|---|
| arrows | move / turn |
| `SHIFT` | fire |
| `ALPHA` | use / open |
| `OPTN` (hold) | strafe instead of turning |
| `VARS` (hold) | run |
| `F5` / `F6` | step left / right |
| `1`–`7` | weapons |
| `F1` | automap (`+`/`−` zoom, `0` whole map, `X,θ,T` follow, `log` grid, `ln` mark, `sin` clear marks) |
| `F2` / `F3` | save / load |
| `F4` | brightness (5 levels) |
| `+` / `−` | full screen ↔ status bar |
| `EXIT` | menu / back |
| `EXE` | confirm ("yes"), repeat the last message |
| `DEL` | one menu level back |
| `AC/ON` | pause |
| `MENU` | calculator main menu |

## PC test build

`src/host` is a head-less build of the same engine with virtual time,
scripted keys and frame dumps:

```sh
make -C src/host
python3 tools/wad2calc.py doom1.wad -o test.cwd --endian little
src/host/doomhost -wad test.cwd -warp 1 1 -frames 300 -dump frames -every 20 \
    -keys "50:up 150:-up 160:fire 165:-fire"
src/host/doomhost -wad test.cwd -playdemo DEMO1 -frames 3000   # sync test
```

Other options: `-heap N` (default 37552, the heap a real fx-9860GIII
gives; 1.5 times that in a 64-bit build, whose structures are bigger),
`-pram N` (PRAM0 size, default 160 KB; `-pram 0` = no PRAM0), `-frag N`
(simulate a file split into N pieces of equal size; with `-fragseed S`
at random sector borders), `-skill 1-5`, `-exitlevel T`, `-finale T`.
On exit it prints how much heap and PRAM0 the level used.
`make -C src/host clean all CC="gcc -m32"` builds it with the
calculator's structure sizes.

## Layout

| | |
|---|---|
| `tools/wad2calc.py` | WAD → `DOOM.CWD` converter |
| `tools/gentables.c` | generator of `src/r_viewtab.c` (tables for a 128 pixel wide view) |
| `src/*.c` | the engine (modified `linuxdoom-1.10`) |
| `src/fx/i_fx.c` | calculator layer (gint): display, keys, timer, files, WAD in flash |
| `src/host/` | PC test build |
| `CMakeLists.txt` | fxSDK build |

## How it was made

The port, the converter and this documentation were written by an AI coding
agent, [Claude Code](https://claude.com/claude-code) by Anthropic, in a
single session of roughly seven hours, directed by the repository owner. No
calculator was attached to that session;

A quick note from the repo owner: the two memory problems found by the first tests on hardware were fixed in later sessions, so the cost is ≈ 60USD just for code in this project.
Also Anthropic doesn't allow Claude to mention the specific model, but if was the F5.2 and later O5.5 (Extra, Ultracode) with the bug fixes. Enjoy! :)

Usage of that session as reported by the tool when this file was written:

| | |
|---|---|
| output tokens | ≈ 0.33 million |
| fresh input tokens | ≈ 0.05 million |
| cached context written | ≈ 1.1 million |
| cached context re-read | ≈ 57 million |
| cost | **≈ 42 USD** |

## License

CasioDoom is distributed under the **GNU General Public License, version 2**
(see `LICENSE`), the licence under which id Software released the DOOM
source code. The file is the licence text exactly as it ships in the
upstream repository. (Many source files still carry the header of the older
"DOOM Source Code License", as they do upstream; the GPL release supersedes
it.)

CasioDoom port: Copyright (C) 2026 aurasscz. Written with
[Claude Code](https://claude.com/claude-code) (Anthropic).
DOOM source code: Copyright (C) 1993-1996 id Software, Inc.

If you redistribute or modify this project, the GPL requires you to keep
these copyright notices (in the files and on the in-game credits page)
intact and to state what you changed. The parts written for this port may
also be used under any later version of the GPL. Game data is not covered
and not included.
