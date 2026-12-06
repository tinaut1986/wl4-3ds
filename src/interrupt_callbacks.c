#include "interrupt_callbacks.h"

#include "interrupts.h"

void InterruptCallbackCallVBlank(void)
{
    if (GF(gVBlankCallback) != NULL) {
        GF(gVBlankCallback)();
    }

    REG_IF |= INTR_FLAG_VBLANK;
    gInterruptCheck = 1;
}

void InterruptCallbackSetVBlank(ProcedureFunc cb)
{
    GF_SET(gVBlankCallback, cb);
    if (cb == NULL) {
        GF_SET(gVBlankCallback, InterruptCallbackEmpty);
    }
}

#ifdef WL4_3DS
#include "port/gba_io.h"
#endif
void InterruptCallbackCallHBlank(void)
{
    if (GF(gHBlankCallback) != NULL) {
        GF(gHBlankCallback)();
    }

#ifdef WL4_3DS
    // REG_IF |= INTR_FLAG_HBLANK without the register page's emulation, ~10 us an access on the
    // 3DS, at every line of a raster effect (see hblank.c): the store writes back every pending
    // bit with HBlank's, and writing 1 clears a bit.
    {
        uint16_t pending = PortIoRead16(0x202);
        PortIoWrite16(0x202, pending & (uint16_t)~(pending | INTR_FLAG_HBLANK));
    }
#else
    REG_IF |= INTR_FLAG_HBLANK;
#endif
}

void InterruptCallbackSetHBlank(ProcedureFunc cb)
{
    GF_SET(gHBlankCallback, cb);
    if (cb == NULL) {
        GF_SET(gHBlankCallback, InterruptCallbackEmpty);
    }
}

void InterruptCallbackCallVCount(void)
{
    if (GF(gVCountCallback) != NULL) {
        GF(gVCountCallback)();
    }

    REG_IF |= INTR_FLAG_VCOUNT;
}

void InterruptCallbackSetVCount(ProcedureFunc cb)
{
    GF_SET(gVCountCallback, cb);
    if (cb == NULL) {
        GF_SET(gVCountCallback, InterruptCallbackEmpty);
    }
}

void InterruptCallbackEmpty(void) {}
