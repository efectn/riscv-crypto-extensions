    .text

    /*
     * Multi-unit streams: grouped vs interleaved across distinct functional units.
     * Useful for observing parallel dispatch / multi-outstanding controller gains.
     * ABI: a0 = iterations, a1 = input_a, a2 = input_b, a3 = struct measurement *out
     */

    .balign 4
    .global aes_clmul_grouped
    .type aes_clmul_grouped, @function
aes_clmul_grouped:
    csrr a4, mcycle
    csrr a5, minstret
    nop
1:
    aes32esmi t0, a1, a2, 0
    aes32esmi t1, a1, a2, 0
    aes32esmi t2, a1, a2, 0
    aes32esmi t3, a1, a2, 0
    clmul     t4, a1, a2
    clmul     t5, a1, a2
    clmul     t6, a1, a2
    clmul     a6, a1, a2
    aes32esmi t0, a1, a2, 0
    aes32esmi t1, a1, a2, 0
    aes32esmi t2, a1, a2, 0
    aes32esmi t3, a1, a2, 0
    clmul     t4, a1, a2
    clmul     t5, a1, a2
    clmul     t6, a1, a2
    clmul     a6, a1, a2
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
    .size aes_clmul_grouped, . - aes_clmul_grouped

    .balign 4
    .global aes_clmul_interleaved
    .type aes_clmul_interleaved, @function
aes_clmul_interleaved:
    csrr a4, mcycle
    csrr a5, minstret
    nop
1:
    aes32esmi t0, a1, a2, 0
    clmul     t4, a1, a2
    aes32esmi t1, a1, a2, 0
    clmul     t5, a1, a2
    aes32esmi t2, a1, a2, 0
    clmul     t6, a1, a2
    aes32esmi t3, a1, a2, 0
    clmul     a6, a1, a2
    aes32esmi t0, a1, a2, 0
    clmul     t4, a1, a2
    aes32esmi t1, a1, a2, 0
    clmul     t5, a1, a2
    aes32esmi t2, a1, a2, 0
    clmul     t6, a1, a2
    aes32esmi t3, a1, a2, 0
    clmul     a6, a1, a2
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
    .size aes_clmul_interleaved, . - aes_clmul_interleaved

    .balign 4
    .global aes_sha_grouped
    .type aes_sha_grouped, @function
aes_sha_grouped:
    csrr a4, mcycle
    csrr a5, minstret
    nop
1:
    aes32esmi  t0, a1, a2, 0
    aes32esmi  t1, a1, a2, 0
    aes32esmi  t2, a1, a2, 0
    aes32esmi  t3, a1, a2, 0
    sha256sig0 t4, a1
    sha256sig0 t5, a1
    sha256sig0 t6, a1
    sha256sig0 a6, a1
    aes32esmi  t0, a1, a2, 0
    aes32esmi  t1, a1, a2, 0
    aes32esmi  t2, a1, a2, 0
    aes32esmi  t3, a1, a2, 0
    sha256sig0 t4, a1
    sha256sig0 t5, a1
    sha256sig0 t6, a1
    sha256sig0 a6, a1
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
    .size aes_sha_grouped, . - aes_sha_grouped

    .balign 4
    .global aes_sha_interleaved
    .type aes_sha_interleaved, @function
aes_sha_interleaved:
    csrr a4, mcycle
    csrr a5, minstret
    nop
1:
    aes32esmi  t0, a1, a2, 0
    sha256sig0 t4, a1
    aes32esmi  t1, a1, a2, 0
    sha256sig0 t5, a1
    aes32esmi  t2, a1, a2, 0
    sha256sig0 t6, a1
    aes32esmi  t3, a1, a2, 0
    sha256sig0 a6, a1
    aes32esmi  t0, a1, a2, 0
    sha256sig0 t4, a1
    aes32esmi  t1, a1, a2, 0
    sha256sig0 t5, a1
    aes32esmi  t2, a1, a2, 0
    sha256sig0 t6, a1
    aes32esmi  t3, a1, a2, 0
    sha256sig0 a6, a1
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
    .size aes_sha_interleaved, . - aes_sha_interleaved
