    .text

    /*
     * Crypto + core ALU overlap and CV-X-IF latency hiding streams.
     * ABI: a0 = iterations, a1 = input_a, a2 = input_b, a3 = struct measurement *out
     */

    /* --- sha256sig0 + add (1-cycle unit) --- */

    .balign 4
    .global sha_add_dependent
    .type sha_add_dependent, @function
sha_add_dependent:
    csrr a4, mcycle
    csrr a5, minstret
    nop
1:
    sha256sig0 t0, a1
    add        t4, t0, a2
    sha256sig0 t1, a1
    add        t5, t1, a2
    sha256sig0 t2, a1
    add        t6, t2, a2
    sha256sig0 t3, a1
    add        a6, t3, a2
    sha256sig0 t0, a1
    add        t4, t0, a2
    sha256sig0 t1, a1
    add        t5, t1, a2
    sha256sig0 t2, a1
    add        t6, t2, a2
    sha256sig0 t3, a1
    add        a6, t3, a2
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
    .size sha_add_dependent, . - sha_add_dependent

    .balign 4
    .global sha_add_independent
    .type sha_add_independent, @function
sha_add_independent:
    csrr a4, mcycle
    csrr a5, minstret
    nop
1:
    sha256sig0 t0, a1
    add        t4, a1, a2
    sha256sig0 t1, a1
    add        t5, a1, a2
    sha256sig0 t2, a1
    add        t6, a1, a2
    sha256sig0 t3, a1
    add        a6, a1, a2
    sha256sig0 t0, a1
    add        t4, a1, a2
    sha256sig0 t1, a1
    add        t5, a1, a2
    sha256sig0 t2, a1
    add        t6, a1, a2
    sha256sig0 t3, a1
    add        a6, a1, a2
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
    .size sha_add_independent, . - sha_add_independent

    .balign 4
    .global sha_add_grouped
    .type sha_add_grouped, @function
sha_add_grouped:
    csrr a4, mcycle
    csrr a5, minstret
    nop
1:
    sha256sig0 t0, a1
    sha256sig0 t1, a1
    sha256sig0 t2, a1
    sha256sig0 t3, a1
    add        t4, a1, a2
    add        t5, a1, a2
    add        t6, a1, a2
    add        a6, a1, a2
    sha256sig0 t0, a1
    sha256sig0 t1, a1
    sha256sig0 t2, a1
    sha256sig0 t3, a1
    add        t4, a1, a2
    add        t5, a1, a2
    add        t6, a1, a2
    add        a6, a1, a2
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
    .size sha_add_grouped, . - sha_add_grouped

    /* --- aes32esmi + add (2-cycle unit) --- */

    .balign 4
    .global aes_add_dependent
    .type aes_add_dependent, @function
aes_add_dependent:
    csrr a4, mcycle
    csrr a5, minstret
    nop
1:
    aes32esmi t0, a1, a2, 0
    add       t4, t0, a2
    aes32esmi t1, a1, a2, 0
    add       t5, t1, a2
    aes32esmi t2, a1, a2, 0
    add       t6, t2, a2
    aes32esmi t3, a1, a2, 0
    add       a6, t3, a2
    aes32esmi t0, a1, a2, 0
    add       t4, t0, a2
    aes32esmi t1, a1, a2, 0
    add       t5, t1, a2
    aes32esmi t2, a1, a2, 0
    add       t6, t2, a2
    aes32esmi t3, a1, a2, 0
    add       a6, t3, a2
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
    .size aes_add_dependent, . - aes_add_dependent

    .balign 4
    .global aes_add_independent
    .type aes_add_independent, @function
aes_add_independent:
    csrr a4, mcycle
    csrr a5, minstret
    nop
1:
    aes32esmi t0, a1, a2, 0
    add       t4, a1, a2
    aes32esmi t1, a1, a2, 0
    add       t5, a1, a2
    aes32esmi t2, a1, a2, 0
    add       t6, a1, a2
    aes32esmi t3, a1, a2, 0
    add       a6, a1, a2
    aes32esmi t0, a1, a2, 0
    add       t4, a1, a2
    aes32esmi t1, a1, a2, 0
    add       t5, a1, a2
    aes32esmi t2, a1, a2, 0
    add       t6, a1, a2
    aes32esmi t3, a1, a2, 0
    add       a6, a1, a2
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
    .size aes_add_independent, . - aes_add_independent

    .balign 4
    .global aes_add_grouped
    .type aes_add_grouped, @function
