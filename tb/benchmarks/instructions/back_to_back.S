    .text

    /*
     * Back-to-back coprocessor streams: chained (RAW) vs independent.
     * Representatives:
     *   1-cycle units: sha256sig0 (nist_hash_unit), rol (bitmap_unit)
     *   2-cycle units: aes32esmi (aes_crypto_unit), clmul (clmul_unit)
     *
     * ABI: a0 = iterations, a1 = input_a, a2 = input_b, a3 = struct measurement *out
     */

    /* --- sha256sig0 (1-cycle unit) --- */

    .balign 4
    .global sha256sig0_chained
    .type sha256sig0_chained, @function
sha256sig0_chained:
    csrr a4, mcycle
    csrr a5, minstret
    nop
1:
    sha256sig0 a1, a1
    sha256sig0 a1, a1
    sha256sig0 a1, a1
    sha256sig0 a1, a1
    sha256sig0 a1, a1
    sha256sig0 a1, a1
    sha256sig0 a1, a1
    sha256sig0 a1, a1
    sha256sig0 a1, a1
    sha256sig0 a1, a1
    sha256sig0 a1, a1
    sha256sig0 a1, a1
    sha256sig0 a1, a1
    sha256sig0 a1, a1
    sha256sig0 a1, a1
    sha256sig0 a1, a1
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
    .size sha256sig0_chained, . - sha256sig0_chained

    .balign 4
    .global sha256sig0_independent
    .type sha256sig0_independent, @function
sha256sig0_independent:
    csrr a4, mcycle
    csrr a5, minstret
    nop
1:
    sha256sig0 t0, a1
    sha256sig0 t1, a1
    sha256sig0 t2, a1
    sha256sig0 t3, a1
    sha256sig0 t4, a1
    sha256sig0 t5, a1
    sha256sig0 t6, a1
    sha256sig0 a6, a1
    sha256sig0 t0, a1
    sha256sig0 t1, a1
    sha256sig0 t2, a1
    sha256sig0 t3, a1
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
    .size sha256sig0_independent, . - sha256sig0_independent

    /* --- rol (1-cycle unit) --- */

    .balign 4
    .global rol_chained
    .type rol_chained, @function
rol_chained:
    csrr a4, mcycle
    csrr a5, minstret
    nop
1:
    rol a1, a1, a2
    rol a1, a1, a2
    rol a1, a1, a2
    rol a1, a1, a2
    rol a1, a1, a2
    rol a1, a1, a2
    rol a1, a1, a2
    rol a1, a1, a2
    rol a1, a1, a2
    rol a1, a1, a2
    rol a1, a1, a2
    rol a1, a1, a2
    rol a1, a1, a2
    rol a1, a1, a2
    rol a1, a1, a2
    rol a1, a1, a2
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
    .size rol_chained, . - rol_chained

    .balign 4
    .global rol_independent
    .type rol_independent, @function
rol_independent:
    csrr a4, mcycle
    csrr a5, minstret
    nop
1:
    rol t0, a1, a2
    rol t1, a1, a2
    rol t2, a1, a2
    rol t3, a1, a2
    rol t4, a1, a2
    rol t5, a1, a2
    rol t6, a1, a2
    rol a6, a1, a2
    rol t0, a1, a2
    rol t1, a1, a2
    rol t2, a1, a2
    rol t3, a1, a2
    rol t4, a1, a2
    rol t5, a1, a2
    rol t6, a1, a2
    rol a6, a1, a2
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
    .size rol_independent, . - rol_independent

    /* --- aes32esmi (2-cycle unit) --- */

    .balign 4
    .global aes32esmi_chained
    .type aes32esmi_chained, @function
aes32esmi_chained:
    csrr a4, mcycle
    csrr a5, minstret
    nop
1:
    aes32esmi a1, a1, a2, 0
    aes32esmi a1, a1, a2, 1
    aes32esmi a1, a1, a2, 2
    aes32esmi a1, a1, a2, 3
    aes32esmi a1, a1, a2, 0
    aes32esmi a1, a1, a2, 1
    aes32esmi a1, a1, a2, 2
    aes32esmi a1, a1, a2, 3
    aes32esmi a1, a1, a2, 0
    aes32esmi a1, a1, a2, 1
    aes32esmi a1, a1, a2, 2
    aes32esmi a1, a1, a2, 3
    aes32esmi a1, a1, a2, 0
    aes32esmi a1, a1, a2, 1
    aes32esmi a1, a1, a2, 2
    aes32esmi a1, a1, a2, 3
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
    .size aes32esmi_chained, . - aes32esmi_chained

    .balign 4
    .global aes32esmi_independent
    .type aes32esmi_independent, @function
aes32esmi_independent:
    csrr a4, mcycle
    csrr a5, minstret
    nop
1:
    aes32esmi t0, a1, a2, 0
    aes32esmi t1, a1, a2, 1
    aes32esmi t2, a1, a2, 2
    aes32esmi t3, a1, a2, 3
    aes32esmi t4, a1, a2, 0
    aes32esmi t5, a1, a2, 1
    aes32esmi t6, a1, a2, 2
    aes32esmi a6, a1, a2, 3
    aes32esmi t0, a1, a2, 0
    aes32esmi t1, a1, a2, 1
    aes32esmi t2, a1, a2, 2
    aes32esmi t3, a1, a2, 3
    aes32esmi t4, a1, a2, 0
    aes32esmi t5, a1, a2, 1
    aes32esmi t6, a1, a2, 2
    aes32esmi a6, a1, a2, 3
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
    .size aes32esmi_independent, . - aes32esmi_independent

    /* --- clmul (2-cycle unit) --- */

    .balign 4
    .global clmul_chained
    .type clmul_chained, @function
clmul_chained:
    csrr a4, mcycle
    csrr a5, minstret
    nop
1:
    clmul a1, a1, a2
    clmul a1, a1, a2
    clmul a1, a1, a2
    clmul a1, a1, a2
    clmul a1, a1, a2
    clmul a1, a1, a2
    clmul a1, a1, a2
    clmul a1, a1, a2
    clmul a1, a1, a2
    clmul a1, a1, a2
    clmul a1, a1, a2
    clmul a1, a1, a2
    clmul a1, a1, a2
    clmul a1, a1, a2
    clmul a1, a1, a2
    clmul a1, a1, a2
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
    .size clmul_chained, . - clmul_chained

    .balign 4
    .global clmul_independent
    .type clmul_independent, @function
clmul_independent:
    csrr a4, mcycle
    csrr a5, minstret
    nop
1:
    clmul t0, a1, a2
    clmul t1, a1, a2
    clmul t2, a1, a2
    clmul t3, a1, a2
    clmul t4, a1, a2
    clmul t5, a1, a2
    clmul t6, a1, a2
    clmul a6, a1, a2
    clmul t0, a1, a2
    clmul t1, a1, a2
    clmul t2, a1, a2
    clmul t3, a1, a2
    clmul t4, a1, a2
    clmul t5, a1, a2
    clmul t6, a1, a2
    clmul a6, a1, a2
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
    .size clmul_independent, . - clmul_independent
