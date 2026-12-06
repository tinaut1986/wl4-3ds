#ifndef GUARD_GBA_GBA_HW_H
#define GUARD_GBA_GBA_HW_H

// Where the GBA's memory regions are on the machine running the game.
//
// On the GBA and on the PC port every GBA address is where the game expects it (the PC maps
// the regions at their real addresses), so GBA_HW() and GbaHostAddress() are the identity and
// agbcc sees the original expressions.
//
// A 3DS application cannot map anything below 0x08000000. The 3DS port (WL4_3DS) maps the ROM
// at its real address, 0x08000000, which is where the 3DS heap area begins, and keeps EWRAM,
// IWRAM, I/O, palette, VRAM, OAM and SRAM in one block right after it (WL4_3DS_GBA_BLOCK).
// Every GBA address in those regions is translated into the block:
//
//   GBA_HW(addr)          a constant GBA address, as a constant expression (unsigned int on the 3DS)
//   GbaHostAddress(addr)  any address at run time: GBA addresses in those regions are moved
//                         into the block, everything else (host addresses, the ROM) is returned
//                         unchanged. GbaHostAddress(GbaHostAddress(x)) == GbaHostAddress(x).
//   GbaGuestAddress(p)    the inverse, for the few places that need the GBA's own address back.
//
// Mirrors are folded into each region (EWRAM every 256 KiB, IWRAM every 32 KiB, and so on). The
// layout must match platform/3ds/source/mem_3ds.c, which allocates it, and the symbol table
// port/tools/gen_symbols.py writes for the 3DS.

#ifdef WL4_3DS

#define WL4_3DS_ROM_HOST    0x08000000u
#define WL4_3DS_ROM_MAX     0x00800000u
#define WL4_3DS_GBA_BLOCK   0x08800000u
#define WL4_3DS_EWRAM_HOST  0x08800000u  // 256 KiB
#define WL4_3DS_IWRAM_HOST  0x08840000u  //  32 KiB
#define WL4_3DS_IO_HOST     0x08848000u  //   4 KiB (1 KiB used)
#define WL4_3DS_PLTT_HOST   0x08849000u  //   4 KiB (1 KiB used)
#define WL4_3DS_VRAM_HOST   0x0884A000u  // 128 KiB (96 KiB and its mirror window)
#define WL4_3DS_OAM_HOST    0x0886A000u  //   4 KiB (1 KiB used)
#define WL4_3DS_SRAM_HOST   0x0886B000u  //  64 KiB
#define WL4_3DS_GBA_BLOCK_END 0x0887B000u
// Then a 64 KiB unmapped guard, the game coroutine's 1 MiB stack (PORT_GAME_STACK_LIMIT..TOP in
// port/include/port/gba_memory.h), and the newlib heap.
#define WL4_3DS_STACK_GUARD 0x08880000u
#define WL4_3DS_STACK_LIMIT 0x08890000u
#define WL4_3DS_STACK_TOP   0x08990000u
#define WL4_3DS_HEAP_START  0x08990000u

// Plain unsigned int, not u32: this header is also included next to libctru, whose u32 is
// uint32_t (unsigned long with devkitARM). Both are 32 bits.
#define GBA_HW_U_(a) ((unsigned int)(a))
#define GBA_HW_IN_(a, lo, n) (GBA_HW_U_(a) - (lo) < (n))
#define GBA_HW(a)                                                                               \
    (GBA_HW_IN_(a, 0x02000000u, 0x01000000u) ? WL4_3DS_EWRAM_HOST + (GBA_HW_U_(a) & 0x3FFFFu)   \
   : GBA_HW_IN_(a, 0x03000000u, 0x01000000u) ? WL4_3DS_IWRAM_HOST + (GBA_HW_U_(a) & 0x7FFFu)    \
   : GBA_HW_IN_(a, 0x04000000u, 0x01000000u) ? WL4_3DS_IO_HOST + (GBA_HW_U_(a) & 0xFFFu)        \
   : GBA_HW_IN_(a, 0x05000000u, 0x01000000u) ? WL4_3DS_PLTT_HOST + (GBA_HW_U_(a) & 0x3FFu)      \
   : GBA_HW_IN_(a, 0x06000000u, 0x01000000u) ? WL4_3DS_VRAM_HOST + (GBA_HW_U_(a) & 0x1FFFFu)    \
   : GBA_HW_IN_(a, 0x07000000u, 0x01000000u) ? WL4_3DS_OAM_HOST + (GBA_HW_U_(a) & 0x3FFu)       \
   : GBA_HW_IN_(a, 0x0E000000u, 0x01000000u) ? WL4_3DS_SRAM_HOST + (GBA_HW_U_(a) & 0xFFFFu)     \
   : GBA_HW_U_(a))

static inline unsigned int GbaHostAddress(unsigned int a)
{
    return GBA_HW(a);
}

static inline unsigned int GbaGuestAddress(unsigned int h)
{
    if (h - WL4_3DS_GBA_BLOCK >= WL4_3DS_GBA_BLOCK_END - WL4_3DS_GBA_BLOCK)
        return h;
    if (h < WL4_3DS_IWRAM_HOST)
        return 0x02000000u + (h - WL4_3DS_EWRAM_HOST);
    if (h < WL4_3DS_IO_HOST)
        return 0x03000000u + (h - WL4_3DS_IWRAM_HOST);
    if (h < WL4_3DS_PLTT_HOST)
        return 0x04000000u + (h - WL4_3DS_IO_HOST);
    if (h < WL4_3DS_VRAM_HOST)
        return 0x05000000u + (h - WL4_3DS_PLTT_HOST);
    if (h < WL4_3DS_OAM_HOST)
        return 0x06000000u + (h - WL4_3DS_VRAM_HOST);
    if (h < WL4_3DS_SRAM_HOST)
        return 0x07000000u + (h - WL4_3DS_OAM_HOST);
    return 0x0E000000u + (h - WL4_3DS_SRAM_HOST);
}

#else

#define GBA_HW(a) (a)
#define GbaHostAddress(a) (a)
#define GbaGuestAddress(a) (a)

#endif

#endif  // GUARD_GBA_GBA_HW_H