aes_add_grouped:
    csrr a4, mcycle
    csrr a5, minstret
    nop
1:
    aes32esmi t0, a1, a2, 0
    aes32esmi t1, a1, a2, 0
    aes32esmi t2, a1, a2, 0
    aes32esmi t3, a1, a2, 0
    add       t4, a1, a2
    add       t5, a1, a2
    add       t6, a1, a2
    add       a6, a1, a2
    aes32esmi t0, a1, a2, 0
    aes32esmi t1, a1, a2, 0
    aes32esmi t2, a1, a2, 0
    aes32esmi t3, a1, a2, 0
    add       t4, a1, a2
    add       t5, a1, a2
    add       t6, a1, a2
    add       a6, a1, a2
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
    .size aes_add_grouped, . - aes_add_grouped

    .balign 4
    .global aes_add_feedback
    .type aes_add_feedback, @function
aes_add_feedback:
    csrr a4, mcycle
    csrr a5, minstret
    nop
1:
    aes32esmi t0, a1, a2, 0
    add       a1, t0, a2
    aes32esmi t0, a1, a2, 0
    add       a1, t0, a2
    aes32esmi t0, a1, a2, 0
    add       a1, t0, a2
    aes32esmi t0, a1, a2, 0
    add       a1, t0, a2
    aes32esmi t0, a1, a2, 0
    add       a1, t0, a2
    aes32esmi t0, a1, a2, 0
    add       a1, t0, a2
    aes32esmi t0, a1, a2, 0
    add       a1, t0, a2
    aes32esmi t0, a1, a2, 0
    add       a1, t0, a2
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
    .size aes_add_feedback, . - aes_add_feedback

    /* --- Latency-hiding spacing sweep: 2, 3, 4 independent adds per aes32esmi --- */

    .balign 4
    .global aes_gap2_add
    .type aes_gap2_add, @function
aes_gap2_add:
    csrr a4, mcycle
    csrr a5, minstret
    nop
1:
    aes32esmi t0, a1, a2, 0
    add       t4, a1, a2
    add       t5, a1, a2
    aes32esmi t1, a1, a2, 0
    add       t6, a1, a2
    add       a6, a1, a2
    aes32esmi t2, a1, a2, 0
    add       t4, a1, a2
    add       t5, a1, a2
    aes32esmi t3, a1, a2, 0
    add       t6, a1, a2
    add       a6, a1, a2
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
    .size aes_gap2_add, . - aes_gap2_add

    .balign 4
    .global aes_gap3_add
    .type aes_gap3_add, @function
aes_gap3_add:
    csrr a4, mcycle
    csrr a5, minstret
    nop
1:
    aes32esmi t0, a1, a2, 0
    add       t4, a1, a2
    add       t5, a1, a2
    add       t6, a1, a2
    aes32esmi t1, a1, a2, 0
    add       a6, a1, a2
    add       t4, a1, a2
    add       t5, a1, a2
    aes32esmi t2, a1, a2, 0
    add       t6, a1, a2
    add       a6, a1, a2
    add       t4, a1, a2
    aes32esmi t3, a1, a2, 0
    add       t5, a1, a2
    add       t6, a1, a2
    add       a6, a1, a2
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
    .size aes_gap3_add, . - aes_gap3_add

    .balign 4
    .global aes_gap4_add
    .type aes_gap4_add, @function
aes_gap4_add:
    csrr a4, mcycle
    csrr a5, minstret
    nop
1:
    aes32esmi t0, a1, a2, 0
    add       t4, a1, a2
    add       t5, a1, a2
    add       t6, a1, a2
    add       a6, a1, a2
    aes32esmi t1, a1, a2, 0
    add       t4, a1, a2
    add       t5, a1, a2
    add       t6, a1, a2
    add       a6, a1, a2
    aes32esmi t2, a1, a2, 0
    add       t4, a1, a2
    add       t5, a1, a2
    add       t6, a1, a2
    add       a6, a1, a2
    aes32esmi t3, a1, a2, 0
    add       t4, a1, a2
    add       t5, a1, a2
    add       t6, a1, a2
    add       a6, a1, a2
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
    .size aes_gap4_add, . - aes_gap4_add
