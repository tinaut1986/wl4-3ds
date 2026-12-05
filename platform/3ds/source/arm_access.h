#ifndef WL4_3DS_ARM_ACCESS_H
#define WL4_3DS_ARM_ACCESS_H

#include <stdint.h>

// Decoding and emulating the ARM load/store instruction that faulted, for the trapped I/O page
// and for GBA addresses the game reaches without translation (os_3ds.c). Pure C, no libctru,
// so it can be tested on the PC (platform/3ds/tests/arm_access_test.c).

// r[0..14], r[15] = the faulting instruction's address.
struct ArmAccessRegs {
    uint32_t r[16];
};

// One memory access the instruction makes, in order.
struct ArmAccessUnit {
    uint32_t address;
    uint8_t size;     // 1, 2 or 4
    uint8_t isWrite;
    uint8_t signExtend;
    uint8_t reg;      // the register loaded or stored
};

struct ArmAccess {
    struct ArmAccessUnit units[16];
    unsigned int count;
    int writeback;          // the base register is written back with writebackValue
    uint8_t baseReg;
    uint32_t writebackValue;
    int loadsPc;            // LDR pc / LDM with pc: the next instruction is the loaded value
};

// Decodes the ARM instruction `insn` executed with `regs` (r[15] = its address). Returns 0 and
// fills *out for the loads and stores this knows (LDR/STR/LDRB/STRB, LDRH/STRH/LDRSB/LDRSH,
// LDRD/STRD, LDM/STM without the S bit), -1 for anything else.
int ArmAccessDecode(uint32_t insn, const struct ArmAccessRegs *regs, struct ArmAccess *out);

#endif  // WL4_3DS_ARM_ACCESS_H
