OUTPUT_FORMAT("elf32-littlemips")
ENTRY(_start)

MEMORY {
    ram : ORIGIN = 0x80010000, LENGTH = 0x001f0000
}

SECTIONS {
    . = 0x80010000;
    .text : {
        *(.text.start)
        *(.text .text.*)
    } > ram
    .rodata : {
        *(.rodata .rodata.* .rdata .rdata.*)
    } > ram
    .init_array : {
        . = ALIGN(4);
        __init_array_start = .;
        KEEP(*(SORT_BY_INIT_PRIORITY(.init_array.*) .init_array))
        __init_array_end = .;
    } > ram
    .data : {
        *(.data .data.*)
        . = ALIGN(4);
        __global_pointer$ = . + 0x8000;
        *(.sdata .sdata.*)
    } > ram
    . = ALIGN(4);
    __bss_start = .;
    .bss : {
        *(.sbss .sbss.*)
        *(.bss .bss.*)
        *(COMMON)
    } > ram
    . = ALIGN(4);
    __bss_end = .;
    /DISCARD/ : { *(.MIPS.abiflags) *(.reginfo) *(.gnu.attributes) *(.comment) *(.pdr) *(.mdebug*) }
}
