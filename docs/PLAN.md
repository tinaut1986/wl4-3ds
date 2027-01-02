# Wario Land 4 3DS: plan

Read this first in every session. Rules and repository layout: [`CLAUDE.md`](../CLAUDE.md).

## Status

- **Branches:** work goes to `staging` (internal, never published); `release/v0.1.0` takes it when
  the owner says so; `main` = stable (was `master`, renamed 2026-12-06). See CLAUDE.md, "Git and GitHub".
- **Priority (2026-12-05, owner):** 60 fps on the Old 3DS with 3D on, as MZM, Super Metroid
  and Mania do. Order: the boot crash in `m4aSoundInit` (below) -> measure in a level on the New
  3DS, then on the 2DS -> game logic on its own thread on core 1 (MZM's pattern) -> PSG/PCM on
  DSP voices if still short (Minish Cap's) -> P3.5 -> P3.2 -> P5.2 -> P6.
- **Console work so far (merged into `main` 2026-12-06, tested on the New 3DS XL):** I/O traps patched into user-mode stubs (8192-stub pool, a handler stack per nesting
  level); SITE STATE reports ms/s for game, video, GPU wait, audio and profile slots; sound at
  32768 Hz with no division per sample (title screen at 60 fps with ~450 ms/s free at 268 MHz;
  `no-speedup.flag` in the data folder turns the New 3DS speedup off); crash reports
  (`crash.txt`, `debug/crash-io.txt` with the last 64 I/O accesses and a ROM check), SITE
  RESTART also from the crash screen, SITE TOUCH.
- **Open on the console:**
  - Intermittent boot crash: data abort at `strb r3, [r4, #11]` in `m4aSoundInit` with `r6`
    (the loop end) corrupt. Fixed in .49 (D9): the stubs were written lazily and could run as
    stale instruction-cache lines. Not seen in ~15 starts since; keep watching.
  - BG3 garbage in the demo: fixed in .48 (D10), confirmed on the console (2026-12-06).
  - The crash screen hangs before it writes `crash.txt`/`crash-io.txt` and before its restart
    loop (SITE RESTART does nothing there); needs a look.
  - A stretch of the demo runs at 30 fps with game logic at ~500 ms/s (mode 8), cause unknown.
  - Old 2DS (2026-12-06, `perf/old3ds-60fps`, D13, .18): the level of state 3 at 60 fps with
    ~390 ms/s free, slowest frame 13 ms; the demo at 59-60 fps, no late frames (it was 53-56 with
    6-12 late a second before the map patch). With Full View on (.24), the level is at 59-60 fps
    standing and running, ~180 ms/s free, slowest frame 16-17 ms. GPU drawing 3-6 ms a frame.
  - Old 2DS, 2026-12-06: once, after an install, the game froze at start (frame 164, mode 0/5;
    watchdog: last I/O in `PollInput` from `CheckSoftReset`). The New 3DS, the same evening,
    stopped answering with Luma's exception screen; its dump (`crash_dump_00000008`) is a
    prefetch abort in kernel mode (pc 0x10000, last fault 0x088480D4). Neither reproduced.
    Later that evening the New 3DS twice did not come back after an install's restart. Its
    log-prev shows what that was: not the restart but the start that followed, hung at frame 5
    (mode 0/3) with the last I/O in `PollInput` from `CheckSoftReset`, as the 2DS's in the
    morning. Then the Old 2DS hung at step 0 on every start of a PROFILE build with Full View
    saved on (twice; no watchdog line, no crash.txt, the game's FTP silent); with Full View
    off the same build started. The New 3DS (no speedup) started that build, and the next one,
    with Full View saved on, so the cause is not found. The watchdog only reported after the
    first frame and said nothing of the main thread: it now reports from the start and names
    the main thread's phase (8b6a058), for the next one.
  - The owner hears the low sounds a bit "fried" at 32768 Hz: .45 averages each FIFO byte over
    the output sample (no clipping found on the PC); waiting for their ear.
  - The DEBUG tab: 57 fps with it open on .49 (atlas font), was ~40.
  - The first entry into a level crashed (fixed in `fix/first-level-crash`, BIOS open bus and
    28-bit fault addresses); the vortex scene before it was black at ~2 fps once, not seen since.
- **Waiting for the owner:** listen to the low sounds on .54. Decide D6 (GPL).

| Branch | Content | State |
|---|---|---|
| `main` | everything up to the console fixes of 2026-12-06 (`feat/bottom-screen` -> `staging` -> `release/v0.1.0` -> `main`, owner's request) | pushed; no tag, nothing published |
| `release/v0.1.0` | same as `main` | pushed |
| `staging` | `main` merged back, plus `fix/first-level-crash` and `feat/save-states` (P5.2) | pushed 2026-12-06; save states tested on the New 3DS, for the owner to try |
| `perf/old3ds-60fps` | D13: profiling (SITE PERF/PHASES, worst frame), APU in batches, cheaper save check, map geometry kept across scrolls, animated tiles checked by VRAM block, Full View fixes (camera, backgrounds past 240, parked OAM) | first round merged into `staging` (2026-12-06), the second (D16, D17: escape scene 59-60 fps with the GPU tint) on 2026-12-07; neither pushed. PROFILE build of the GPU tint on the Old 2DS, .18 on the New 3DS |
| `feat/stereo-3d` | P3.5: 3D in the levels, depth by GBA priority (`stereo_3ds.c`), right eye on the top screen, no option (the slider is the switch, owner), SITE STEREO | merged into `staging` 2026-12-09 and pushed (owner); both eyes checked on the New 3DS; 60 with 3D at 268 MHz after D18; Old 2DS escape with 3D at 60 (D18) |
| `feat/edge-fill` | D19: small rooms drawn across a Full View (owner's test, walls by depth layers), the vortex's black screen fixed, the vortex across 400x240 with its spiral continued, 3D in the vortex | merged into `staging` 2026-12-09 and pushed (owner); first version of the edge fill for the first level, a couple of things to correct (owner) |
| `fix/boss-full-view` | D22: the boss's arena centred, the boss door's zoom under Wario, 3DS affine fixes (256 colours, per view line), fine mosaics left out of a Full View, SITE GPU, the zoom on the room's own layers | merged into `staging` 2026-12-29 at the owner's request; still to be checked on the Old 2DS (dev.1.69 was installed) |
| `feat/door-full-view` | D20, D21: the door opening across 400x240 from its own tiles, Full View OFF/ON/ON + AI (Wario's body from the owner's generated picture, ON + AI only), level windows scaled to the view (the door curtain on Wario) | merged into `staging` 2026-12-09; entering and leaving the Item Shop checked on the Old 2DS (owner) |
| `feat/fps-bench` | D23: `SITE BENCH`, `--bench`, the I/O accesses patched at start (`tools/io_sites.py`) | merged into `staging` 2026-12-30 (local, not pushed); run on both consoles |
| `fix/boss-arena-fill` | D22: a boss's arena is left with black around it in Full View (on top of `feat/fps-bench`) | merged into `staging` 2026-12-30 (local, not pushed); the six arenas seen on the New 3DS, both eyes |
| `perf/tall-map-ring` | D24: maps 512 tall in the view ring, window regions from their edges, `SITE BENCH SHOTS`, no register access left to trap (on top of `fix/boss-arena-fill`) | merged into `staging` 2026-12-30 (local, not pushed); run on both consoles |
| `perf/stereo-fill` | D25: 3D cheaper at an Old 3DS's speed (no needless copy, the GPU starts early, only new columns looked at); the GBA's view drawn from the rings too | merged into `staging` 2026-12-30 |
| `feat/intro-full-view` | D26-D30: the intro across 400x240 (crack, both cars, ride, title; beams, station and newspaper with ON + AI), mode 4 drawn right, a DMA fill that GCC broke, registers a frame late | merged into `staging` 2027-01-02 and pushed; the owner has seen it on the New 3DS |
| `feat/dark-car-fill` | D31: the car in the dark goes on past its bars (floor light, both tail lights, rear wheel) | merged into `staging` 2027-01-02 and pushed; seen and accepted by the owner on the New 3DS |
| `feat/author-credit` | The owner's name in the installer's publisher (32 characters at most: `bannertool` cuts the rest) and at the foot of OPTIONS, with the repository | merged into `staging` 2026-12-28 (owner); the touch screen seen in Azahar without the game (it needs the CPU's exceptions), not on a console |
| `feat/animated-battery` | The battery grows to 23x13 with the percentage inside (`mcu::HWC`, `ptm:u`'s steps without it) and, while charging, shines with the passages' stones; only the battery is redrawn for it | merged into `staging` 2026-12-29; seen in Azahar without the game, and at 100 % on the New 3DS; the animation still to be seen on a console |

## Decisions log

- **D23 (2026-12-30) The rate of every room, and fewer traps.** Owner: go on with the port and have
  a set of tests for the fps. `SITE BENCH` (`platform/3ds/README.md`) enters each of the 242 rooms and
  times it. Its first run froze the Old 2DS as it started (nothing answered, not even Luma's
  server; power button). Its dump (`crash_dump_00000025`) is the one known since 2026-12-06: a
  prefetch abort in kernel mode (pc 0x10000), last fault on a register (0x088480D4, DMA3). The kernel
  now and then dies while it delivers a data abort, and a walk through every level raises one
  for each new instruction that touches a register. Now `tools/io_sites.py` finds those instructions
  in the linked program (it follows the constants through each function) and the program patches
  them before the game runs: 3814 of them, `CgbSound`'s pointers from tables included; Azahar's log
  (it names each access not patched) has none left. The bench also no longer calls the
  sound engine from outside the game's coroutine. A gain besides: the game runs in Azahar, which
  delivers no such aborts, so a build can be looked at there before it goes to a console.

- **D24 (2026-12-30) What the bench found.** In Azahar with Full View (its timing, not a console's),
  3 of the rooms were at 46-56 fps and 13 more spent 9-13 ms preparing the picture (normal: 2-4):
  - The water's background is on a 256x512 map, which the view ring did not take; with the water's
    per-line scroll the layer was built again for each of ~80 bands. The ring holds only the rows in
    view, so `ring_update` now reads such a map's lower half where it is.
  - WIN1 is always on in a level, and a band's window regions were worked out column by column (400 of
    them, 78 us each time). They change only at the windows' edges (`build_window_regions`; the same
    result as before in 300,000 random cases).
  All of them are now at 3-5 ms and 59.83 fps, and the pictures of the 18 rooms compared are the same
  pixel by pixel (`SITE BENCH ... SHOTS`).
  On the consoles, all 242 rooms in Full View, no freeze and no access left to trap (`ktraps=0`):
  - Old 2DS, 2D: 60 everywhere, no refresh missed; the heaviest room spends 9 ms on the picture.
  - New 3DS at 268 MHz (`no-speedup.flag`) with 3D: 38 rooms under 60, the worst 49 (4-2 room 3), GPU
    14-15.7 ms a frame there and 10-12 in the others. That is what an Old 3DS (not a 2DS) with the
    slider up has to expect, and what is left of the priority above.
  - New 3DS at 804 MHz (`SITE BENCH ... FAST`) with 3D: 60 in the two heaviest levels (4-2, 2-1).
  Azahar logs three reads at 0x2AC and 0x4C4 in 2-1 (`TransparencyProcessTiles` with no BG0 data);
  the consoles do not trap there (`ktraps` stays 0 after the same level).

- **D30 (2027-01-02) The registers of the frame drawn, not of the one before.** The 3DS records the
  display registers of every line and draws at the start of VBlank, but the recording was closed at line
  160's HBlank, just after the drawing: every frame was drawn with the scroll, windows and mode of the one
  before and with its own VRAM, palette and sprites. On a change of scene that showed a frame of garbage
  (found between the intro's station and newspaper). Closed at line 159 now (`PortPpuHBlank`,
  `ppu_lines_3ds.c`); the PC draws line by line and never had it. In the levels the backgrounds were a
  frame behind the sprites. Seen in Azahar.
- **D31 (2027-01-02) The car in the dark goes on past the bars.** The bars above and below it cut the picture:
  the light on the floor stopped after 8 pixels and the tail light had a flat top. The ROM holds nothing more, so
  both go on in tiles made by rule (`tools/dark_art.py`, no generated art, so they show with plain Full View)
  in the game's own palette entries, and the floor's light follows the four steps in which the game lights
  it. Past the map's
  column 240 the car's back has its other tail light (the game's, turned round) and its other rear wheel (by
  rule, black in the strip of light under the car); the rest of it is black, as the game draws it.
- **D29 (2027-01-02) The intro's newspaper in Full View.** With **ON + AI** only, as its picture is 256x160:
  the page around it was made by the owner with Gemini and corrected by hand (the left columns as wide as
  the right ones and up to the lines, the lines up to the headline's). `NewsScene` (`video_3ds.c`) keeps the
  game's paper live in the middle and puts the 960 tiles around it on BG3, which the scene does not use, each
  tile in one of the game's own five palettes (`source/intro_art.c`, 30 KB, `tools/intro_art.py`). The
  cat's shadow starts below the wider view and goes on down to its edge; the bars above and below the typed
  text are left out. If the game's tiles are not the expected ones it stays 240x160, as with plain **ON**.
  The renderer only watched the first 64 KB of VRAM for changed BG tiles; it watches all of it now. Seen in
  Azahar, with the treasure scene after a boss (Full View on and off); measured on the New 3DS at 268 MHz (`no-speedup.flag`): the
  first version drew 19-34 frames a second, as the shadow had a scroll of its own on every line (240
  bands), and every scene copied 240 KB of line registers a frame. With one scroll and the registers alone
  the whole intro steps at 60 and draws 59-61 (55 in its first second).
- **D28 (2027-01-02) The intro's other sliding scenes in Full View, and a DMA bug.** Owner: every
  scene of the intro that slides should fill the screen. The cat in the crack (`CrackScene`) is a
  256x256 picture with black sides: the view shows 240 of its lines, so it slides the 16 left
  instead of the game's 96, in the same time. The car in the dark (`DarkScene`) has its maps
  512 wide: only black above and below and the last column of the car to the right are added. Both with
  plain **ON**. The newspaper is 256x160 and needs art: a template for Gemini is made, and until it comes
  back the scene stays 240x160. The logo is a still picture with black sides.
  Found on the way: the white light that grows behind that car never showed on the 3DS. The
  game fills VRAM by DMA from a local variable, and GCC dropped the last store to it as unread, so
  the sheet over the light was filled whole. The game's code is now built without dead store
  elimination (`-fno-tree-dse -fno-dse`, 0.1% more instructions; stores came back in 132 functions, most
  of them harmless). The renderer also fades the backdrop's colour as BLDCNT asks (`backdrop_color`).

- **D27 (2027-01-02) Three more scenes of the intro in Full View, and mode 4.** The car with its headlights
  (`PORT_CENTRED_CAR`) needs no art: the car is whole in BG0, and the light behind it is a gradient at
  45 degrees whose map is continued from its own tiles (`CarScene`); its way in is longer, as it
  started in sight of the wider view. The beams of light and the station are continued with pictures
  the owner made with Gemini, so only with **ON + AI** (as D20): `tools/intro_art.py` fits them to the
  scene's colours and keeps only the generated pixels; the middle comes from VRAM, if its digest is
  the expected one (`ArtScene`). The first 4 frames of the beams (one, then two of them) stay 240x160.
  Found on the way: the GPU renderer drew mode 4 as tiles, so the station (and, by the code, the
  treasure scene after a boss, not seen yet) was garbage in every view mode: a bitmap frame is now
  given to it as 8-bit tiles (`BitmapScene`). Still 240x160: the logo, the cat in the crack, the car
  in the dark and the newspaper.

- **D26 (2027-01-02) The intro's ride and the title in Full View.** Owner: can the intro show more of
  the picture, at 1:1? The car through the city and the desert, and the title, are a centred scene
  now (`PORT_CENTRED_RIDE`). No art was made: the mountains and the sky are 512 wide and the ground
  repeats; the sky's first row is plain and goes on up, the ground's rows 18-19 repeat below, both
  written in VRAM map rows the GBA's screen never reaches (`PortIntroRideMaps`); the city's map
  lacks the lines above its first and below the road, which are plain colours found elsewhere in it
  (`RideScroll`, `video_3ds.c`). The rocks ended in a straight line at the GBA's bottom edge
  (owner): each gets a base made at run time from its own last rows, mirrored and rounded
  (`RideRocks`). The car and the rocks come in and go out at the view's edges (`src/cutscenes.c`, only
  while it is drawn wide). With Full View off the game's memory is the same but for those map rows.
  The other scenes, still 240x160: the logo and the cat in the crack have black sides already; the
  car in the dark has more picture on the right; the beams of light, the car with its headlights
  and the station (a 240x160 bitmap) have none, and the newspaper 8 pixels a side: they need art.

- **D25 (2026-12-30) 3D at an Old 3DS's speed, second round.** With both eyes the 38 rooms of D24 lost
  frames because the frame lasted the GPU's time (14-15.7 ms) plus the time the CPU took to write its
  commands: `C3D_FrameEnd` starts the GPU only when all are written.
  - The base picture under the two eyes usually holds the backdrop alone (every layer is off the
    screen plane, or drawn over one that is): the right eye's clear is that picture already, so it is
    not copied, nor the depth cleared again (`NoteBaseContents`): 0.6-0.9 ms of GPU.
  - With 3D the queue starts after each part (`PlatformGpu3DS_StartEarly`: the base, the right eye, the
    left one) and the GPU draws while the CPU writes the next. Then `EndFrame` must write the linear heap
    back *before* `C3D_FrameEnd`, which hands over the last commands first: a running queue would read
    citro2d's vertices from memory not yet written. Azahar does not show that mistake. The picture also
    reaches the screen a frame earlier.
  - A view that moved a tile sideways looked at every visible cell of every row of every layer again;
    now only at the columns that came in, when the rest of the row is what it was (`ring_row_held`).
  Old 2DS with `3D` (both eyes forced), levels 4-2 and 5-0: 16 of 45 phases under 59.5 -> 4, the worst
  51.7 -> 57.2 (4-2 room 3, the camera swept at a fast run's speed). What is left there is the CPU's.
  Pictures: 88 equal pixel by pixel in Azahar; on the New 3DS 28 of 34 equal, the rest differ in
  animated sprites. Every level on the Old 2DS with both eyes forced, 242 rooms: 4 under 59.5 fps (4-2
  rooms 1, 3 and 5, 5-0 room 4), the worst 56.8; on the New 3DS at 268 MHz they had been 38.
  - The GBA's view (240 wide) was kept out of the rings by Minish Cap's renderer and drew its
    backgrounds tile by tile: 4-2 room 12 ran at 58 fps with the camera moving, only there. It takes the
    rings now: GPU -0.3 to -0.8 ms, CPU +0.3 to +1.1 ms where there was time to spare, that room at 60.
    Every level on the Old 2DS, 242 rooms and 230 in the escape: none under 59.7. Same pictures (73).
  - bench.csv, the save states and the menu carried the version of their own last compile; the
    Makefile compiles them again when it changes. The files of the D24 and D25 runs may name an older one.

- **D22 (2026-12-09) A boss's room and its door in Full View.** Owner: entering the boss door
  filled the screen with garbage, the boss's room too. Four causes:
  - A boss's room is an arena of one GBA screen in a larger, empty map, held by its camera
    control area; the wide camera showed the empty part. With `gUnk_300001B` 2 or 3
    (`UpdateBossRoomState`) the control area is the part shown (`ShownRoom` in `port/src/view.c`),
    so the arena is centred, as a small room. It is not filled at the sides (2026-12-30): around
    three of the six arenas the edge fill showed the map's marker grid, and repeating their statues
    and curtains looked worse than the black surround.
  - The door's zoom (`UpdateStageEndSequence`) is an affine picture of the GBA's screen, aligned
    with the GBA's camera; it now goes where that screen is in the view
    (`PortViewGbaScreenOffset`, the camera the GBA's would take around Wario), so the door stays
    under him. Around it the swirl layer shows, as the zoom starts.
  - The 3DS ring decoder took BG2CNT bit 7 for an affine layer's colour depth (always 256 colours
    on the GBA); the zoom leaves it clear and came out as 16-colour garbage.
  - The 3DS moved the affine reference points on once a GBA line, so in a 240-line view the picture
    was stretched 1.5 times; they now move on each view line, as on the PC.
  - Owner, after those: the screen then froze for about two seconds and the boss's room appeared
    all at once. BG1's mosaic during the zoom is a quad a block; a 2x2 or 3x3 mosaic across
    400x240 overflowed the vertex buffer, the frames were dropped and the screen held the last
    one (the zoom, the fade to black and the boss's room fading in were never shown). A layer
    whose mosaic would need more than 10,000 quads is now drawn without it (`bg_mosaic_on`), so
    across a Full View the mosaic shows from 4x4 blocks. `SITE GPU` gives the frames the renderer
    could not build and why.
  - Owner, after that: as the zoom started, the wall shrank to the GBA screen's box with the swirl
    around it. The zoom's picture is a still of the GBA's screen; in a Full View it is no longer
    used: `PortStageEndWideZoom` (src/stage_end.c, from both of the zoom's VBlank handlers) keeps
    the room's own layers (BG1 and BG2, at the scroll they had when the zoom began, since the game
    takes BG1's registers for the swirl; BG3, the room's swirl, as it is; BG0, faded out, off) and
    hands the picture's matrix and place to the renderers (`PortViewSetLayerZoom`, port/view.h).
    The PC draws those layers through the matrix (`DrawZoomedTextBackground`); the 3DS draws their
    rings with each quad corner's texture coordinate taken from the matrix (`emit_ring_quad`,
    `zoomMask` in the frame view). No mosaic on them: the GBA's comes on the picture alone.

- **D21 (2026-12-09) Windows in a level's Full View are scaled.** Owner: the curtain of a door
  (the shop's, any room's) looked wrong in Full View. The game opens WIN1 as a point at Wario's
  screen position and grows it to 240x160 (or shrinks it onto him), in 8-bit registers: his place
  in the 400-wide view did not fit and wrapped, and the renderers only stretched a window that
  reached the GBA's right or bottom edge. Now the game turns his place into the GBA screen's
  coordinates (`PortViewWindowX/Y`, in `color_fading.c` and `game_screen_helpers.c` behind
  `PORTABLE`) and both renderers scale every window of a level's Full View from 240x160 to the
  view (3DS `windowsToViewEdges`, PC `InWindowRange`): the curtain opens and closes on Wario
  across the whole view. A window over the whole GBA screen still covers the view.

- **D20 (2026-12-09) The door opening in Full View.** Owner: the scene after the passage screen
  (Wario walking into a level's door) was 240x160 in a Full View. It is a centred scene
  (`PORT_CENTRED_DOOR`, marked by `UpdateBossDoorOpeningDisplay`): its three text layers are drawn
  across 400x240 from a copy of VRAM whose maps continue the picture from its own tiles, by the
  period the tiles at each edge repeat with (bricks every 4 columns and 2 rows); the bands above
  and below take the left side's columns, and an edge that is partly empty and does not repeat
  (the arch's top) is not continued (owner: the top was wrong when the arch was repeated). The
  window that opens and closes the scene is scaled to the view. Wario's one sprite (64x64, affine,
  scaled as he walks in) has art only down to his shoulders, the GBA's bottom edge hid the rest:
  the owner generated his back and arms with Gemini from a package (`Pictures/WL4/door-wario/`,
  outside the repository: template, context, palette, prompt). `platform/3ds/tools/door_art.py`
  keeps only the generated pixels, in his palette's indices (`source/door_art.c`), and the frontend
  draws them as more sprites with his matrix, in free OBJ tiles of the VRAM copy, only over the
  sprite the art was made for (a digest of its tiles). In use: the owner's second picture, the
  black lines inside the arms turned dark red as the shoulders' (owner). Generated parts show
  only with Full View **ON + AI** (`ai_art`, off by default; owner: WIDE and WIDE + AI as in MZM);
  plain ON widens with the game's data only and leaves Wario cut at his shoulders.

- **D19 (2026-12-09) Small rooms across the view; the vortex in Full View and 3D.** Owner's test:
  a room smaller than a Full View drawn across all of it instead of centred in black
  (`gPortViewFillEdges`, on). The game still draws the room as before; the scroll registers and the
  world's sprites are moved by the room's place in the view (`PortViewShiftScroll`,
  `PortViewShiftWorldOam`) and the map past the room is continued from its own tiles
  (`port/src/wide_room.c`). Plain repetition missed the walls' gradient (owner: light stone, broken
  stone, small stones, plain dark wall, from the edge in), so each tile is given the distance from
  the open space it is mostly found at, over all the stage's rooms with the room's graphics (EWRAM
  holds every room's main map), and a wall's inside takes a tile of its distance. Owner: fine as a
  first version for the first level, a couple of things to correct; per-room exceptions possible.
  Leaving by the portal then gave a black top screen: the vortex rotates its 256x256 BG2 and the
  general affine path needed ~66000 vertices, past 16-bit indices, so no frame was drawn (CAPACITY).
  A rotated BG2 of a map up to 256x256 without wrap is now a quad a line from the ring
  (`affine_rotated_from_ring`), its bands with one matrix merged, 256-colour cells through a LUT
  (the palette cycles every 5 frames). With Full View on, the vortex is a centred scene
  (`PortViewMarkCentredScene`): 240x160 for the game, BG2 across 400x240 with reference points
  for the bigger view, text and sprites in the centred 240x160 (`bgNativeMask`, a moved OAM). The
  map's drawing stops at the radius the GBA's corners reach, the last arm cut and a stray tile
  under it; the frontend fits the outer arm (r = a + b*phi, ~25 px a turn) and continues it to the
  edges (`affinePicture`). 3D: the spiral 10 px into the screen, the window on the plane; a
  scissor at the frame's edge stays there when its layer moves for an eye. 60 fps on the Old 2DS
  and the New 3DS at 268 MHz, no late frames.

- **D1 (2026-12-05) Base.** The game code is TsilaAllaoui's decompilation plus
  BioRhythmicStudios' native PC port (`pc/port` and `pc/linux-port` merged). The PC port has
  already done the 64-bit work (`GBA_PTR`/`GP()` on every pointer held in game memory, function
  pointer tables, `PIN()`/barrier cleanup), the C translation of the m4a engine, the BIOS HLE,
  DMA/IRQ/timer model and a coroutine game thread. Starting from MZM's port layer instead would
  redo all of that by hand. MZM and Minish Cap are the references for the 3DS side.
- **D2 (2026-12-05) Memory model.** The PC port maps GBA memory at the real GBA addresses and
  relies on it (~1.6k constant hardware addresses in `src/`, absolute data symbols at GBA
  addresses, pointer/integer casts). A 3DS application cannot map below `0x08000000`, but the
  heap area starts exactly there (`OS_HEAP_AREA_BEGIN`, libctru). So:
  - `__system_allocateHeaps` is replaced: one `MEMOP_ALLOC` at `0x08000000`; its first 8 MiB
    hold the ROM at its real address (ROM pointers in game data need no translation), the next
    512 KiB the **GBA block** (EWRAM, IWRAM, I/O, palette, VRAM, OAM, SRAM) at fixed offsets, and
    the rest is the newlib heap.
  - GBA addresses in `0x02000000-0x07FFFFFF` and `0x0E000000-0x0E00FFFF` are translated into the
    block: at compile time by `GBA_HW(addr)` (constant expression; identity on the GBA and PC),
    at run time by `GbaHostAddress(addr)`. Translation is idempotent: host addresses (code and
    static data below `0x02000000`, the heap and block above `0x08000000`, stacks) pass through.
    That makes DMA, the BIOS HLE and `GP()` accept a GBA address or a host one alike.
  - The absolute data symbols (`port/generated/gba_symbols.s`) are emitted translated for the 3DS.
  - Pointers the game stores hold host addresses (`GP_SET` stores the native pointer). RAM is
    then not byte-identical to the GBA's, which only matters for mGBA diffing; the PC build keeps
    the byte-identical model.
  - A u32 read from ROM data and used as a RAM address without `GP()` would still hold a GBA
    address: those are bugs, caught by the data-abort handler (P1.5) and fixed at the use site.
- **D3 (2026-12-05) Renderer.** Minish Cap's GPU PPU model (generic GBA PPU on the PICA200,
  per-scanline I/O, affine BG/OBJ, both windows, mosaic) instead of MZM's (MZM-specific, and it
  still hands mode 1/2, WIN0+WIN1 and mosaic to the CPU). Wario Land 4 leans on HBlank effects
  (about 25), windows and blending, so per-scanline state is required from day one. No software
  fallback (owner's rule).
- **D4 (2026-12-05) Toolchain.** No devkitARM in the cloud workspace: the 3DS build runs in
  GitHub Actions in `devkitpro/devkitarm`. Locally, shared code is checked with the PC build
  (clang, Linux) and with a clang `--target=armv6k-none-eabihf` syntax pass over the game with
  `WL4_3DS` defined (32-bit pointers).

- **D5 (2026-12-05) I/O registers by exception.** The PC port traps register accesses with page
  protection and runs the hardware's side effects around them (DMA starts, IF acknowledgement,
  scanline polling); game code reaches the registers through every kind of pointer, so that is
  the only complete hook. The 3DS does the same with a user exception handler
  (`threadOnException`): the register page is unmapped, the faulting ARM load/store is decoded
  and emulated, and the game resumes. Game code is built as ARM so only ARM encodings need
  decoding. Cost: one kernel round trip per register access; the bottom screen shows traps per
  frame. If it is too slow, the hot sites (the per-frame register copies, the HBlank handlers)
  become direct calls under `WL4_3DS`. The same handler redirects untranslated GBA addresses into
  the block and logs them. **Not yet checked on hardware** that the kernel/Luma deliver data
  aborts to the handler as expected; if not, the fallback is to make every `REG_`/DMA site a call.
- **D6 (2026-12-05) License of the renderer (owner to confirm).** Minish Cap's renderer is
  GPL-3.0-or-later (Project Picori). Using it makes the 3DS binary GPL-3.0-or-later; the
  decompilation (MIT, lilDavid) allows that, and MZM and Minish Cap are GPL already. TsilaAllaoui's
  additions to the decompilation carry no license at all, which is worth asking him about before
  the first public release, whatever the renderer's license.
- **D7 (2026-12-05) No 3DSX.** The game's data symbols are absolute (ROM at `0x08000000`, RAM in
  the block), which the 3DSX's relocations cannot express. CIA only, as Minish Cap.
- **D8 (2026-12-05) Full View.** The canvas is 400x240 for the whole run when the option is on;
  only `GM_GAME_SCREEN` uses it (`SceneIsWide`), other screens are drawn 240x160 in its centre.
  - Level maps are 512x256, enough for 400x240; `port/src/wide_room.c` streams the extra columns
    and rows of the three map layers. BG3 already wraps at 512x256.
  - The camera is clamped after the game's own update to the room's `gRoomCameraBounds` (the
    border tiles hold markers). Rooms smaller than the view are drawn whole, centred.
  - The paging camera (room header byte 24 == 1, sub-mode 5 moving 32 q a frame to a target)
    needs its target computed for the taller view (`PortWideSpecialCameraY`); clamping after
    the game made it never reach the target and froze the game in sub-mode 5.
  - Sprite spawn and visibility ranges follow the view (`VIEW_*` macros, GBA literals on agbcc).
  - OAM Y has 8 bits, so the game notes each entry's full Y (`VIEW_NOTE_OAM_Y`); the renderer
    uses it to tell a sprite below the GBA screen from one above it.
  - The HUD entries in the right/bottom half move with the view's right/bottom edge.
  - Windows that end at the GBA screen's edge end at the view's edge (PC PPU and the GPU model's
    `windowsToViewEdges`): the game's WIN1 covers 240x160 and outside it shows only blending.
  - HBlank effects are stretched per line (each GBA line covers 1.5 view lines): approximate,
    accepted.
  - Checked: narrow runs byte-identical on PC, agbcc asm of all 186 files identical.
- **Note on "no software fallback".** Minish Cap itself still draws a frame in software when its
  GPU path cannot build it (atlas full, an unsupported case). Here such a frame keeps the last
  picture and is counted (`failed` on the bottom screen); each one is a renderer bug to fix.

- **D9 (2026-12-06) Patch stubs written at start.** All 8192 stubs of `Os3dsPatchPool` are
  written once in `PatchInit`, before any runs; only the branch at a site is written later. A stub
  written after its 32-byte line had been fetched ran as the zeros the line held (the
  instruction cache is not invalidated from user mode), sliding into the next stub.
- **D10 (2026-12-06) DMA addresses volatile.** `DmaRegisters.source`/`destination` are volatile
  under `PORTABLE`: GCC stored them after the control word that starts the transfer
  (`LoadRoomBackgrounds`), so BG3 was copied from the previous DMA's addresses.
- **D18 (2026-12-08) 3D at 60: the frame no longer waits for the refresh.** First 3D build
  (`feat/stereo-3d`, P3.5): on the New 3DS at 268 MHz (`no-speedup.flag`, an Old 3DS's speed)
  with the slider at full, a level held 30. GPU time 12 ms a frame for both eyes (5.7 in 2D);
  measured by leaving layers out (`gPpuGpu3DSSkipLayers`): each layer 1-1.8 ms, presenting an
  eye ~1.2 ms, 2.2 ms with nothing drawn. 30 even at 9-10 ms of GPU: `C3D_FRAME_SYNCDRAW` made
  `C3D_FrameBegin` wait for the next refresh, so the frame's commands (~3 ms for two eyes) and
  then the GPU's drawing started on a refresh and had to end before the next one. Now
  `C3D_FrameBegin(0)` (as MZM) waits only for the previous GPU frame and the loop waits for the
  refresh before each game step unless one already came (`Video3dsPaceToScreen`, the VBlank
  event without clearing it first): the GPU draws while the next step runs. Same level: 60, no
  late frames, GPU 11.6 ms. Owner: no 3D option (the slider is the switch) and no depth
  "tricks" for speed; MZM and sm-3ds keep 60 with 3D.
  Old 2DS, escape with 3D forced: 56, CPU-bound (~30 ms/s spare). Timed on the console:
  each `C3D_DrawElements` cost ~22 us of CPU (~9.5 flushing changed state, ~12 writing its
  fixed ~15 registers one `GPUCMD_Add` at a time); ~90 draws a frame in 2D, ~180 with 3D (a
  base and one pass in front per eye). (1) The alpha, depth and stencil tests are cached like
  the TEV and blend (each call dirtied citro3d's whole effect state): 58. (2) `DrawIndexed`
  writes citro3d's own register sequence for indexed triangles straight into the command
  buffer after `C3Di_UpdateContext` (the first draw on a target still goes through citro3d,
  which marks it drawn on): 60, no late frames, draw 210 -> 177 ms/s (2D: level 68 -> 54,
  escape 97 -> 78). Picture of both eyes unchanged.
- **D17 (2026-12-06) The escape scene: 26 -> 59-60 fps on the Old 2DS.** After
  D16 (30 fps), on `perf/old3ds-60fps`, Full View on, frame skip off (owner: "quiero FPS
  reales", and 3D later): (1) a layer whose consecutive bands differ only in horizontal scroll
  (the ripple) is drawn from its ring as one group, a quad per band at its own scroll, instead of
  one pass per band (`bands_differ_in_hofs_only`, `build_text_bg_ring_group`; SITE POKE
  `gPpuGpu3DSWaveGroupDisable` 1 for an A/B): 30 -> 40. (2) An HBlank alone while the game waits
  in its main-loop halt runs its handler in `PortFrameRun` instead of resuming the coroutine
  (two context switches a line), and `PortLookupGbaFunction` remembers its last answers: 40 ->
  42-44. (3) 4bpp ring cells decode two rows at a time (a 32-bit store per 2x2 block column,
  texels identical) and the character digest runs four FNV lanes with prefetch: ringdigest 56 ->
  32 ms/s, 44-46 fps. Left: the game rewrites every BG bank every frame (the tint pulse,
  `UpdatePaletteInterpolation`), so ~3.8k ring cells are recoloured a frame (~2 ms); with the
  palette frozen the scene is at 60. The loop is serial (game ~5.7 + build ~8 + draw ~1.8 ms):
  at ~16 ms a frame a third of the frames miss the VBlank, hence ~44 with ~280 ms/s idle. 60
  needs the frame under ~14 ms. Options for the owner: the tint as a GPU colour offset (not
  bit-identical where a channel clamps), recolouring over two frames (a frame of mixed tint), or
  the game step on the other core while the previous frame is built (a VRAM/palette/OAM snapshot
  per frame; also what 3D will need). Owner chose the other core. Measured first with `SITE
  CORE1` in the escape scene on the Old 2DS: at the 30% the CIA allows, 1 ms of work on core 1
  took 3-17 ms of wall time, 3 ms took 10-31 and 5 ms took 15-28; at 80% (`MaxCpu` raised for
  the test only; it starved audio and FTP in October) 5 ms took 6.6-7 ms with runs of 14, and
  3 ms runs of 11. Work with a 16.7 ms deadline cannot rely on core 1 of an Old 3DS, so the game
  step stays on core 0 there (a New 3DS's core 2 would do, but it already keeps 60).
  Then general cuts (owner: "Adelante"). Timed per ring on the console: the escape's palette
  does not change every frame but about one in four, and that frame recolours every visible
  cell of the four layers (~4500 cells: decode or memo copy into the shadow, then the commit's
  copy into the texture, over 1 MB of memory traffic); its `ringcells` is ~11 ms of a 24 ms
  frame, the other three frames take ~11 ms in all. The drops are those frames. A cache miss
  costs ~60 cycles on the Old 2DS while the game runs (`MEMLAT`, a temporary probe), and a
  recoloured cell ~2 us, so no rework of the CPU path brings that frame under ~4-5 ms. Kept:
  ring rows compared with the map in place, word by word (0.75 -> 0.43 ms a frame); going
  through the cells a column at a time (the ring's memory order) changed nothing and was
  dropped. Portal 45-48 fps, level 60. Owner chose spreading the recolouring: a per-frame budget,
  cells only one palette step behind and only for banks whose steps come two frames apart or
  more. It made the portal slower (36-44): every bank steps ~every 4 drawn frames but not
  together, the average recolour load alone is ~2.5 ms a frame, and the waiting rows are gone
  through again each frame. Dropped. Kept instead: the rings' shadows in linear memory and the
  commit by `GX_TextureCopy` (0.93 -> 0.28 ms a frame), portal 47-48. Found on the way: the
  ring key's generation overlapped its palette-free bit (after 8192 steps of a bank its cells
  kept their colours); fixed. The escape's tint stays the one load that keeps that scene under
  60 on an Old 3DS; what is left is drawing it on the GPU (not exact where a channel clamps).
  Owner: "Adelante" to the GPU tint. `video_3ds.c` (`FindBgTint`) compares PLTT's BG half with
  the base palette the game keeps at 0x02020400: per channel the most common offset; accepted
  when colour 0 is equal and every channel of every colour is base + offset, or (a colour the
  room offset clamps, which ramps by less) between base and base + offset. The renderer then
  decodes the BG tiles from the base (`PpuGpu3DSFrameView::bgTilePalette`; it does not change,
  so nothing is recoloured) and `ResetTev` adds the offset to the BG layers in one or two TEV
  stages (GPU_ADD of d << 3, GPU_SUBTRACT of -d << 3, before brighten/darken): the texture's
  channel comes in as (c << 3) | (c >> 2), so with the combiners' saturation and the 5-bit
  target that is exactly clamp(c + d). Only a clamped colour in the middle of a ramp is ahead of
  the game's by a few steps. OBJ, the backdrop and the iris keep the real palette. The escape's
  grayscale (states 15-17) and any other palette fail the test and are drawn as before. SITE
  POKE `gVideo3dsBgTintOff` 1 turns it off for an A/B. Portal 59-60 fps (slowest frame 16-17 ms,
  0-1 late a second; it was 47-48), level 60, the grayscale phase 56.
- **D16 (2026-12-06) Raster effects without the register emulation.** Owner: the escape (portal
  open, timer running) "va muy mal" on the Old 2DS: 26-28 steps a second. Timed on the console:
  the HBlank interrupt took ~300 ms a second, 228 lines a frame of the escape ripple
  (`HBlankCopyBg3HOffsetFromLineOffsets`), each line 3-4 register accesses at ~12 us of patched
  emulation (`gba_io.c` copied the whole 1 KiB register block per access). On the 3DS the
  per-line callbacks in `hblank.c` now reach VCOUNT and the scroll registers through
  `PortIoHost()` (`HBLANK_IO`; neither has an effect in the emulation) and the HBlank
  acknowledgement writes IF the same way, with the store's semantics; the emulation copies only
  the registers it compares (~30% of an access). HBlank 300 -> 44 ms/s, game 16 -> 6.4 ms a
  step. The scene is then held at 30 by the renderer: BG3 in 41 bands, ~455 batches a frame,
  ~11.5 ms of build (next). The PC keeps its path (it is 64-bit; some callbacks keep the
  address in a u32).
- **D15 (2026-12-06) The frame drop log.** Owner: "si hay bajadas de FPS, ¿las estás logrando?".
  Only the last second was visible (SITE STATE). `drops_3ds.c` keeps, in memory (an SD write in
  play would make its own drop), the last 256 seconds in which the game ran under 59 steps, a frame
  was not drawn (in 30 FPS mode, beyond every other) or a pass started more than 25 ms after the one
  before: where the game was (mode, passage/stage/room, Full View, frame skip) and the slowest
  pass by part (input, game, video, GPU wait, audio, save), plus the second's totals. `SITE
  DROPS` and the game's exit write it to `debug/drops.txt`. First reading, Old 2DS: single 33 ms
  passes in menu transitions, 15 ms of them waiting for the GPU.
  The owner's first play (Old 2DS, Full View): a late frame nearly every second in a level, with
  11-17 ms before the game step: LogPath writes a log.txt line at each key change and fflush
  waited for the SD card on the main thread. Log lines now go to a buffer that a thread above the
  main one writes (main_3ds.c); 90 key changes in a row then cost 0.0-0.1 ms. Also seen: a room
  change is one ~38 ms game step (the room load, behind the fade), a save write ~95 ms (the
  SRAM file, in menus), and seconds in a level with ~16 ms of video building plus ~13 ms of
  GPU wait (to profile).
- **D14 (2026-12-06) Frame skip, as MZM's.** Owner, seeing frame drops on the Old 2DS: "un frame
  skip similar al de mzm". OPTIONS -> FRAME SKIP (`frame_skip` in settings.cfg): AUTO (default)
  skips the drawing of a step that is more than half a refresh behind a clock of game time, so
  the game keeps 60 steps a second and the picture judders; 30 FPS draws every other step and
  sleeps the other to the clock; OFF draws every step. The clock counts a step as 4482000 ticks, a
  little over the 3DS refresh, so a scene that keeps 60 never skips by rounding. While frames are
  skipped the drawn one uses an OAM where each slot hidden now keeps what it showed in a skipped
  step (MZM's merge; attribute 3, the affine parameters, stays current). Old 2DS, Full View level
  with `SITE SLOW 6000`: OFF 35 fps and a slower game, AUTO 60 steps and 30 shown.
- **D13 (2026-12-06) Old 3DS performance, first round.** Measured on the New 3DS with
  `no-speedup.flag` and on the owner's Old 2DS (same figures within a few %), level of state 3, ms
  per second: renderer build ~240, game logic ~130-150 (m4a mixer ~20 of it), APU ~122, the
  "audio" slot 77, HBlank handler 30, timed DMA 15. Done: the APU makes its samples in one go
  (`PortAudioFlush`: before any sound/timer/FIFO register access, `PortAudioTake` and at VBlank)
  instead of 912 runs a frame, mixing set up once per flush, DC filter in 32 bits; the PC's WAV is
  identical, sample for sample (APU 122 -> ~68). The save check compared the 32 KiB of SRAM every
  frame, ~0.5 ms memory bound: now an eighth a frame on the 3DS (`PORT_SAVE_SLICES`), the full
  check elsewhere, whose timing the save tests check ("audio" 77 -> ~26). Tools: `SITE PERF
  <mask>` skips a part to measure it by difference; SITE STATE has the worst frame, late frames
  and GPU time; a `PROFILE=1` build has the renderer's phases in `SITE PHASES`. Renderer findings:
  at 240 px the BG rings are off by design (`width <= 240`), so backgrounds are quads per tile,
  kept while the tilemap window is unchanged and rebuilt (~7 ms for the layers together on the
  Old 2DS) when a scroll crosses a tile edge; OBJ ~100 ms/s in the level. Full View: 30 fps,
  "draw" (the CPU issuing GPU commands) ~7 ms a frame. Second step, the map geometry: a 2-tile
  margin around the window, slots[] without repeats (MAPS in the level 71 -> ~49 ms/s), and a
  tilemap or window change patches the layer, reusing the slot of every quad whose map position
  holds the same entry (tilemap rebuilds in the demo ~10/s -> under 1/s; late frames 4-6 a second
  -> 0-1). Turning the rings on at 240 px was tried: MAPS 225-264 ms/s, far worse. What MAPS
  still costs is mostly the per-frame check of animated tiles (`retain_tiles_current` plus
  `retain_refresh`, ~40-110 ms/s in the demo); a per-frame changed-block map of VRAM shared by
  the layers is the next idea. Third step: that map (1 KiB blocks of VRAM, digested once a
  frame; each layer and slot knows its blocks), MAPS in the demo ~76 -> ~64 ms/s. Full View was
  broken in levels and slow: the paging camera never ended when the wide clamp already put it on
  target (camera.c, PORTABLE), the 3DS frontend left the wide shadow base tiles at 0 so the rings
  drew nothing past x=240, and ~110 OAM entries the game parks at Y 255/X 255 (ResetFreeOam) fell
  inside the 400-pixel view, one batch each (134 batches a frame instead of ~24, draw ~6.8 ms):
  the frontend marks them hidden (`objHidden`). Old 2DS, Full View level 30 -> 59-60 fps; what is
  left of video there is the ring build (~3 ms a frame for the cells, ~1.3 the digest).
  Fourth step: the rings looked at ~6000 cells a frame to decode ~6; each ring row now
  remembers what it was built from and an unchanged row is skipped (ringcells 162 -> 39 ms/s,
  video 574 -> 437 ms/s, New 3DS without speedup, Full View level). The chunk digest
  (~78 ms/s) is what is left there.
- **D12 (2026-12-06) Save states independent of the build.** Owner: "que no dependan de la
  versión que hay instalada". Everything the game keeps is in GBA memory at fixed addresses (the
  3DS block is at constant addresses too), ROM data is read at its ROM address and function
  pointers in GBA memory are GBA addresses, so GBA memory is the same in every build. Pointers to
  data in the executable cannot be in it: the Windows build's image is above 4 GiB and would stop
  on storing one (`GbaPtrAddress_`). What is left is the game's stack: a state is taken only
  while `AgbMain` halts between steps (nothing else is on the stack), and loading one starts a new
  coroutine whose `AgbMain` jumps back into that halt (`PortFrameResumingState`, a `goto` under
  `PORTABLE`). The port's device state (frame loop, I/O with the display line and DMA, the sound
  chip, functions copied to RAM by GBA address, Full View's OAM notes) is written field by field
  in tagged chunks that are only ever extended. SRAM is in the state, as in MZM and emulators:
  the game keeps a working copy of the save in EWRAM, and without SRAM a state loaded in a fresh
  run differed from the uninterrupted one. The renderer's caches compare VRAM contents, so they
  need no reset; Full View's streamed layers are redrawn.
- **D11 (2026-12-06) No exit with an FTP client connected.** Ending the process with a client's
  control connection open hung the system's start of the next one every time (both screens
  black, `main` never reached; the exit itself completed, as the log's `exit:` lines show). A
  restart (SITE RESTART, the relaunch after SITE INSTALL) now waits until the client
  disconnects, and one still connected 10 s later cancels it. Resetting the connection
  (`SO_LINGER` 0) did not help. MZM and Minish Cap never hit it: they only relaunch after an
  install by curl, which has already left. Also from this: the GPU queue is drained and the
  teardown runs on a thread with a timeout (Minish Cap issue #2), and start and exit log each step.

## Phases and tasks

### P0 Foundations

- [x] **P0.1** Fork, remotes (`upstream` = TsilaAllaoui, `pc` = BioRhythmicStudios, both
  push-disabled), merge the PC port, `release/v0.1.0`.
- [x] **P0.2** `CLAUDE.md`, this plan.
- [ ] **P0.3** Enable issues on the GitHub repository (owner, in the settings).

### P1 Memory model (D2)

- [x] **P1.1** `include/gba/gba_hw.h`: block layout, `GBA_HW()`, `GbaHostAddress()`.
  Identity unless `WL4_3DS`. Accept: PC build unchanged; agbcc assembly unchanged.
- [x] **P1.2** Codemod: every constant GBA hardware/RAM address in `src/` and `include/` goes
  through `GBA_HW()` (`tools/gba_hw_codemod.py`, re-runnable, idempotent). Accept: same as P1.1;
  the 32-bit ARM syntax pass reports no address constant left outside it.
- [x] **P1.3** `GP()`/`GP_SET()` and the DMA/BIOS paths translate with `GbaHostAddress()` on the
  3DS; `GbaPtrAddress_` works with 32-bit `uintptr_t`.
- [x] **P1.4** Translated absolute symbols for the 3DS (`platform/3ds/tools/translate_symbols.py`
  from `port/generated/gba_symbols.s` at build time, since regenerating needs the GBA ELF).
- [x] **P1.5** 3DS data-abort handler (`os_3ds.c`): crash report to `crash.txt` and the bottom
  screen; untranslated GBA accesses redirected and logged (D5).

### P2 Frontend skeleton (goal: title screen on the console)

- [x] **P2.1** `platform/3ds/Makefile` (devkitARM, libctru, citro3d/citro2d), CIA (no 3DSX: D7)
  targets, title ID, app name "Wario Land 4 3DS", data folder `sdmc:/3ds/Wario Land 4 3DS/`.
- [x] **P2.2** `__system_allocateHeaps` override, ROM loading and MD5 check from the data folder.
- [x] **P2.3** Game thread (minicoro, as on the PC) and the frame loop (paced by citro3d at 60 Hz; the GBA's 59.73 later).
- [x] **P2.4** Input (`hidScanInput` → `KEYINPUT`), the PC port's IRQ/timer/DMA model.
- [~] **P2.5** CI: `build-3ds.yml` on pushes and PRs (done). `build-release.yml` on `vX.Y.Z` tags,
  as in the other ports: to do before the first release.

### P3 GPU renderer (D3)

- [x] **P3.1** Port Minish Cap's `port_ppu_gpu_3ds_model.c`/`port_ppu_gpu_3ds.c` and the presenter;
  feed it the per-scanline I/O the PC port's frame loop records at each HBlank.
- [ ] **P3.2** Blending, brightness, windows, mosaic, affine: checked scene by scene (title,
  passage select, a level with water, a boss with rotation).
- [ ] **P3.3** Display options as in the other ports: Original / Scaled / Pixel Perfect, GBA
  colour. (The wide view is P3.4.)
- [ ] **P3.4** Full View (owner, 2026-12-05): the levels at 400x240, 1:1, as Minish Cap's; an
  option, off by default (PC: `--full-view` and Settings; 3DS: SELECT+R). PC done (D8). Accept:
  on the console, big rooms fill the top screen with the HUD at its edges, small rooms centred,
  the paging camera and the vortex work, no marker tiles at room edges; off = as before.
  The vortex fills the 400x240 screen with its spiral continued (D19); small rooms are drawn
  across the view (D19, owner's test).
  The setting is kept in `settings.cfg` (P6.1).
- [ ] **P3.5** Stereoscopic 3D by layers (owner, 2026-12-05), as MZM and Mania: each BG layer and
  the sprites at their own depth with the 3D slider. The renderer already has the pieces from
  Minish Cap (`objDepth`, `bgDepthQ`, the right-eye texture, `stereo_3ds.h`); works with or
  without Full View. First step (2026-12-08, `feat/stereo-3d`): the levels only, depth by
  the GBA priority a layer is drawn at (front 0, then -3, -6, -10 px; sprites at the depth of the
  layers just in front of them, the HUD +4), `platform/3ds/README.md`. Other scenes flat, but
  the vortex: its spiral 10 px deep, the window on the screen (D19).

### P4 Audio

- [x] **P4.1** The PC port's sound hardware model to NDSP, 65536 Hz, one channel
  (`audio_3ds.c`). Later, if the Old 3DS needs it: the mixing on the syscore, as Minish Cap.

### P5 Saves and states

- [x] **P5.1** SRAM to the data folder; the PC port's save format.
- [x] **P5.2** Save states (as MZM), D12. Core in `port/src/save_state.c` with the PC's
  `--state-save`/`--state-load`; the 3DS list, files and STATES tab in `states_3ds.c` and
  `bottom_3ds.c`; SITE STATESAVE/STATELOAD/STATELIST. Checked: PC runs loaded from states at a dozen
  points (intro, menus, a level; with and without Full View) dump the same memory as the
  uninterrupted run for 300+ frames after; on the New 3DS, saved and loaded from the intro and a
  level, through SITE and the tab, across a restart into a newer build.

### P6 Bottom screen and tools

- [ ] **P6.1** Bottom screen: options, states, achievements; updater; RetroAchievements; debug
  tools (logs) as in MZM and Minish Cap. First part (2026-12-05, `feat/bottom-screen`): GPU-drawn
  tabs LEVEL (treasures, hearts, coins, the passage's collection), OPTIONS (Full View, picture
  size, saved to `settings.cfg`), DEBUG (the old console's counters and the log). Second part
  (same day, owner: "a graphical, interactive screen like the other ports"): Metroid's UI kit
  moved to citro2d (`ui_kit_3ds.c`); tabs STATUS (pixel hearts, heart gauge, coins, escape
  timer, the jewel's quarters, CD, Keyzer, PAUSE button), MAP (passage buttons, each level's
  collection), OPTIONS (toggle buttons), DEBUG (SCREENSHOT button). Waits for the owner's look
  on the console. Next: save states, more options (colours, 3D), the updater.
- [ ] **P6.2** In-game FTP server (owner, 2026-12-05), Minish Cap's: port 5000, the SD card,
  `SITE INSTALL` of a new build with a 10 s restart, `SITE KEYS/SHOT/STATE/PEEK/POKE`
  (`platform/3ds/README.md`, "FTP"). Built in (`FTP=1`) while in development; before the first
  release decide how a release build offers it (Minish Cap: DEBUG builds, plus an install-only
  mode started by a file). Accept: on the console, the address on the bottom screen, a file
  fetched and sent, a screenshot, a build installed and restarted into.
