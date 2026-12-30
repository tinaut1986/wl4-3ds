// The operating-system services of port/include/port/os.h, on the 3DS.
//
// The GBA's I/O registers: the game reaches them at WL4_3DS_IO_HOST (include/gba/gba_hw.h), a
// page this port leaves unmapped. Every access there faults; the exception handler decodes the
// ARM load or store (arm_access.c), runs it against the host view of the registers between the
// callbacks port/src/gba_io.c registered, and resumes the game after the instruction. That is
// what the PC port does with page protection, so gba_io.c works unchanged.
//
// The same handler catches GBA addresses the game reaches without translation (a u32 read from
// ROM data and used as a pointer, say): the access goes to the address's place in the GBA
// block, and the first few are logged with the instruction, so they can be fixed at the source.

#include <3ds.h>

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "arm_access.h"
#include "bottom_game_3ds.h"
#include "gba/gba_hw.h"
#include "os_3ds.h"
#include "port/gba_io.h"
#include "port/os.h"
#include "port/x86_access.h"

#define IO_GUEST_BASE 0x04000000u

static uint8_t sIoHost[0x1000] __attribute__((aligned(32)));
static PortTrapCallback sBefore, sAfter;
static PortFaultCallback sFaultCallback;

static unsigned long sTraps, sRedirects;
static unsigned long sKernelTraps;  // the traps the kernel delivered (os_3ds.c, Patching)
static uint32_t sRedirectLog[8][2];  // pc, address of the first untranslated accesses
static unsigned int sRedirectLogged;

// The handler runs on its own stack, with the exception data the kernel writes there.
// One handler stack per nesting level. Handling a trap can trap again: the I/O callbacks run
// game code (PortIoAdvance calls the game's HBlank handler, which writes the registers), and the
// kernel writes the new exception's registers at the top of the handler stack. On one shared
// stack that overwrote the outer trap's registers, and it resumed with another's r4, r6...
#define HANDLER_LEVELS 4
static uint8_t sHandlerStack[HANDLER_LEVELS][0x8000] __attribute__((aligned(8)));

// Implemented in os_3ds_asm.s.
void Os3dsExceptionEntry(ERRF_ExceptionInfo *excep, CpuRegisters *regs);

// --- Accesses ---------------------------------------------------------------------------------

enum Target {
    TARGET_NONE,
    TARGET_IO,         // the trapped register page
    TARGET_REDIRECT,   // a GBA address in a region the port moved
    TARGET_OPEN_BUS,   // the GBA BIOS (0x0000-0x3FFF): reads see its open bus, writes go nowhere
};

// The GBA BIOS cannot be read from outside it: a read returns the last opcode it fetched, the
// one after the SWI the game waits for VBlank with (port/src/gba_memory.c, as the PC build).
// The game reads it only through a pointer it has not set yet: DrawMapScreenSprites reads its
// animation through gUnk_3003C68 = 0 on the frame the map hands over to a level. Accesses go to
// the middle of this, at the address's offset in 16 bytes; refilled before each.
#define OPEN_BUS 0xE3A02004u
#define BIOS_SIZE 0x4000u
static uint32_t sOpenBus[12];

static enum Target Classify(uint32_t address, uint32_t *host)
{
    if (address - WL4_3DS_IO_HOST < 0x1000u) {
        *host = address - WL4_3DS_IO_HOST;
        return TARGET_IO;
    }
    if (address - IO_GUEST_BASE < 0x01000000u) {
        *host = address & 0xFFFu;
        return TARGET_IO;
    }
    // The GBA decodes 28 address bits: a pointer read from the open bus (0xE3A02004) reaches
    // IWRAM's mirror at 0x03A02004 there. Only from 0x40000000 up, where a 3DS application maps
    // nothing (below it are the linear heap, shared memory and the GPU's VRAM).
    if (address >= 0x40000000u && GbaHostAddress(address & 0x0FFFFFFFu) != (address & 0x0FFFFFFFu)
        && (address & 0x0FFFFFFFu) - IO_GUEST_BASE >= 0x01000000u) {
        *host = GbaHostAddress(address & 0x0FFFFFFFu);
        return TARGET_REDIRECT;
    }
    if (GbaHostAddress(address) != address) {
        *host = GbaHostAddress(address);
        return TARGET_REDIRECT;
    }
    if (address < BIOS_SIZE || (address >= 0x40000000u && (address & 0x0FFFFFFFu) < BIOS_SIZE)) {
        unsigned int i;
        for (i = 0; i < sizeof(sOpenBus) / sizeof(sOpenBus[0]); i++)
            ((volatile uint32_t *)sOpenBus)[i] = OPEN_BUS;
        *host = (uint32_t)sOpenBus + 16 + (address & 15u);
        return TARGET_OPEN_BUS;
    }
    return TARGET_NONE;
}

