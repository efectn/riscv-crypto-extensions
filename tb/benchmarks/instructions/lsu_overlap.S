    .data
    .balign 4
lsu_input:
    .word 0x89abcdef
    .word 0x89abcdef
    .word 0x89abcdef
    .word 0x89abcdef

    .bss
    .balign 4
lsu_store:
    .space 16

    .text

    /*
     * LSU (lw/sw) overlap with CV-X-IF.
     * Exercises load-use into XIF, XIF result into store, and LSU/XIF WB contention.
     * ABI: a0 = iterations, a1 = input_a, a2 = input_b, a3 = struct measurement *out
     */

    /* lw -> aes32esmi (load-use dependency into XIF issue) */
    .balign 4
    .global lw_aes_dependent
    .type lw_aes_dependent, @function
lw_aes_dependent:
    la a6, lsu_input
    csrr a4, mcycle
    csrr a5, minstret
    nop
1:
    lw        t4, 0(a6)
    aes32esmi t0, t4, a2, 0
    lw        t5, 4(a6)
    aes32esmi t1, t5, a2, 0
    lw        t6, 8(a6)
    aes32esmi t2, t6, a2, 0
    lw        t4, 12(a6)
    aes32esmi t3, t4, a2, 0
    lw        t5, 0(a6)
    aes32esmi t0, t5, a2, 0
    lw        t6, 4(a6)
    aes32esmi t1, t6, a2, 0
    lw        t4, 8(a6)
    aes32esmi t2, t4, a2, 0
    lw        t5, 12(a6)
    aes32esmi t3, t5, a2, 0
    addi a0, a0, -1
    bnez a0, 1b
    csrr a0, minstret
    csrr a7, mcycle
    sub a7, a7, a4
    sub a0, a0, a5
    sw a7, 0(a3)
    sw a0, 4(a3)
    sw t0, 8(a3)
    sw t1, 12(a3)
    sw t2, 16(a3)
    sw t3, 20(a3)
    ret
    .size lw_aes_dependent, . - lw_aes_dependent

    /* aes32esmi -> sw (XIF result consumed immediately by store) */
    .balign 4
    .global aes_sw_dependent
    .type aes_sw_dependent, @function
aes_sw_dependent:
    la a6, lsu_store
    csrr a4, mcycle
    csrr a5, minstret
    nop
1:
    aes32esmi t0, a1, a2, 0
    sw        t0, 0(a6)
    aes32esmi t1, a1, a2, 0
    sw        t1, 4(a6)
    aes32esmi t2, a1, a2, 0
    sw        t2, 8(a6)
    aes32esmi t3, a1, a2, 0
    sw        t3, 12(a6)
    aes32esmi t0, a1, a2, 0
    sw        t0, 0(a6)
    aes32esmi t1, a1, a2, 0
    sw        t1, 4(a6)
    aes32esmi t2, a1, a2, 0
    sw        t2, 8(a6)
    aes32esmi t3, a1, a2, 0
    sw        t3, 12(a6)
    addi a0, a0, -1
    bnez a0, 1b
    csrr a0, minstret
    csrr a7, mcycle
    sub a7, a7, a4
    sub a0, a0, a5
    sw a7, 0(a3)
    sw a0, 4(a3)
    lw t4, 0(a6)
    lw t5, 4(a6)
    lw t6, 8(a6)
    lw a6, 12(a6)
    sw t4, 8(a3)
    sw t5, 12(a3)
    sw t6, 16(a3)
    sw a6, 20(a3)
    ret
    .size aes_sw_dependent, . - aes_sw_dependent

    /* aes32esmi + independent lw (LSU/XIF concurrency & WB contention) */
    .balign 4
    .global aes_lw_independent
    .type aes_lw_independent, @function
aes_lw_independent:
    la a6, lsu_input
    csrr a4, mcycle
    csrr a5, minstret
    nop
1:
    aes32esmi t0, a1, a2, 0
    lw        t4, 0(a6)
    aes32esmi t1, a1, a2, 0
    lw        t5, 4(a6)
    aes32esmi t2, a1, a2, 0
    lw        t6, 8(a6)
    aes32esmi t3, a1, a2, 0
    lw        t4, 12(a6)
    aes32esmi t0, a1, a2, 0
    lw        t5, 0(a6)
    aes32esmi t1, a1, a2, 0
    lw        t6, 4(a6)
    aes32esmi t2, a1, a2, 0
    lw        t4, 8(a6)
    aes32esmi t3, a1, a2, 0
    lw        t5, 12(a6)
    addi a0, a0, -1
    bnez a0, 1b
    csrr a0, minstret
    csrr a7, mcycle
    sub a7, a7, a4
    sub a0, a0, a5
    sw a7, 0(a3)
    sw a0, 4(a3)
    sw t0, 8(a3)
    sw t1, 12(a3)
    sw t2, 16(a3)
    sw t3, 20(a3)
    sw t4, 24(a3)
    sw t5, 28(a3)
    sw t6, 32(a3)
    ret
    .size aes_lw_independent, . - aes_lw_independent
