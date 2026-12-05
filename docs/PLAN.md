# Wario Land 4 3DS: plan

Read this first in every session. Rules and repository layout: [`CLAUDE.md`](../CLAUDE.md).

## Status

- **Active release branch:** `release/v0.1.0`.
- **Priority:** P0 (foundations, done) → P1 (memory model) → P2 (frontend skeleton boots to
  the title screen on the console) → P3 (GPU renderer) → P4 (audio) → P5 (saves) → P6
  (bottom screen and the ports' common tools).
- **Waiting for the owner:** nothing on the console yet; the first CIA to try is P2's.

| Branch | Content | State |
|---|---|---|
| `release/v0.1.0` | P0, plus everything below as it is merged | working line |

## Decisions log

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

## Phases and tasks

### P0 Foundations

- [x] **P0.1** Fork, remotes (`upstream` = TsilaAllaoui, `pc` = BioRhythmicStudios, both
  push-disabled), merge the PC port, `release/v0.1.0`.
- [x] **P0.2** `CLAUDE.md`, this plan.
- [ ] **P0.3** Enable issues on the GitHub repository (owner, in the settings).

### P1 Memory model (D2)

- [ ] **P1.1** `include/gba/gba_hw.h`: block layout, `GBA_HW()`, `GbaHostAddress()`.
  Identity unless `WL4_3DS`. Accept: PC build unchanged; agbcc assembly unchanged.
- [ ] **P1.2** Codemod: every constant GBA hardware/RAM address in `src/` and `include/` goes
  through `GBA_HW()` (`tools/gba_hw_codemod.py`, re-runnable, idempotent). Accept: same as P1.1;
  the 32-bit ARM syntax pass reports no address constant left outside it.
- [ ] **P1.3** `GP()`/`GP_SET()` and the DMA/BIOS paths translate with `GbaHostAddress()` on the
  3DS; `GbaPtrAddress_` works with 32-bit `uintptr_t`.
- [ ] **P1.4** `gen_symbols.py --target 3ds` emits translated absolute symbols.
- [ ] **P1.5** 3DS data-abort handler: logs PC, LR and the faulting address to
  `sdmc:/3ds/Wario Land 4 3DS/crash.txt` and shows them on the bottom screen.

### P2 Frontend skeleton (goal: title screen on the console)

- [ ] **P2.1** `platform/3ds/Makefile` (devkitARM, libctru, citro3d/citro2d), CIA and 3DSX
  targets, title ID, app name "Wario Land 4 3DS", data folder `sdmc:/3ds/Wario Land 4 3DS/`.
- [ ] **P2.2** `__system_allocateHeaps` override, ROM loading and MD5 check from the data folder.
- [ ] **P2.3** Game thread (minicoro, as on the PC) and the frame loop at 59.73 Hz.
- [ ] **P2.4** Input (`hidScanInput` → `KEYINPUT`), the PC port's IRQ/timer/DMA model.
- [ ] **P2.5** CI: `build-3ds.yml` on pushes and PRs, `build-release.yml` on `vX.Y.Z` tags (as in
  the other ports).

### P3 GPU renderer (D3)

- [ ] **P3.1** Port Minish Cap's `port_ppu_gpu_3ds_model.c`/`port_ppu_gpu_3ds.c` and the presenter;
  feed it the per-scanline I/O the PC port's frame loop records at each HBlank.
- [ ] **P3.2** Blending, brightness, windows, mosaic, affine: checked scene by scene (title,
  passage select, a level with water, a boss with rotation).
- [ ] **P3.3** Display options as in the other ports: Original / Scaled / Pixel Perfect, GBA
  colour, wide view where the game has the map for it.

### P4 Audio

- [ ] **P4.1** The PC port's C m4a mixer to NDSP, on the syscore (Old 3DS) as in Minish Cap.

### P5 Saves and states

- [ ] **P5.1** SRAM to the data folder; the PC port's save format.
- [ ] **P5.2** Save states (as MZM).

### P6 Bottom screen and tools

- [ ] **P6.1** Bottom screen: options, states, achievements; updater; RetroAchievements; debug
  tools (FTP, logs) as in MZM and Minish Cap.
