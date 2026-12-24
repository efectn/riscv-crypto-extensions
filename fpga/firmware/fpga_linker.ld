OUTPUT_ARCH(riscv)
ENTRY(_start)

MEMORY
{
    IMEM  (rx)  : ORIGIN = 0x00000000, LENGTH = 16K
    DMEM  (rwx) : ORIGIN = 0x20000000, LENGTH = 14K
    DINIT (r)   : ORIGIN = 0x20003800, LENGTH = 2K
}

SECTIONS
{
    .vectors 0x00000000 : {
        KEEP(*(.vectors))
    } > IMEM

    .text 0x00000100 : {
        KEEP(*(.text.start))
        *(.text .text.*)
    } > IMEM

    .rodata : {
        . = ALIGN(4);
        *(.rodata .rodata.* .srodata .srodata.*)
        . = ALIGN(4);
    } > DMEM

    .data : {
        . = ALIGN(4);
        __data_start = .;
        __global_pointer$ = . + 0x800;
        *(.sdata .sdata.* .data .data.*)
        . = ALIGN(4);
        __data_end = .;
    } > DMEM AT> DINIT

    __data_load_start = LOADADDR(.data);

    .bss (NOLOAD) : {
        . = ALIGN(4);
        __bss_start = .;
        *(.sbss .sbss.* .bss .bss.* COMMON)
        . = ALIGN(4);
        __bss_end = .;
    } > DMEM

    __stack_top    = (ORIGIN(DMEM) + LENGTH(DMEM)) & ~15;
    __stack_bottom = __stack_top - 2048;

    ASSERT(__bss_end <= __stack_bottom, "Program overlaps the 2 KiB stack in DMEM")
    /DISCARD/ : { *(.comment .eh_frame .eh_frame.*) }
}
