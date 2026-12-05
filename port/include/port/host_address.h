#ifndef GUARD_PORT_HOST_ADDRESS_H
#define GUARD_PORT_HOST_ADDRESS_H

#include <stdint.h>

// GBA addresses as the port runtime sees them. On the PC GBA memory sits at the real GBA
// addresses, so both conversions are the identity. On the 3DS (WL4_3DS) RAM and the hardware
// live in a block of the 3DS heap (include/gba/gba_hw.h):
//
//   PortHostAddress(a)   where a GBA address is on this machine; host addresses pass through
//   PortGuestAddress(h)  the GBA address a host address in the block stands for; others pass
//
// Values the game writes to registers and pointers it stores may be of either kind, so the
// runtime converts with these before it compares an address with a GBA region.

#ifdef WL4_3DS
#include "gba/gba_hw.h"
#define PortHostAddress(a) ((uintptr_t)GbaHostAddress((uint32_t)(a)))
#define PortGuestAddress(h) ((uint32_t)GbaGuestAddress((uint32_t)(h)))
#else
#define PortHostAddress(a) ((uintptr_t)(a))
#define PortGuestAddress(h) ((uint32_t)(h))
#endif

#endif  // GUARD_PORT_HOST_ADDRESS_H
