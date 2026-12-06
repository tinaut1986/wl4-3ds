#include "arm_access.h"

#include <string.h>

static uint32_t Reg(const struct ArmAccessRegs *regs, unsigned int n)
{
    // Reading pc as an operand gives the instruction's address + 8.
    return n == 15 ? regs->r[15] + 8 : regs->r[n];
}

static uint32_t ShiftedRegister(uint32_t insn, const struct ArmAccessRegs *regs)
{
    uint32_t rm = Reg(regs, insn & 0xF);
    unsigned int amount = (insn >> 7) & 0x1F;

    switch ((insn >> 5) & 3) {
    case 0:  // LSL
        return rm << amount;
    case 1:  // LSR; #0 means #32
        return amount ? rm >> amount : 0;
    case 2:  // ASR; #0 means #32
        return amount ? (uint32_t)((int32_t)rm >> amount) : (uint32_t)((int32_t)rm >> 31);
    default:  // ROR; #0 is RRX, which needs the carry flag: taken as clear
        return amount ? (rm >> amount) | (rm << (32 - amount)) : rm >> 1;
    }
}

static void Add(struct ArmAccess *out, uint32_t address, unsigned int size, int isWrite, int signExtend,
                unsigned int reg)
{
    struct ArmAccessUnit *u = &out->units[out->count++];

    u->address = address;
    u->size = (uint8_t)size;
    u->isWrite = (uint8_t)isWrite;
    u->signExtend = (uint8_t)signExtend;
    u->reg = (uint8_t)reg;
    if (!isWrite && reg == 15)
        out->loadsPc = 1;
}

int ArmAccessDecode(uint32_t insn, const struct ArmAccessRegs *regs, struct ArmAccess *out)
{
    unsigned int rn = (insn >> 16) & 0xF, rd = (insn >> 12) & 0xF;
    int p = (insn >> 24) & 1, u = (insn >> 23) & 1, w = (insn >> 21) & 1, l = (insn >> 20) & 1;
    uint32_t base, offset, address;

    memset(out, 0, sizeof(*out));
    out->baseReg = (uint8_t)rn;
    if ((insn >> 28) == 0xF)
        return -1;  // unconditional space: PLD and friends, not data accesses
    base = Reg(regs, rn);

    if (((insn >> 26) & 3) == 1) {
        // LDR, STR, LDRB, STRB (and the T variants, which act the same in user mode).
        int byte = (insn >> 22) & 1;
        if ((insn >> 25) & 1) {
            if (insn & 0x10)
                return -1;  // media instructions share this space
            offset = ShiftedRegister(insn, regs);
        } else {
            offset = insn & 0xFFF;
        }
        address = u ? base + offset : base - offset;
        Add(out, p ? address : base, byte ? 1 : 4, !l, 0, rd);
        if (!p || w) {
            out->writeback = 1;
            out->writebackValue = address;
        }
        return 0;
    }

    if (((insn >> 25) & 7) == 0 && (insn & 0x90) == 0x90 && ((insn >> 5) & 3) != 0) {
        // LDRH, STRH, LDRSB, LDRSH, LDRD, STRD.
        unsigned int sh = (insn >> 5) & 3;
        if ((insn >> 22) & 1)
            offset = ((insn >> 4) & 0xF0) | (insn & 0xF);
        else
            offset = Reg(regs, insn & 0xF);
        address = u ? base + offset : base - offset;
        uint32_t at = p ? address : base;
        if (l) {
            if (sh == 1)
                Add(out, at, 2, 0, 0, rd);
            else if (sh == 2)
                Add(out, at, 1, 0, 1, rd);
            else
                Add(out, at, 2, 0, 1, rd);
        } else if (sh == 1) {
            Add(out, at, 2, 1, 0, rd);
        } else {
            // LDRD (sh 2) and STRD (sh 3): an even register pair.
            if (rd & 1)
                return -1;
            Add(out, at, 4, sh == 3, 0, rd);
            Add(out, at + 4, 4, sh == 3, 0, rd + 1);
        }
        if (!p || w) {
            out->writeback = 1;
            out->writebackValue = address;
        }
        return 0;
    }

    if (((insn >> 25) & 7) == 4) {
        // LDM, STM.
        unsigned int list = insn & 0xFFFF, n = 0, i;
        uint32_t start;
        if ((insn >> 22) & 1)
            return -1;  // user-bank or exception-return forms
        for (i = 0; i < 16; i++)
            n += (list >> i) & 1;
        if (n == 0)
            return -1;
        if (u)
            start = p ? base + 4 : base;
        else
            start = p ? base - 4 * n : base - 4 * n + 4;
        for (i = 0; i < 16; i++)
            if ((list >> i) & 1) {
                Add(out, start, 4, !l, 0, i);
                start += 4;
            }
        if (w) {
            out->writeback = 1;
            out->writebackValue = u ? base + 4 * n : base - 4 * n;
        }
        return 0;
    }

    return -1;
}
