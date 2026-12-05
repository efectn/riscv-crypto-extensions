    .text

    /*
     * Core ALU reference streams (no coprocessor instructions).
     * ABI: a0 = iterations, a1 = input_a, a2 = input_b, a3 = struct measurement *out
     *   out[0] = cycles, out[1] = instructions, out[2..9] = results[0..7]
     */

    .balign 4
    .global xor_chained
    .type xor_chained, @function
xor_chained:
    csrr a4, mcycle
    csrr a5, minstret
    nop
1:
    xor a1, a1, a2
    xor a1, a1, a2
    xor a1, a1, a2
    xor a1, a1, a2
    xor a1, a1, a2
    xor a1, a1, a2
    xor a1, a1, a2
    xor a1, a1, a2
    xor a1, a1, a2
    xor a1, a1, a2
    xor a1, a1, a2
    xor a1, a1, a2
    xor a1, a1, a2
    xor a1, a1, a2
    xor a1, a1, a2
    xor a1, a1, a2
    addi a0, a0, -1
    bnez a0, 1b
    csrr a0, minstret
    csrr a7, mcycle
    sub a7, a7, a4
    sub a0, a0, a5
    sw a7, 0(a3)
    sw a0, 4(a3)
    sw a1, 8(a3)
    ret
    .size xor_chained, . - xor_chained

    .balign 4
    .global xor_independent
    .type xor_independent, @function
xor_independent:
    csrr a4, mcycle
    csrr a5, minstret
    nop
1:
    xor t0, a1, a2
    xor t1, a1, a2
    xor t2, a1, a2
    xor t3, a1, a2
    xor t4, a1, a2
    xor t5, a1, a2
    xor t6, a1, a2
    xor a6, a1, a2
    xor t0, a1, a2
    xor t1, a1, a2
    xor t2, a1, a2
    xor t3, a1, a2
    xor t4, a1, a2
    xor t5, a1, a2
    xor t6, a1, a2
    xor a6, a1, a2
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
    sw a6, 36(a3)
    ret
    .size xor_independent, . - xor_independent
