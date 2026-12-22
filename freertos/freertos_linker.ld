OUTPUT_ARCH("riscv")
ENTRY(_start)

MEMORY
{
    RAM (rwx) : ORIGIN = 0x80000000, LENGTH = 64M
}

PHDRS
{
    text PT_LOAD FLAGS(5); /* R | X */
    data PT_LOAD FLAGS(6); /* R | W */
}

SECTIONS
{
    . = 0x80000000;

    .text : {
        *(.text.init)
        *(.text .text.*)
    } > RAM :text

    .rodata : ALIGN(16) {
        *(.rodata .rodata.*)
        *(.srodata .srodata.*)
    } > RAM :text

    . = ALIGN(4096);

    .data : ALIGN(16) {
        *(.data .data.*)
        *(.sdata .sdata.*)
    } > RAM :data

    /* Spike HTIF communication symbols */
    .tohost : ALIGN(64) {
        *(.tohost)
    } > RAM :data

    .bss (NOLOAD) : ALIGN(16) {
        __bss_start = .;
        *(.sbss .sbss.*)
        *(.bss .bss.*)
        *(COMMON)
        . = ALIGN(16);
        __bss_end = .;
    } > RAM :data

    /* Boot & FreeRTOS ISR Stack (16 KiB, 16-byte aligned top) */
    . = ALIGN(4096);
    __stack_bottom = .;
    . += 16384;
    . = ALIGN(16);
    __stack_top = .;
    __freertos_irq_stack_top = .;
}
