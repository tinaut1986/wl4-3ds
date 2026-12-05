// The 3DS memory map of the port (include/gba/gba_hw.h): libctru's heap setup, replaced.
//
//   0x08000000  ROM, 8 MiB, at its real GBA address
//   0x08800000  EWRAM, IWRAM            (mapped)
//   0x08848000  I/O registers            (NOT mapped: every access traps, os_3ds.c)
//   0x08849000  palette, VRAM, OAM, SRAM (mapped)
//   0x0887B000  unmapped: the game stack's guard
//   0x08890000  the game coroutine's stack, 1 MiB
//   0x08990000  the newlib heap (malloc), the rest of the application heap
//
// The linear heap (GPU buffers, audio) is allocated as libctru does.

#include <3ds.h>

#include "gba/gba_hw.h"
#include "port/gba_memory.h"

extern char *fake_heap_start;
extern char *fake_heap_end;

u32 __ctru_heap;
u32 __ctru_heap_size;
u32 __ctru_linear_heap;
u32 __ctru_linear_heap_size;

// GPU buffers, the renderer's textures and the audio buffers: what the linear heap needs.
#define LINEAR_HEAP_SIZE (16u << 20)

static void Map(u32 address, u32 size)
{
    u32 out;

    if (R_FAILED(svcControlMemory(&out, address, 0, size, MEMOP_ALLOC, MEMPERM_READ | MEMPERM_WRITE)))
        svcBreak(USERBREAK_PANIC);
}

void __system_allocateHeaps(void)
{
    Handle reslimit = 0;
    s64 maxCommit = 0, currentCommit = 0;
    ResourceLimitType type = RESLIMIT_COMMIT;
    u32 remaining, fixed, heapSize;

    if (R_FAILED(svcGetResourceLimit(&reslimit, CUR_PROCESS_HANDLE)))
        svcBreak(USERBREAK_PANIC);
    svcGetResourceLimitLimitValues(&maxCommit, reslimit, &type, 1);
    svcGetResourceLimitCurrentValues(&currentCommit, reslimit, &type, 1);
    svcCloseHandle(reslimit);
    remaining = (u32)(maxCommit - currentCommit) & ~0xFFFu;

    fixed = (WL4_3DS_IO_HOST - WL4_3DS_ROM_HOST) + (WL4_3DS_GBA_BLOCK_END - WL4_3DS_PLTT_HOST)
          + (WL4_3DS_STACK_TOP - WL4_3DS_STACK_LIMIT);
    __ctru_linear_heap_size = LINEAR_HEAP_SIZE;
    if (remaining < fixed + __ctru_linear_heap_size + (4u << 20))
        svcBreak(USERBREAK_PANIC);
    heapSize = (remaining - fixed - __ctru_linear_heap_size) & ~0xFFFu;
    if (heapSize > OS_HEAP_AREA_END - WL4_3DS_HEAP_START)
        heapSize = OS_HEAP_AREA_END - WL4_3DS_HEAP_START;

    // ROM, EWRAM and IWRAM; the I/O page stays unmapped; palette to SRAM; the stack; the heap.
    Map(WL4_3DS_ROM_HOST, WL4_3DS_IO_HOST - WL4_3DS_ROM_HOST);
    Map(WL4_3DS_PLTT_HOST, WL4_3DS_GBA_BLOCK_END - WL4_3DS_PLTT_HOST);
    Map(WL4_3DS_STACK_LIMIT, WL4_3DS_STACK_TOP - WL4_3DS_STACK_LIMIT);
    Map(WL4_3DS_HEAP_START, heapSize);
    __ctru_heap = WL4_3DS_HEAP_START;
    __ctru_heap_size = heapSize;

    if (R_FAILED(svcControlMemory(&__ctru_linear_heap, 0, 0, __ctru_linear_heap_size, MEMOP_ALLOC_LINEAR,
                                  MEMPERM_READ | MEMPERM_WRITE)))
        svcBreak(USERBREAK_PANIC);
    mappableInit(OS_MAP_AREA_BEGIN, OS_MAP_AREA_END);

    fake_heap_start = (char *)__ctru_heap;
    fake_heap_end = fake_heap_start + __ctru_heap_size;
}

// port/include/port/gba_memory.h, as far as the 3DS needs it.

int PortReserveGbaMemory(void)
{
    return 0;  // done by __system_allocateHeaps, before main
}

int PortProtectRom(void)
{
    return 0;  // the ROM stays writable: the heap area cannot be made read-only piecewise cheaply
}

const char *PortGbaRegionName(uintptr_t address)
{
    if (address - WL4_3DS_ROM_HOST < WL4_3DS_ROM_MAX)
        return "ROM";
    if (address - WL4_3DS_EWRAM_HOST < 0x40000u)
        return "EWRAM";
    if (address - WL4_3DS_IWRAM_HOST < 0x8000u)
        return "IWRAM";
    if (address - WL4_3DS_IO_HOST < 0x1000u)
        return "I/O";
    if (address - WL4_3DS_PLTT_HOST < 0x1000u)
        return "palette";
    if (address - WL4_3DS_VRAM_HOST < 0x20000u)
        return "VRAM";
    if (address - WL4_3DS_OAM_HOST < 0x1000u)
        return "OAM";
    if (address - WL4_3DS_SRAM_HOST < 0x10000u)
        return "SRAM";
    if (address - WL4_3DS_STACK_LIMIT < WL4_3DS_STACK_TOP - WL4_3DS_STACK_LIMIT)
        return "game stack";
    return NULL;
}

void PortInstallFaultHandler(void)
{
}
