# Wario Land 4 3DS

Native Nintendo 3DS port of *Wario Land 4*, built from the decompilation and BioRhythmicStudios'
PC port. Plan and status: [`docs/PLAN.md`](../../docs/PLAN.md).

## Installing and running

1. Install `wl4-3ds.cia` with FBI. (There is no 3DSX: see the Makefile.)
2. Put your own Wario Land 4 ROM, **USA/Europe** (`AWAE`, MD5
   `5fe47355a33e3fabec2a1607af88a404`), in `sdmc:/3ds/Wario Land 4 3DS/` as `rom.gba` (any
   `.gba` file in that folder is also found).
3. For sound, the DSP firmware must be dumped to `sdmc:/3ds/dspfirm.cdc` (DSP1, or Luma's
   "Dump DSP firmware").

The game saves to `wl4.sav` in the same folder (32 KiB, mGBA's `.sav` format, so a save from
an emulator can be copied in).

## Controls

| 3DS | GBA |
|---|---|
| A / X | A |
| B / Y | B |
| D-pad / Circle Pad | D-pad |
| L, R, START, SELECT | the same |
| SELECT + L | picture size: 1.5x or 1:1 (saved) |
| SELECT + R | Full View on/off: the levels at 400x240, 1:1 (saved) |
| touch | the bottom screen's tabs and buttons |
| START + SELECT + L + R | quit |

## The bottom screen

Drawn by the GPU (citro2d) in the same frame as the top screen (`source/bottom_3ds.c`), in the
look of the Metroid and Minish Cap ports: the drawing kit (`source/ui_kit_3ds.c`: the 5x7 pixel
font, buttons with a press flash, the tab icons, clock/Wi-Fi/battery) is Metroid's
`port_bottom_ui.c` moved to citro2d. It is redrawn only when what it shows changes, while a
button flashes and once a second. Five icon tabs, chosen by touch:

- **STATUS**: Wario's eight hearts and the heart gauge, coins, the escape timer; the passage and
  level being played with this attempt's jewel pieces (the jewel's four quarters), CD and
  Keyzer; the score and difficulty; **PAUSE/RESUME**, which presses START for the game.
- **MAP**: the six passages as buttons (the one being played until another is tapped); the
  chosen passage's levels and boss with what the save has collected.
- **STATES**: save states (below): **NEW SAVE STATE**, then the list, newest first, dragged to
  scroll. A tap on a state opens its picture and data with **LOAD**, **OVERWRITE** and **DELETE**,
  each asking for a second tap.
