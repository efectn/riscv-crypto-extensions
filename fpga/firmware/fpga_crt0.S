    .section .vectors, "ax", @progbits
    .balign 4
    j _trap

    .section .text.start, "ax", @progbits
    .globl _start
    .type _start, @function
_start:
    .option push
    .option norelax
    la gp, __global_pointer$
    .option pop
    la sp, __stack_top

    // Restore initialized .data from DINIT (LMA) -> DMEM (VMA) on every boot/re-run
    la t0, __data_load_start
    la t1, __data_start
    la t2, __data_end
1:
    bgeu t1, t2, 2f
    lw t3, 0(t0)
    sw t3, 0(t1)
    addi t0, t0, 4
    addi t1, t1, 4
    j 1b

2:
    // Clear .bss
    la t0, __bss_start
    la t1, __bss_end
3:
    bgeu t0, t1, 4f
    sw zero, 0(t0)
    addi t0, t0, 4
    j 3b

4:
    call main

    // Forward return value to SYS_EXIT (hardware drains UART TX & returns to bootloader)
    li t0, 0x10000000
    sw a0, 0(t0)
5:
    j 5b
    .size _start, . - _start

    .type _trap, @function
_trap:
    li t0, 0x10000000
    li t1, 100
    sw t1, 0(t0)
6:
    j 6b
    .size _trap, . - _trap
