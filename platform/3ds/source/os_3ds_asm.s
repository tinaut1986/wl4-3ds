@ The exception entry and the return to the interrupted code (os_3ds.c).
@
@ The kernel enters Os3dsExceptionEntry in user mode on the handler stack, with r0 = the
@ ERRF_ExceptionInfo and r1 = the CpuRegisters of the interrupted code:
@   r0-r12 at 0x00, sp 0x34, lr 0x38, pc 0x3C, cpsr 0x40.
@ The interrupted code may hold live values in any VFP register, so they are kept across the C
@ handler. Then every register is restored and execution goes on at regs->pc (Thumb if the
@ saved state was Thumb or bit 0 of pc is set).

    .arm
    .fpu vfpv2
    .section .text.Os3dsExceptionEntry, "ax", %progbits
    .global Os3dsExceptionEntry
    .type Os3dsExceptionEntry, %function
Os3dsExceptionEntry:
    mov     r4, r1                  @ the interrupted registers, kept across the call
    vmrs    r5, fpscr
    vpush   {d0-d15}
    mov     r6, sp                  @ where the VFP registers went
    bic     sp, sp, #7              @ AAPCS: 8-byte aligned stack at calls
    bl      Os3dsHandleException    @ (r0, r1 as the kernel passed them)
    vldmia  r6, {d0-d15}
    vmsr    fpscr, r5

    ldr     r1, [r4, #0x40]         @ cpsr
    ldr     r2, [r4, #0x3C]         @ pc
    tst     r1, #0x20               @ Thumb state: resume with bit 0 set
    orrne   r2, r2, #1
    ldr     sp, [r4, #0x34]         @ the interrupted sp
    ldr     lr, [r4, #0x38]
    ldr     r3, [r4, #0x00]         @ its r0
    stmdb   sp!, {r2}               @ the target pc, just below the interrupted stack
    stmdb   sp!, {r3}
    msr     APSR_nzcvq, r1          @ the flags last: nothing below changes them
    add     r0, r4, #4
    ldmia   r0, {r1-r12}
    ldmia   sp!, {r0}
    ldmia   sp!, {pc}               @ an interworking load
    .size Os3dsExceptionEntry, . - Os3dsExceptionEntry

@ Patched I/O instructions (os_3ds.c, "Patching"). An instruction that trapped is replaced by
@ a branch, with its condition, to a stub of its own in Os3dsPatchPool:
@     str r0, [sp, #-4]!        @ the code's r0, just below its stack
@     ldr r0, [pc, #0]          @ the site's record (the word after the branch)
@     b   Os3dsPatchCommon
@     .word record
@ Os3dsPatchCommon lays out the interrupted state as the kernel does for an exception
@ (CpuRegisters: r0-r12, sp, lr, pc, cpsr), with the record in place of pc, and calls
@ Os3dsPatchedAccess, which emulates the instruction and sets pc to the one after it. It then
@ resumes as Os3dsExceptionEntry does. No exception, no kernel.

    .section .text.Os3dsPatchCommon, "ax", %progbits
    .global Os3dsPatchCommon
    .type Os3dsPatchCommon, %function
Os3dsPatchCommon:
    sub     sp, sp, #0x44           @ CpuRegisters, under the pushed r0
    str     r0, [sp, #0x3C]         @ pc: the record, for now
    ldr     r0, [sp, #0x44]         @ the code's r0
    stmia   sp, {r0-r12}
    add     r0, sp, #0x48           @ the code's sp
    str     r0, [sp, #0x34]
    str     lr, [sp, #0x38]
    mrs     r0, APSR
    str     r0, [sp, #0x40]
    mov     r4, sp                  @ the registers, kept across the call
    vmrs    r5, fpscr
    vpush   {d0-d7}                 @ caller-saved: the code may hold live values there
    mov     r6, sp
    bic     sp, sp, #7              @ AAPCS: 8-byte aligned stack at calls
    mov     r0, r4
    bl      Os3dsPatchedAccess
    mov     sp, r6
    vpop    {d0-d7}
    vmsr    fpscr, r5

    ldr     r1, [r4, #0x40]         @ cpsr
    ldr     r2, [r4, #0x3C]         @ pc
    ldr     r3, [r4, #0x34]         @ sp
    ldr     lr, [r4, #0x38]
    ldr     r0, [r4, #0x00]
    str     r2, [r3, #-4]           @ the target pc, just below the code's stack
    str     r0, [r3, #-8]           @ and its r0 (both over slots already read)
    msr     APSR_nzcvq, r1
    sub     sp, r3, #8
    add     r0, r4, #4
    ldmia   r0, {r1-r12}
    ldmia   sp!, {r0}
    ldmia   sp!, {pc}               @ an interworking load
    .size Os3dsPatchCommon, . - Os3dsPatchCommon

@ The stubs: 4 words each, all written at start (the code segment is made writable), before
@ any runs. In a section of its own, page-aligned, so no code before it was ever fetched into
@ the instruction cache with these lines.
    .section .text.zz_Os3dsPatchPool, "ax", %progbits
    .balign 4096
    .space  4096
    .global Os3dsPatchPool
Os3dsPatchPool:
    .space  0x20000                 @ OS3DS_PATCH_MAX (8192) stubs of 16 bytes