static uint32_t Load(uint8_t *p, unsigned int size, int signExtend)
{
    uint32_t v;

    if (size == 1)
        v = *p, v = signExtend ? (uint32_t)(int32_t)(int8_t)v : v;
    else if (size == 2)
        v = (uint32_t)p[0] | (uint32_t)p[1] << 8, v = signExtend ? (uint32_t)(int32_t)(int16_t)v : v;
    else
        v = (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
    return v;
}

static void Store(uint8_t *p, unsigned int size, uint32_t v)
{
    p[0] = (uint8_t)v;
    if (size >= 2)
        p[1] = (uint8_t)(v >> 8);
    if (size == 4) {
        p[2] = (uint8_t)(v >> 16);
        p[3] = (uint8_t)(v >> 24);
    }
}

// Where an access to `address` of `size` bytes goes: a pointer, or NULL to drop it (the
// unused part of the I/O page reads as 0 and ignores writes).
static uint8_t *Place(enum Target target, uint32_t address, unsigned int size)
{
    uint32_t host;

    if (target == TARGET_NONE)
        return Classify(address, &host) == TARGET_NONE ? (uint8_t *)address : NULL;
    if (Classify(address, &host) != target)
        return NULL;
    if (target == TARGET_IO)
        return host + size <= PORT_IO_SIZE ? sIoHost + host : NULL;
    return (uint8_t *)host;
}

// The last I/O accesses, for the crash report (debug/crash-io.txt).
#define IO_HISTORY 64
static struct {
    uint32_t pc, lr, address, value;
    uint8_t write, target, count, level;
} sIoHistory[IO_HISTORY];
static unsigned int sIoHistoryNext;
static unsigned int sHandlerDepth;

static int Emulate(CpuRegisters *regs, uint32_t pc, const struct ArmAccess *a, enum Target target)
{
    struct ArmAccessRegs r;
    uint32_t loaded[16];
    unsigned int i;
    int any = 0;
    uint32_t ioGuest = IO_GUEST_BASE;

    memcpy(r.r, regs->r, sizeof(regs->r));
    r.r[13] = regs->sp;
    r.r[14] = regs->lr;
    r.r[15] = pc;

    if (target == TARGET_IO) {
        uint32_t offset;
        Classify(a->units[0].address, &offset);
        // The register's GBA address; offsets past the registers (0x400 and up) reach no
        // register, and gba_io.c ignores them.
        ioGuest = IO_GUEST_BASE + offset;
        sTraps++;
        if (sBefore)
            sBefore(ioGuest, a->units[0].isWrite, pc);
    }
    for (i = 0; i < a->count; i++) {
        const struct ArmAccessUnit *u = &a->units[i];
        uint8_t *p = Place(target, u->address, u->size);
        if (p == NULL) {
            // A unit outside the page that faulted: a multiple transfer that crosses into
            // ordinary memory, which the instruction reaches directly.
            uint32_t host;
            if (Classify(u->address, &host) == TARGET_NONE)
                p = (uint8_t *)u->address;
        }
        if (u->isWrite) {
            uint32_t v = u->reg == 15 ? pc + 8 : r.r[u->reg];
            if (p)
                Store(p, u->size, v);
        } else {
            loaded[i] = p ? Load(p, u->size, u->signExtend) : 0;
        }
        any = 1;
    }
    {
        unsigned int h = sIoHistoryNext++ % IO_HISTORY;
        const struct ArmAccessUnit *u = &a->units[0];
        sIoHistory[h].pc = pc;
        sIoHistory[h].lr = regs->lr;
        sIoHistory[h].address = u->address;
        sIoHistory[h].value = u->isWrite ? (u->reg == 15 ? pc + 8 : r.r[u->reg]) : (a->count ? loaded[0] : 0);
        sIoHistory[h].write = (uint8_t)u->isWrite;
        sIoHistory[h].target = (uint8_t)target;
        sIoHistory[h].count = (uint8_t)a->count;
        sIoHistory[h].level = (uint8_t)sHandlerDepth;
    }
    if (target == TARGET_IO && sAfter)
        sAfter(ioGuest, a->units[0].isWrite, pc);

    if (a->writeback) {
        if (a->baseReg == 13)
            regs->sp = a->writebackValue;
        else if (a->baseReg == 14)
            regs->lr = a->writebackValue;
        else if (a->baseReg < 13)
            regs->r[a->baseReg] = a->writebackValue;
    }
    regs->pc = pc + 4;
    for (i = 0; i < a->count; i++) {
        const struct ArmAccessUnit *u = &a->units[i];
        if (u->isWrite)
            continue;
        if (u->reg < 13)
            regs->r[u->reg] = loaded[i];
        else if (u->reg == 13)
            regs->sp = loaded[i];
        else if (u->reg == 14)
            regs->lr = loaded[i];
        else
            regs->pc = loaded[i];  // bit 0 selects Thumb; Os3dsResume interworks
    }
    return any;
}

// --- The handler ------------------------------------------------------------------------------

static void Fatal(ERRF_ExceptionInfo *excep, CpuRegisters *regs) __attribute__((noreturn));
static void Patch(uint32_t site);
// The instruction at `pc` as the CPU may still run it: a patched site's original one, which a
// stale instruction cache line can run (and trap with) after the patch.
static uint32_t Instruction(uint32_t pc);

// Which instruction faulted: the kernel's saved pc points at it or 8 bytes past it, depending on
// the path the exception took. The one whose decoded access hits the faulting address is it:
// first one that reaches that very address, then one that reaches its page. (Page first took
// the wrong one of two stores in a row to the registers, and skipped what was between them.)
static unsigned long sFaultBack[3];  // how often each of kBack was the answer

static int FindFaulting(CpuRegisters *regs, uint32_t far, uint32_t *pcOut, struct ArmAccess *a)
{
    static const uint32_t kBack[] = { 0, 8, 4 };
    unsigned int pass, k, i;

    if (regs->cpsr & 0x20)
        return -1;  // Thumb: game code is built as ARM
    for (pass = 0; pass < 2; pass++) {
        for (k = 0; k < sizeof(kBack) / sizeof(kBack[0]); k++) {
            uint32_t pc = regs->pc - kBack[k];
            struct ArmAccessRegs r;
            memcpy(r.r, regs->r, sizeof(regs->r));
            r.r[13] = regs->sp;
            r.r[14] = regs->lr;
            r.r[15] = pc;
            if (ArmAccessDecode(Instruction(pc), &r, a))
                continue;
            for (i = 0; i < a->count; i++) {
                uint32_t address = a->units[i].address;
                if (pass == 0 ? far - address < a->units[i].size : (far & ~0xFFFu) == (address & ~0xFFFu)) {
                    *pcOut = pc;
                    sFaultBack[k]++;
                    return 0;
                }
            }
        }
    }
    return -1;
}

static int ConditionPassed(uint32_t insn, uint32_t cpsr)
{
    int n = (cpsr >> 31) & 1, z = (cpsr >> 30) & 1, c = (cpsr >> 29) & 1, v = (cpsr >> 28) & 1;

    switch (insn >> 28) {
    case 0x0: return z;
    case 0x1: return !z;
    case 0x2: return c;
    case 0x3: return !c;
    case 0x4: return n;
    case 0x5: return !n;
    case 0x6: return v;
    case 0x7: return !v;
    case 0x8: return c && !z;
    case 0x9: return !c || z;
    case 0xA: return n == v;
    case 0xB: return n != v;
    case 0xC: return !z && n == v;
    case 0xD: return z || n != v;
    default: return 1;
    }
}

// Where the game last touched the I/O registers (the watchdog reports it when the game hangs).
static volatile uint32_t sLastTrapPc, sLastTrapLr;

static void HandleException(ERRF_ExceptionInfo *excep, CpuRegisters *regs);

static void SetHandlerStack(unsigned int level)
{
    u8 *tls = (u8 *)getThreadLocalStorage();

    *(u32 *)(tls + 0x44) = (u32)(sHandlerStack[level] + sizeof(sHandlerStack[level]));
}

// Called by Os3dsExceptionEntry with the VFP registers saved, on sHandlerStack[sHandlerDepth].
// Returns to resume `regs`. A trap while handling this one goes to the next level's stack.
void Os3dsHandleException(ERRF_ExceptionInfo *excep, CpuRegisters *regs)
{
    if (sHandlerDepth + 1 >= HANDLER_LEVELS)
        Fatal(excep, regs);
    sHandlerDepth++;
    SetHandlerStack(sHandlerDepth);
    HandleException(excep, regs);
    sHandlerDepth--;
    SetHandlerStack(sHandlerDepth);
}

static void HandleException(ERRF_ExceptionInfo *excep, CpuRegisters *regs)
{
    struct ArmAccess access;
    uint32_t pc, host;
    enum Target target;

    if (excep->type != ERRF_EXCEPTION_DATA_ABORT)
        Fatal(excep, regs);
    target = Classify(excep->far, &host);
    if (target == TARGET_NONE || FindFaulting(regs, excep->far, &pc, &access))
        Fatal(excep, regs);
    if (!ConditionPassed(Instruction(pc), regs->cpsr)) {
        regs->pc = pc + 4;  // cannot fault, but be safe
        return;
    }
    if (target == TARGET_REDIRECT || target == TARGET_OPEN_BUS) {
        if (sRedirectLogged < 8) {
            sRedirectLog[sRedirectLogged][0] = pc;
            sRedirectLog[sRedirectLogged][1] = excep->far;
            sRedirectLogged++;
        }
        sRedirects++;
    }
    sLastTrapPc = pc;
    sLastTrapLr = regs->lr;
    sKernelTraps++;
    Emulate(regs, pc, &access, target);
    Patch(pc);
}

// --- Patching ---------------------------------------------------------------------------------
//
// Every trap is a data abort the kernel has to deliver, a few thousand a minute while playing.
// The console's kernel does not take that well: now and then it panics while delivering one,
// and the whole console freezes. So an instruction that trapped once is patched: it becomes a
// branch (with its condition) to a stub that emulates it in user mode, through the same Emulate
// (os_3ds_asm.s, Os3dsPatchCommon). After that, the site costs a function call and no
// exception. The code segment is made writable once, at start; if the system refuses, nothing
// is patched and every access traps as before.
//
// A site is patched for the access that trapped, but the instruction may be generic code that
// mostly reaches ordinary memory (a copy loop that once wrote to the registers). Such a site
// goes back to its original instruction after PATCH_PLAIN_LIMIT ordinary accesses, and is never
// patched again.
//
// The instruction cache is not invalidated (no system call for it is open to applications):
// until a site's line is refetched, the old instruction runs and traps as before, which is
// still correct. The stubs are all written at start (PatchInit), before any of them runs.

#define OS3DS_PATCH_MAX 8192  // the intro demos alone patch ~820 sites; keep in step with os_3ds_asm.s
#define PATCH_PLAIN_LIMIT 64

enum PatchState { PATCH_ACTIVE = 1, PATCH_REFUSED = 2 };

struct PatchSite {
    uint32_t site;   // the instruction's address
    uint32_t insn;   // the original instruction
    uint32_t plain;  // its accesses that reached ordinary memory, while patched
    uint32_t state;
};

// The accesses to the registers that can be told from the code, written into the program after it
// is linked (tools/io_sites.py): how many, then their addresses. They are patched at start, before
// the game runs, so they never reach the kernel. Not constant for the compiler: it would read
// the zeros it sees here.
#define IO_SITES_MAX 6143
__attribute__((used, section(".data.Os3dsIoSites"))) volatile uint32_t Os3dsIoSites[IO_SITES_MAX + 1] = { 0 };
static unsigned int sStartSites;  // sSites up to here are those, in the order of their addresses

extern uint32_t Os3dsPatchPool[OS3DS_PATCH_MAX * 4];
void Os3dsPatchCommon(void);

static struct PatchSite sSites[OS3DS_PATCH_MAX];
static unsigned int sSiteCount;
static Handle sProcess;
static uint32_t sTextBase, sTextEnd;
static bool sPatching;
static unsigned long sPatched, sUnpatched;

static uint32_t Branch(uint32_t cond, uint32_t from, uint32_t to);
static bool InBranchRange(uint32_t from, uint32_t to);
static bool PatchNew(uint32_t site);

static void PatchInit(void)
{
    MemInfo info;
    PageInfo page;

    if (R_FAILED(svcQueryMemory(&info, &page, (u32)Os3dsPatchCommon)))
        return;
    if (R_FAILED(svcDuplicateHandle(&sProcess, CUR_PROCESS_HANDLE)))
        return;
    if (R_FAILED(svcControlProcessMemory(sProcess, info.base_addr, info.base_addr, info.size, MEMOP_PROT,
                                         MEMPERM_READ | MEMPERM_WRITE | MEMPERM_EXECUTE))) {
        svcCloseHandle(sProcess);
        return;
    }
    sTextBase = info.base_addr;
    sTextEnd = info.base_addr + info.size;
    // Every stub is written now, before any runs. The instruction cache fills a 32-byte line
    // (two stubs) at a time: a stub written after its line was fetched would run as the zeros
    // the line held, NOPs that slide into the next stub and emulate another site's instruction.
    for (unsigned int i = 0; i < OS3DS_PATCH_MAX; i++) {
        uint32_t *stub = &Os3dsPatchPool[i * 4];
        stub[0] = 0xE52D0004u;  // str r0, [sp, #-4]!
        stub[1] = 0xE59F0000u;  // ldr r0, [pc, #0]
        stub[2] = Branch(0xE, (uint32_t)&stub[2], (uint32_t)Os3dsPatchCommon);
        stub[3] = (uint32_t)&sSites[i];
    }
    svcFlushProcessDataCache(sProcess, (u32)Os3dsPatchPool, sizeof(Os3dsPatchPool));
    sPatching = InBranchRange((uint32_t)&Os3dsPatchPool[(OS3DS_PATCH_MAX - 1) * 4 + 2], (uint32_t)Os3dsPatchCommon);
    for (unsigned int i = 0; i < Os3dsIoSites[0] && i < IO_SITES_MAX; i++)
        PatchNew(Os3dsIoSites[i + 1]);
    sStartSites = sSiteCount;
    svcFlushProcessDataCache(sProcess, sTextBase, sTextEnd - sTextBase);
}

static uint32_t Branch(uint32_t cond, uint32_t from, uint32_t to)
{
    return cond << 28 | 0x0A000000u | (((to - (from + 8)) >> 2) & 0x00FFFFFFu);
}

static bool InBranchRange(uint32_t from, uint32_t to)
{
    int32_t d = (int32_t)(to - (from + 8));
    return d >= -(32 << 20) && d < (32 << 20);
}

static struct PatchSite *FindSite(uint32_t site)
{
    unsigned int i, low = 0, high = sStartSites;

    while (low < high) {
        unsigned int middle = (low + high) / 2;
        if (sSites[middle].site == site)
            return &sSites[middle];
        if (sSites[middle].site < site)
            low = middle + 1;
        else
            high = middle;
    }
    for (i = sStartSites; i < sSiteCount; i++)
        if (sSites[i].site == site)
            return &sSites[i];
    return NULL;
}

static uint32_t Instruction(uint32_t pc)
{
    const struct PatchSite *s = FindSite(pc);

    return s ? s->insn : *(const uint32_t *)pc;
}

static void Patch(uint32_t site)
{
    // Not again: patched already (the old instruction still in the cache) or refused.
    if (sPatching && FindSite(site) == NULL && PatchNew(site))
        svcFlushProcessDataCache(sProcess, site, 4);
}

// A site not in sSites yet. True when it was changed; the caller writes the cache back.
static bool PatchNew(uint32_t site)
{
    const uint32_t pool = (uint32_t)Os3dsPatchPool;
    struct PatchSite *s;
    uint32_t insn, *stub;
    struct ArmAccessRegs r = { { 0 } };
    struct ArmAccess a;

    if (!sPatching || site < sTextBase || site + 4 > sTextEnd || (site - pool) < sizeof(Os3dsPatchPool)
        || sSiteCount >= OS3DS_PATCH_MAX)
        return false;
    insn = *(const uint32_t *)site;
    s = &sSites[sSiteCount];
    stub = &Os3dsPatchPool[sSiteCount * 4];
    sSiteCount++;
    s->site = site;
    s->insn = insn;
    s->plain = 0;
    s->state = PATCH_REFUSED;
    // Not: the unconditional space, anything the decoder does not know, a base register written
    // back to sp (the stub keeps the code's r0 just below sp), or a branch out of range.
    r.r[15] = site;
    if ((insn >> 28) == 0xF || ArmAccessDecode(insn, &r, &a) || (a.writeback && a.baseReg == 13)
        || !InBranchRange(site, (uint32_t)&stub[0]))
        return false;
    *(volatile uint32_t *)site = Branch(insn >> 28, site, (uint32_t)&stub[0]);
    s->state = PATCH_ACTIVE;
    sPatched++;
    return true;
}

static void Unpatch(struct PatchSite *s)
{
    *(volatile uint32_t *)s->site = s->insn;
    svcFlushProcessDataCache(sProcess, s->site, 4);
    s->state = PATCH_REFUSED;
    sPatched--;
    sUnpatched++;
}

// Called by Os3dsPatchCommon, with regs->pc = the site's record. Emulates the instruction (its
// condition held: the branch has the same) and leaves regs->pc after it.
void Os3dsPatchedAccess(CpuRegisters *regs)
{
    struct PatchSite *s = (struct PatchSite *)regs->pc;
    struct ArmAccessRegs r;
    struct ArmAccess a;
    enum Target target = TARGET_NONE;
    unsigned int i;

    memcpy(r.r, regs->r, sizeof(regs->r));
    r.r[13] = regs->sp;
    r.r[14] = regs->lr;
    r.r[15] = s->site;
    if (ArmAccessDecode(s->insn, &r, &a))
        svcBreak(USERBREAK_PANIC);  // it decoded when it was patched
    for (i = 0; i < a.count; i++) {
        uint32_t host;
        enum Target t = Classify(a.units[i].address, &host);
        if (t == TARGET_IO || ((t == TARGET_REDIRECT || t == TARGET_OPEN_BUS) && target == TARGET_NONE))
            target = t;
    }
    if (target == TARGET_REDIRECT || target == TARGET_OPEN_BUS)
        sRedirects++;
    if (target == TARGET_IO) {
        sLastTrapPc = s->site;
        sLastTrapLr = regs->lr;
    }
    Emulate(regs, s->site, &a, target);
    if (target == TARGET_NONE && s->state == PATCH_ACTIVE && ++s->plain >= PATCH_PLAIN_LIMIT)
        Unpatch(s);
}

void Os3dsFaultBack(unsigned long out[3])
{
    out[0] = sFaultBack[0];
    out[1] = sFaultBack[1];
    out[2] = sFaultBack[2];
}

void Os3dsPatchStats(unsigned long *kernelTraps, unsigned long *patched, unsigned long *unpatched)
{
    *kernelTraps = sKernelTraps;
    *patched = sPatched;
    *unpatched = sUnpatched;
}

// --- Fatal faults -----------------------------------------------------------------------------

// Set by main_3ds.c: called every 0.1 s after a crash; exits the process (starting the game
// again) when SITE RESTART asks for it, otherwise returns false.
static bool (*sCrashRestart)(void);

void Os3dsSetCrashRestart(bool (*restart)(void))
{
    sCrashRestart = restart;
}

// debug/crash-io.txt: the last I/O accesses, and where the ROM in memory no longer matches
// rom.gba (the game must never write there).
static void WriteCrashDetails(void)
{
    static uint8_t chunk[0x10000];
    FILE *out, *rom;
    unsigned int i, differences = 0;

    mkdir(WL4_3DS_DATA_DIR "debug", 0777);
    out = fopen(WL4_3DS_DATA_DIR "debug/crash-io.txt", "w");
    if (out == NULL)
        return;
    fprintf(out, "last I/O accesses, oldest first (level: 0 patched, 1+ kernel trap nesting)\n");
    for (i = 0; i < IO_HISTORY; i++) {
        unsigned int h = (sIoHistoryNext + i) % IO_HISTORY;
        if (sIoHistory[h].pc == 0)
            continue;
        fprintf(out, "pc exe+%06lX lr %08lX %s %08lX = %08lX units %u target %u level %u\n",
                (unsigned long)PortOsExecutableOffset(sIoHistory[h].pc), (unsigned long)sIoHistory[h].lr,
                sIoHistory[h].write ? "W" : "R", (unsigned long)sIoHistory[h].address,
                (unsigned long)sIoHistory[h].value, sIoHistory[h].count, sIoHistory[h].target, sIoHistory[h].level);
    }
    rom = fopen(WL4_3DS_DATA_DIR "rom.gba", "rb");
    if (rom != NULL) {
        uint32_t offset = 0;
        size_t got;
        while (differences < 32 && (got = fread(chunk, 1, sizeof(chunk), rom)) > 0) {
            const uint8_t *mem = (const uint8_t *)(uintptr_t)(0x08000000u + offset);
            size_t j;
            for (j = 0; j < got && differences < 32; j++)
                if (mem[j] != chunk[j]) {
                    fprintf(out, "ROM differs at %08lX: memory %02X file %02X\n", (unsigned long)(0x08000000u + offset + j),
                            mem[j], chunk[j]);
                    differences++;
                    while (j + 1 < got && mem[j + 1] != chunk[j + 1])
                        j++;  // one line a run
                }
            offset += (uint32_t)got;
        }
        fclose(rom);
        fprintf(out, "ROM compared: %s\n", differences ? "differs" : "matches the file");
    }
    fclose(out);
}

static void Fatal(ERRF_ExceptionInfo *excep, CpuRegisters *regs)
{
    static const char *const kTypes[] = { "prefetch abort", "data abort", "undefined instruction", "VFP" };
    char text[2048];
    int n = 0, i;

    n += snprintf(text + n, sizeof(text) - n, "Wario Land 4 3DS crashed: %s\n",
                  excep->type < 4 ? kTypes[excep->type] : "exception");
    n += snprintf(text + n, sizeof(text) - n, "pc %08lX (exe+%lX) lr %08lX sp %08lX\nfar %08lX fsr %08lX cpsr %08lX\n",
                  (unsigned long)regs->pc, (unsigned long)PortOsExecutableOffset(regs->pc), (unsigned long)regs->lr,
                  (unsigned long)regs->sp, (unsigned long)excep->far, (unsigned long)excep->fsr,
                  (unsigned long)regs->cpsr);
    for (i = 0; i < 13; i++)
        n += snprintf(text + n, sizeof(text) - n, "r%-2d %08lX%s", i, (unsigned long)regs->r[i], i % 4 == 3 ? "\n" : "  ");
    n += snprintf(text + n, sizeof(text) - n, "\nI/O accesses %lu (kernel traps %lu, sites patched %lu), untranslated accesses %lu\n",
                  sTraps, sKernelTraps, sPatched, sRedirects);
    n += snprintf(text + n, sizeof(text) - n, "faulting pc at the kernel's pc %lu, -8 %lu, -4 %lu\n", sFaultBack[0],
                  sFaultBack[1], sFaultBack[2]);
    // Where the game was, and the code addresses on the game's stack (most recent first): enough
    // to tell which caller handed over a bad pointer.
    if (n < (int)sizeof(text))
        n += BottomGameDescribe(text + n, sizeof(text) - n);
    if (regs->sp >= WL4_3DS_STACK_LIMIT && regs->sp < WL4_3DS_STACK_TOP && n < (int)sizeof(text) - 16) {
        const uint32_t *word = (const uint32_t *)(regs->sp & ~3u);
        const uint32_t *top = (const uint32_t *)WL4_3DS_STACK_TOP;
        int found = 0;
        n += snprintf(text + n, sizeof(text) - n, "stack:");
        for (; word < top && found < 16 && n < (int)sizeof(text) - 12; word++) {
            if (*word >= 0x00100000u && *word < 0x00800000u) {
                n += snprintf(text + n, sizeof(text) - n, " %lX", (unsigned long)PortOsExecutableOffset(*word));
                found++;
            }
        }
        if (n < (int)sizeof(text) - 1)
            n += snprintf(text + n, sizeof(text) - n, "\n");
    }
    Os3dsCrashReport(text);
    WriteCrashDetails();
    if (sFaultCallback)
        sFaultCallback(PORT_FAULT_READ, excep->far, regs->pc, regs->sp);
    for (;;) {
        svcSleepThread(100000000LL);
        if (sCrashRestart && sCrashRestart())
            break;  // not reached: it exits
    }
    for (;;)
        svcSleepThread(1000000000LL);
}

// --- os.h ---------------------------------------------------------------------------------------

int PortOsMapTrappedRegion(uintptr_t address, size_t reserve, size_t size, uint8_t **hostView,
                           PortTrapCallback before, PortTrapCallback after)
{
    (void)address;
    (void)reserve;
    (void)size;
    sBefore = before;
    sAfter = after;
    *hostView = sIoHost;
    return 0;
}

void Os3dsInstallExceptionHandler(void)
{
    threadOnException((ExceptionHandler)Os3dsExceptionEntry, sHandlerStack[0] + sizeof(sHandlerStack[0]),
                      WRITE_DATA_TO_HANDLER_STACK);
    PatchInit();
}

void PortOsInstallFaultHandler(PortFaultCallback callback)
{
    sFaultCallback = callback;
}

void PortOsRedirectFaults(PortRedirectCallback redirect)
{
    (void)redirect;
}

int PortOsReserveFixed(uintptr_t address, size_t size)
{
    (void)address;
    (void)size;
    return 0;
}

int PortOsProtect(uintptr_t address, size_t size, enum PortProtection protection)
{
    (void)address;
    (void)size;
    (void)protection;
    return 0;
}

void PortOsDescribeAddress(uintptr_t address, char *buffer, size_t size)
{
    snprintf(buffer, size, "0x%08lX", (unsigned long)address);
}

void PortOsWriteError(const char *message)
{
    Os3dsLog("%s", message);
}

void PortOsShowErrors(int show)
{
    (void)show;
}

uintptr_t PortOsExecutableOffset(uintptr_t pc)
{
    // Applications are loaded at 0x00100000; the map file gives the function.
    return pc >= 0x00100000u && pc < 0x04000000u ? pc - 0x00100000u : 0;
}

long PortOsReadFile(const char *path, void *buffer, size_t size, int *missing)
{
    FILE *f = fopen(path, "rb");
    size_t n;

    *missing = 0;
    if (f == NULL) {
        *missing = 1;
        return -1;
    }
    n = fread(buffer, 1, size, f);
    fclose(f);
    return (long)n;
}

int PortOsWriteFileAtomic(const char *path, const void *data, size_t size, char *error, size_t errorSize)
{
    char temporary[512];
    FILE *f;

    snprintf(temporary, sizeof(temporary), "%s.tmp", path);
    f = fopen(temporary, "wb");
    if (f == NULL) {
        snprintf(error, errorSize, "cannot create %s", temporary);
        return -1;
    }
    if (fwrite(data, 1, size, f) != size || fflush(f) != 0) {
        fclose(f);
        remove(temporary);
        snprintf(error, errorSize, "cannot write %s", temporary);
        return -1;
    }
    fclose(f);
    // The SD card's rename does not replace an existing file.
    remove(path);
    if (rename(temporary, path) != 0) {
        snprintf(error, errorSize, "cannot rename %s", temporary);
        return -1;
    }
    return 0;
}

void Os3dsLastTrap(uint32_t *pc, uint32_t *lr)
{
    *pc = sLastTrapPc;
    *lr = sLastTrapLr;
}

unsigned long Os3dsTrapCount(void)
{
    return sTraps;
}

unsigned long Os3dsRedirectCount(void)
{
    return sRedirects;
}

unsigned int Os3dsRedirectLog(uint32_t (*out)[2], unsigned int max)
{
    unsigned int i;

    for (i = 0; i < sRedirectLogged && i < max; i++) {
        out[i][0] = sRedirectLog[i][0];
        out[i][1] = sRedirectLog[i][1];
    }
    return i;
}

// port/include/port/x86_access.h, for ARM: how many bytes the load or store at `code` moves.
// port/src/gba_io.c asks it for the trapped instruction (the pc its callbacks received), to tell
// which sound register bytes a store wrote.
unsigned int PortX86AccessSize(const uint8_t *code)
{
    struct ArmAccessRegs regs;
    struct ArmAccess a;
    unsigned int i, size = 0;

    memset(&regs, 0, sizeof(regs));
    regs.r[15] = (uint32_t)(uintptr_t)code;
    if (ArmAccessDecode(Instruction(regs.r[15]), &regs, &a))  // a patched site holds a branch
        return 0;
    for (i = 0; i < a.count; i++)
        size += a.units[i].size;
    return size;
}
