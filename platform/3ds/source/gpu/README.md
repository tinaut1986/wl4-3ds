# GPU renderer (from zelda-tmc-3ds)

`port_ppu_gpu_3ds*.{c,h}`, `ppu_gpu_3ds_budget.h`, `ppu_gpu_3ds.v.pica`, `arm11_fast_mem.*`,
`sprite_lean_3ds.h`, `sprite_support_3ds.h`, `zone_depth_3ds.h`, `stereo_3ds.h`,
`port_zone_tiles.h`, `cpu/mode1.h` and `ppu_memory.h` are copied from
[tinaut1986/zelda-tmc-3ds](https://github.com/tinaut1986/zelda-tmc-3ds) (`platform/3ds/source`,
`port/`, `port/ppu/include`), release line v0.4.7: EstebanPdN's PICA200 renderer for Project
Picori, continued there. It draws a GBA frame (text and affine backgrounds, sprites, both windows
and the OBJ window, blending, brightness, mosaic, per-scanline register changes) with the GPU.

**License: GPL-3.0-or-later**, as the project they come from (Project Picori, zelda-tmc-3ds).
Building the 3DS port with them makes the 3DS binary GPL-3.0-or-later as a whole; the
decompilation's own MIT license is compatible with that.

Kept as they are, so fixes can travel both ways. What Minish Cap-specific inputs the frame view
has (widescreen shadow maps, scene pictures, zone depth, stereo depth per sprite) are left empty
by `../video_3ds.c`. The platform services they call come from `platform_3ds.h`,
`platform_gpu_3ds.h`, `debug_log_3ds.h`, `tmc3ds_build_config.h` and `gpu_compat_3ds.c`, written
for this port.
