/*
 * NXBOX fiber context switch for AArch64 (AAPCS64).
 *
 * void nxbox_fiber_context_switch(FiberContext* from, FiberContext* to,
 *                                 void* data);
 *
 * Saves the callee-saved state of the running fiber into |from|, restores
 * |to|, and branches to its resume PC with x0 = data. A never-started fiber
 * has its PC set to the entry trampoline and receives the switcher in x0.
 *
 * FiberContext layout (must match fiber_horizon.cc):
 *   +0x00 x19,x20   +0x10 x21,x22   +0x20 x23,x24   +0x30 x25,x26
 *   +0x40 x27,x28   +0x50 x29,x30   +0x60 d8,d9     +0x70 d10,d11
 *   +0x80 d12,d13   +0x90 d14,d15   +0xA0 sp
 *
 * x18 is platform-reserved and never modified here. FPCR/FPSR are not saved;
 * Edge's POSIX fiber implementation does not save them either, and the A64
 * backend owns FPCR around guest/host transitions.
 */

    .text
    .p2align 2
    .global nxbox_fiber_context_switch
    .type nxbox_fiber_context_switch, %function
nxbox_fiber_context_switch:
    stp x19, x20, [x0, #0x00]
    stp x21, x22, [x0, #0x10]
    stp x23, x24, [x0, #0x20]
    stp x25, x26, [x0, #0x30]
    stp x27, x28, [x0, #0x40]
    stp x29, x30, [x0, #0x50]
    stp d8,  d9,  [x0, #0x60]
    stp d10, d11, [x0, #0x70]
    stp d12, d13, [x0, #0x80]
    stp d14, d15, [x0, #0x90]
    mov x9, sp
    str x9, [x0, #0xA0]

    ldp x19, x20, [x1, #0x00]
    ldp x21, x22, [x1, #0x10]
    ldp x23, x24, [x1, #0x20]
    ldp x25, x26, [x1, #0x30]
    ldp x27, x28, [x1, #0x40]
    ldp x29, x30, [x1, #0x50]
    ldp d8,  d9,  [x1, #0x60]
    ldp d10, d11, [x1, #0x70]
    ldp d12, d13, [x1, #0x80]
    ldp d14, d15, [x1, #0x90]
    ldr x9, [x1, #0xA0]
    mov sp, x9

    /* x0 carries the switcher to a newly started fiber. */
    mov x0, x2
    br x30
    .size nxbox_fiber_context_switch, .-nxbox_fiber_context_switch