- **OPTIONS**: Full View, the picture size and the frame skip as buttons, kept in `settings.cfg`
  in the data folder (`source/settings_3ds.c`, one `key=value` a line); the shortcuts; the version.
  Full View cycles **OFF**, **ON** (widened with the game's own data only) and **ON + AI**
  (`ai_art=1`: also the parts generated with an AI, the door opening's Wario; off by default).
  Frame skip (`frame_skip`, as MZM's): **AUTO** (default) does not draw a frame when the game has
  fallen behind real time, so a slow scene judders instead of slowing the game down; **30 FPS**
  draws every other frame, paced; **OFF** draws every frame. The game always runs 60 steps a
  second; while frames are skipped, a sprite the game blinks is drawn if it showed in any skipped
  step (`Video3dsOamTick`).
- **DEBUG**: the counters below, once a second, the last log lines and a **SCREENSHOT** button
  (the same files as `SITE SHOT`).

The game's values are read in `source/bottom_game_3ds.c` (the game's headers and libctru's cannot
share a file).

### Save states

As in the Metroid and Minish Cap ports: any number of them, each in its own file
`states/state-<id>.wl4s` in the data folder (about 440 KiB, with a 200x120 picture of the top
screen). They do not depend on the build: a later version loads the states of an earlier one, so
updates keep them. A state holds the save (SRAM) too, as in emulators, so loading one also puts
the save file back to what it was then. A state is taken between two steps of the game's main
loop, where it waits for VBlank, which is nearly every frame; in the rare frame where it is not,
saving waits up to two seconds for it. The format and what makes it independent of the build:
`port/include/port/save_state.h`. The SD card work runs between frames
(`source/states_3ds.c`); the game stops for a moment while a state is written.

While the FTP server receives or installs a build, a banner says so on every tab. Before the
game starts (no ROM, a bad ROM) and on a crash, the text console has the bottom screen.

### The DEBUG counters (for testing)

- `frame` / `steps`: frames run, and steps of the game's main loop.
- `fps`, `I/O traps/frame`: every access the game makes to a GBA register goes through the
  exception handler (see below), so this is the number to watch for speed.
- `untranslated accesses`: GBA addresses the game reached without going through the port's
  translation, with the first few `pc exe+OFFSET addr ADDRESS`. Each is a bug to fix at that
  place in the source (`build/wl4-3ds.map` gives the function for the offset). The access was
  still carried out correctly.
- `DISPCNT`, `GPU drawn / failed / busy`, `unsupported`: the renderer. `failed` frames are frames
  the GPU renderer could not express; the screen then keeps its last picture.
- `sound`, `late frames`.

`log.txt` in the data folder keeps the messages; a crash writes `crash.txt` there (registers,
the faulting address, the instruction as `exe+OFFSET`) and shows it.

## How it works

- **Memory** (`source/mem_3ds.c`, `include/gba/gba_hw.h`): the ROM at its GBA address
  `0x08000000`; EWRAM, IWRAM, palette, VRAM, OAM and SRAM in a block right after it; the game's
  constant GBA addresses are translated at compile time (`GBA_HW()`), stored pointers and
  register values at run time.
- **I/O registers** (`source/os_3ds.c`, `source/arm_access.c`): the register page is left
  unmapped. Each access faults; the handler decodes the ARM load/store, runs it against the PC
  port's register model (`port/src/gba_io.c`: DMA, interrupts, timers, sound registers) and
  resumes the game after it. An instruction that trapped is then patched into a call that does the
  same without the kernel, and most are patched before the game starts: `tools/io_sites.py`, run
  after linking, finds them in the code (PLAN D23).
- **The frame** (`port/src/frame.c`): the game runs on a coroutine until it waits for VBlank;
  the display moves on line by line, running HBlank DMA and interrupts; `source/ppu_lines_3ds.c`
  records the display registers of every line.
- **Picture** (`source/video_3ds.c`, `source/gpu/`): Minish Cap's PICA200 GBA renderer draws the
  frame on the GPU. No software renderer.
- **Sound** (`source/audio_3ds.c`): the PC port's model of the GBA sound hardware, to NDSP.

## FTP

The game runs an FTP server on port 5000 (Minish Cap's, `source/ftp_server_3ds.c`); the bottom
screen shows its address. Anonymous, one client at a time, passive mode, the SD card as `/`; the
game's files are in `/3ds/Wario Land 4 3DS/` (`log.txt`, `crash.txt`, `wl4.sav`). `FTP=0` in the
Makefile builds without it.

- `SITE INSTALL <path>`: installs that CIA (this game's title only) and restarts the game into it
  after 10 s; the bottom screen shows the progress. From the PC:
  `curl -T wl4-3ds.cia -Q "+ALLO <size>" -Q "-SITE INSTALL /3ds/Wario Land 4 3DS/update.cia" "ftp://IP:5000/3ds/Wario%20Land%204%203DS/update.cia"`
- `SITE KEYS <A+B+LEFT|NONE> [frames]`: holds 3DS buttons for N frames.
- `SITE SHOT`: the screens as shown, to `debug/shot-top.bmp` and `debug/shot-bottom.bmp`; in 3D
  the right eye too, `debug/shot-top-right.bmp`.
- `SITE STATE`: frame, steps, fps (game steps a second), shown (frames drawn a second), Full View,
  the game's mode and sub-mode, `3d=` (0 2D, 1 3D with nothing off the screen plane, 2 3D with
  depth; `f` while `SITE STEREO` forces it).
- `SITE GPU`: frames asked for, drawn, failed (the renderer could not build them: the screen
  keeps the last picture), dropped and skipped, and the build failures by reason (arguments,
  unsupported, capacity, atlas, geometry). A held picture with the game running shows here.
- `SITE POKE` on `gPpuGpu3DSSkipLayers` (address from `arm-none-eabi-nm wl4-3ds.elf`): bit n
  leaves the renderer's layer n out (0-3 BG0-BG3, 4 OBJ, 5 backdrop), to time each layer's share
  of the GPU (`gpu=` in SITE STATE).
- `SITE STEREO <0|1>`: 1 makes the 3D slider read fully up, so a 2DS draws (and times) both eyes;
  0 reads the slider again.
- `SITE PEEK <address> <length>` / `SITE POKE <address> <hex bytes>`: memory; GBA addresses
  (`0x03000C3C`) are translated into the GBA block.
- `SITE PERF <mask>`: skips a part of the frame to measure it by difference (1 the sound
  hardware model, 2 the HBlank handler, 4 timed DMA); breaks sound or picture, 0 to stop.
  SITE STATE also gives the last second's worst frame of CPU work, the frames that came late
  and the GPU's drawing time. A build made with `PROFILE=1` adds `SITE PHASES`: the renderer's
  phases in microseconds over the last second and in its slowest frame.
- `SITE SLOW <us>`: each drawn frame takes that much longer (busy), a slow scene on demand to try
  the frame skip; 0 to stop.
- `SITE DROPS`: writes the frame drop log to `debug/drops.txt` (also written when the game exits):
  the last 256 seconds in which the game ran slow, a frame was not drawn or one came late, each
  with the game's mode and room, Full View, the frame skip mode and the slowest pass by part
  (input, game, video, GPU wait, audio, save), in ms (`source/drops_3ds.c`). Kept in memory, so
  play is not slowed by SD writes.
- `SITE CORE1 <limit %> <work ms> [runs]`: sets the app's time limit on core 1 and times that
  much busy work on a core-1 thread, run by run, in microseconds (the work is sized on core 0
  first). For judging whether work could move to the Old 3DS's second core (PLAN D17). The CIA
  allows at most 30 (`MaxCpu` in `cia/wl43ds.rsf`); the limit stays set until the game exits.
- `SITE BENCH <stage id|ALL> [FV] [3D] [ESCAPE] [SHOTS] [FAST]`: the frame rate bench (`source/bench_3ds.c`, the walk
  itself in `port/src/bench.c`). Goes through every room of the levels (242 with `ALL`, about 25
  minutes) without a player: 1.5 s standing at the door, 3.5 s with Wario and the camera swept
  over the room, every frame drawn whatever the frame skip option says. `FV`: Full View; `3D`: both
  eyes; `ESCAPE`: with the frog switch pressed (no bosses); `SHOTS`: a picture of each room too,
  `debug/bench-<passage>-<level>-<room>.bmp` (writing it makes that room's sweep look late);
  `FAST`: a New 3DS at 804 MHz although `no-speedup.flag` is there (until the restart). In a
  boss's arena the fight goes on instead of the sweep. One line a room and phase in
  `debug/bench.csv`: fps, refreshes missed, frames the renderer could not build, the average ms of
  game, video, GPU wait and sound, the slowest frame and the GPU's time; a `PROFILE=1` build adds the renderer's phases (`SITE PHASES`' order)
  and why each BG is not drawn from its ring (0: it is). `SITE BENCH` alone says
  how far it is, `SITE BENCH STOP` ends it. The save file is written and closed before it starts
  and stays closed: `SITE RESTART` afterwards. A `bench.txt` in the data folder with the same
  arguments starts it ten seconds after the game does, once (the file is removed), for a console
  or an emulator without the network. On the PC, `wl4 --bench FILE [--bench-stage ID]
  [--bench-escape] [--full-view] [--shots FILE]` runs the same walk and lists the rooms.
- `SITE STATESAVE`: takes a save state now and replies its id; `SITE STATELOAD <id>` loads one;
  `SITE STATELIST` lists them as `id=frame/mode/submode`. The files can be copied to the PC and
  loaded there with `wl4 --state-load` (`port/README.md`).

## Stereoscopic 3D

While a level is played and the 3D slider is up, the top screen shows each layer at its own depth
(`source/stereo_3ds.c`; the renderer's eyes come from Minish Cap, `source/gpu/stereo_3ds.h`). The
depth goes by the GBA priority a layer is drawn at, which is what orders WL4's layers on the
screen: the front one (the main layer) on the screen plane, the others 3, 6 and 10 pixels into
the screen at the full slider; a sprite takes the depth of the layers just in front of it, so
Wario and the enemies stand on the main layer's plane; the HUD (sprites at priority 0) 4 pixels
out of the screen. The vortex after a level has its own: the spiral 10 pixels into the screen, the
message window, its text and the sprites on the plane. Everything else (title, menus, the map, the
pause screen) is flat in both eyes.
There is no option to turn it off: the slider down is 2D (owner, 2026-12-08).

## Full View

The levels drawn at 400x240, one game pixel to one screen pixel, showing more of the room around
Wario, like Minish Cap's Full View. Off by default. The game side is shared with the PC build
(`port/include/port/view.h`). On the 3DS, `source/ppu_lines_3ds.c` records the per-line registers
at the view's height (each GBA line covers 1.5 view lines) and `source/video_3ds.c` gives the GPU
renderer the view's size, every layer drawn across it from its own 512x256 map (`bgRepeatMask`),
the sprites' full Y (`objYNegative`) and windows scaled from the GBA's 240x160 to the view
(`windowsToViewEdges`, added to the renderer for this; the game gives Wario's place for a door's
curtain in those coordinates, `PortViewWindowX/Y`, PLAN D21). Affine reference points step by
each view line, as on the PC; a picture the game draws for the GBA's screen (the boss door's zoom)
is placed where that screen is in the view (`PortViewGbaScreenOffset`, PLAN D22); in a Full View the
boss door's zoom scales the room's own layers instead, each ring quad's texture coordinates taken
from the zoom's matrix (`zoomMask`, PLAN D22). The renderer is built for 400x240
(`MODE1_GBA_WIDTH/HEIGHT` in the Makefile); each frame gives its own size.

A room smaller than the view is drawn across all of it (`gPortViewFillEdges`, on; 0 by SITE POKE
centres it in black as before): the game draws the room as usual, the scroll and the world's
sprites are moved by its place in the view, and `port/src/wide_room.c` continues its map past its
edges, walls by the depth layers learnt from the stage's rooms (PLAN D19).

The vortex after a level stays 240x160 for the game (a centred scene, `PortViewMarkCentredScene`):
`ppu_lines_3ds.c` records its lines into a 400x240 view with the GBA's screen in the middle, its
rotated BG2 is drawn across all of it, from a copy of its map whose spiral `video_3ds.c` continues
past where the map's drawing stops (`affinePicture`), and the text layers and the sprites stay in
the centred 240x160 (`bgNativeMask`).

A level's door opening, after the passage screen, is a centred scene too (`PORT_CENTRED_DOOR`):
`video_3ds.c` gives the renderer a copy of VRAM whose maps hold the GBA's picture in the middle of
the view and continue the brick wall, the arch and the floor past it from their own tiles
(`DoorVram`), and scales the game's opening and closing window to the view (`win0Lines`). Wario's
back, which the game's sprite has only down to his shoulders, is continued by generated art
(`source/door_art.c`, made by `tools/door_art.py` from the picture the AI drew, PLAN D20), drawn as
extra sprites with his scale (`DoorWario`), with Full View's **ON + AI** only.

## Building

With devkitPro (devkitARM, libctru, citro3d, citro2d): `make -C platform/3ds`. CI does the same
in `devkitpro/devkitarm` (`.github/workflows/build-3ds.yml`); the CIA is in the run's artifacts.

On Windows, from devkitPro's msys2 bash: put a `python3` on the PATH, give `BUILD` and `TARGET`
as Windows paths (`BUILD=D:/.../platform/3ds/build TARGET=D:/.../platform/3ds/wl4-3ds`), because
the Windows `ld.exe` cannot read msys paths in the object response file, and pass devkitPro's
`BANNERTOOL=/opt/devkitpro/tools/bin/bannertool.exe MAKEROM=/opt/devkitpro/tools/bin/makerom.exe`
(`tools/bin` holds Linux binaries).

Without devkitARM (the cloud workspace), two type-checking passes with clang:

```sh
platform/3ds/tools/check_arm_syntax.sh            # the game, 32-bit ARM, WL4_3DS
platform/3ds/tools/check_3ds_syntax.sh --fetch    # the frontend, with libctru/newlib headers
cc -o /tmp/aat platform/3ds/tests/arm_access_test.c platform/3ds/source/arm_access.c && /tmp/aat
```
