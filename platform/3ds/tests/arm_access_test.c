// Host test for the ARM load/store decoder: platform/3ds/tests/run_arm_access_test.sh.
#include <stdio.h>
#include <string.h>
#include "../source/arm_access.h"

struct Case {
    const char *text;
    uint32_t insn;
    int ok;              // decodes
    unsigned int count;
    uint32_t addr0;
    uint8_t size0, write0, sign0, reg0;
    int writeback;
    uint32_t wbValue;
};

#include "arm_access_cases.inc"

int main(void)
{
    struct ArmAccessRegs regs;
    unsigned int i, fails = 0;

    for (i = 0; i < 15; i++)
        regs.r[i] = 0x08848000u + i * 0x10;  // r_i = I/O page + 16 * i
    regs.r[15] = 0x00100000u;
    for (i = 0; i < sizeof(kCases) / sizeof(kCases[0]); i++) {
        const struct Case *c = &kCases[i];
        struct ArmAccess a;
        int rc = ArmAccessDecode(c->insn, &regs, &a);
        int bad = (rc == 0) != c->ok;
        if (!bad && c->ok)
            bad = a.count != c->count || a.units[0].address != c->addr0 || a.units[0].size != c->size0
                  || a.units[0].isWrite != c->write0 || a.units[0].signExtend != c->sign0 || a.units[0].reg != c->reg0
                  || a.writeback != c->writeback || (c->writeback && a.writebackValue != c->wbValue);
        if (bad) {
            fails++;
            printf("FAIL %-28s rc %d count %u addr %08X size %u w %u s %u reg %u wb %d %08X\n", c->text, rc, a.count,
                   a.units[0].address, a.units[0].size, a.units[0].isWrite, a.units[0].signExtend, a.units[0].reg,
                   a.writeback, a.writebackValue);
        }
    }
    printf("%u cases, %u failures\n", (unsigned)(sizeof(kCases) / sizeof(kCases[0])), fails);
    return fails != 0;
}
