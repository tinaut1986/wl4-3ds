# Project notes for Claude

Native Nintendo 3DS port of **Wario Land 4**, the owner's (`tinaut1986`) third GBA
port of this kind after Metroid: Zero Mission (`tinaut1986/mzm`) and The Minish Cap
(`tinaut1986/zelda-tmc-3ds`). Those two are the reference for workflow, debug tools,
bottom-screen UI, updater, save states and performance work; clone them next to this
repository (`../mzm`, `../zelda-tmc-3ds`) when a task needs them.

**Start every session by reading [`docs/PLAN.md`](docs/PLAN.md).** It holds the phase
roadmap, the task specs with acceptance criteria, the decisions log and the status
(open branches, what waits for the owner's check, the priority order). The next session
starts from that file, not from chat history.

Each fact lives in one place; keep that place current in the same change that alters it:

| What changed | Update |
|---|---|
| A task finished | tick it in PLAN; anything non-obvious goes to the decisions log |
| A task added, changed, split or dropped | its spec in PLAN (IDs are never reused or renumbered) |
| Priorities | the **Priority** line in PLAN's Status, and why in the decisions log |
| A branch opened, handed to the owner for testing, confirmed or merged | the branch table in PLAN's Status |
| A bug found or fixed | its GitHub issue (what, which commit, what to check) |
| A tool, option, file format or workflow added or changed | its doc (`platform/3ds/README.md`, this file) |

## Language

- Chat with the owner in **Spanish (castellano)**.
- All code, comments, identifiers, commit messages and docs: **English**.
- Inherited code keeps its own style; do not churn it.

## Where things come from

| Path | Origin | Notes |
|---|---|---|
| `src/`, `include/`, `asm/`, `tools/` (most) | lilDavid's Wario Land 4 decompilation, continued by TsilaAllaoui | The game. All functions have C equivalents; the GBA build is not byte-identical to retail. |
| `port/`, the `PORTABLE` changes in `src/`/`include/`, `CMakeLists.txt`, `AGENTS.md`, `*HANDOVER*.md`, `docs/PC_PORT_PLAN.md` | BioRhythmicStudios' native PC (Windows/Linux) port, branches `port` and `linux-port` | 64-bit native build of the game with `GBA_PTR`/`GP()` accessors, a C m4a engine, BIOS HLE, DMA/IRQ model, coroutine game thread. **`AGENTS.md` and the handover files are that project's rules, not ours**; they are kept as history and as documentation of the PC port. |
| `platform/3ds/` | ours | The 3DS frontend: memory map, game thread, input, GPU renderer, NDSP audio, saves, bottom screen. |
| `platform/3ds/source/gpu/` | copied from `zelda-tmc-3ds` (`platform/3ds/source/port_ppu_gpu_3ds*.c`, EstebanPdN's renderer, continued there) | Generic GBA PPU on the PICA200: affine, both windows, mosaic, per-scanline state. **GPL-3.0-or-later** (see its README and PLAN D6). |

## The rules that do not bend

- **Everything is drawn by the GPU.** No software renderer on the 3DS, not even as a
  per-frame fallback (owner's rule, as in the other ports). A PPU feature the GPU path
  does not cover yet is a bug to fix in the GPU path.
- **The GBA ROM must still build, unchanged.** Every change to a file the GBA build compiles
  (`src/`, `include/`, `asm/`) goes behind `PORTABLE`, `WL4_3DS` or a macro that expands to the
  original text for agbcc (`GBA_HW()`, `GP()`, ...). `tools/check_agbcc_asm.sh` compiles every
  C file with agbcc before and after a change and compares the assembly.
- **The PC build keeps working.** `cmake -S . -B build_pc` with clang on Linux, headless if SDL3
  is missing. It is the quick check that shared changes compile and behave; `WL4_3DS` code must
  not break it.
- **No ROM and no extracted game data in the repository or the releases.** The player provides
  their own US/EU ROM (AWAE, MD5 `5fe47355a33e3fabec2a1607af88a404`), read at run time.

## Memory model on the 3DS (summary; details in PLAN, decision D2)

The PC port maps the GBA regions at their real addresses. The 3DS cannot map anything below
`0x08000000` for an application, so:

- the **ROM** is mapped at its real address, `0x08000000` (the start of the 3DS heap region),
  so the ~21k ROM pointers in the game data work unchanged;
- **EWRAM, IWRAM, I/O, palette, VRAM, OAM and SRAM** live in one compact block in the heap
  region (`WL4_3DS_GBA_BLOCK`), and every GBA address in that range is translated by
  `GBA_HW()` (constants) and `GbaHostAddress()` (run time). Both are the identity on the GBA
  and the PC.
- Pointers the game stores keep host addresses. The translation is idempotent, so code that
  reads a stored address through `GP()`, DMA or the BIOS HLE accepts either kind.

## Build

There is no devkitARM in the cloud workspace; the 3DS build runs in GitHub Actions
(`.github/workflows/build-3ds.yml`, container `devkitpro/devkitarm`). Locally:

```sh
# PC build (Linux, clang): compile check for shared code
CC=clang cmake -S . -B /tmp/bpc && make -C /tmp/bpc -j2
# 3DS game code compile check without devkitARM (32-bit ARM, WL4_3DS)
platform/3ds/tools/check_arm_syntax.sh
```

On a machine with devkitPro: `make -C platform/3ds` (see `platform/3ds/README.md`).

## Git and GitHub

- **Every push, PR, issue and release goes to `tinaut1986/wl4-3ds`.**
  - `origin` = `tinaut1986/wl4-3ds`, `upstream` = `TsilaAllaoui/warioland4`,
    `pc` = `BioRhythmicStudios/warioland4`. The push URLs of `upstream` and `pc` are
    `DISABLED` (local config; redo in a fresh clone).
  - Run `gh repo set-default tinaut1986/wl4-3ds` in a fresh clone; otherwise `gh` targets the
    fork parent.
- Branches (owner, 2026-12-05: "staging, release and main, as in the others", NSA's model):
  - `staging`: the internal line, kept for good. Topic branches (`feat/`, `fix/`, `perf/`,
    `chore/`, `docs/`) are cut from it and merged back with `--no-ff` when finished. Nothing on
    it is published, not even as a beta. Never delete it.
  - `release/vX.Y.Z`: what may be published (a tag on it is a beta). `staging` goes into it only
    when the owner says so, after their console tests.
  - `main`: stable and the default branch, only `--no-ff` merges of a finished release branch.
    It was the fork's `master`, renamed on 2026-12-06 (owner); the old `main` copied from
    upstream at fork time was identical to `upstream/main` and was deleted.
  - After a stable release, merge `main` back into `staging` (`--no-ff`) so the tag is in its
    history. Never commit directly on `main` or `release/*`.
- Versions: our own `vX.Y.Z` from `v0.1.0`. Minor = milestone, patch = fix round. Ask before a
  minor bump.
- Taking upstream changes: `git fetch upstream` / `git fetch pc`, merge into a topic branch cut
  from the release branch. Never rebase our history onto theirs.
- Inherited workflow `.github/workflows/report.yml` belongs to the decompilation (it needs
  TsilaAllaoui's private ROM secret) and only runs on `master`, a branch that no longer exists, so it stays off; leave it alone.
