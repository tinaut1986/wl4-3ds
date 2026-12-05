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
