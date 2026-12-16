/* common/nrf52840/nrf52840.ld — nRF52840 (Cortex-M4F, 64 MHz), bare metal.
 *
 * Code and constants in flash (1 MB at 0x0, read through the NVMC
 * instruction cache), data and stack in RAM (256 KB at 0x20000000).
 * No bootloader or SoftDevice: the vector table sits at 0x0, so an image
 * written to the start of flash (e.g. the .hex) runs after reset.
 * The stack grows down from the top of RAM to the end of .bss
 * (hal_get_stack_size); the heap (unused by CTIDH) grows up from `end`.
 */
OUTPUT_FORMAT("elf32-littlearm")
OUTPUT_ARCH(arm)
ENTRY(Reset_Handler)

MEMORY {
    flash (rx)  : ORIGIN = 0x00000000, LENGTH = 1024K
    ram   (rwx) : ORIGIN = 0x20000000, LENGTH = 256K
}

STACK_SIZE = 0x8000;    /* minimum checked at link time; CTIDH uses up to ~195 KB */

SECTIONS
{
    .isr_vector : {
        KEEP(*(.isr_vector))
    } > flash

    .text : {
        . = ALIGN(4);
        *(.text .text.*)
        *(.rodata .rodata.*)
        KEEP(*(.init))
        KEEP(*(.fini))
        . = ALIGN(4);
    } > flash

    .ARM.extab : { *(.ARM.extab* .gnu.linkonce.armextab.*) } > flash
    .ARM.exidx : {
        __exidx_start = .;
        *(.ARM.exidx* .gnu.linkonce.armexidx.*)
        __exidx_end = .;
    } > flash

    .preinit_array : {
        PROVIDE(__preinit_array_start = .);
        KEEP(*(.preinit_array))
        PROVIDE(__preinit_array_end = .);
    } > flash
    .init_array : {
        PROVIDE(__init_array_start = .);
        KEEP(*(SORT_BY_INIT_PRIORITY(.init_array.*)))
        KEEP(*(.init_array))
        PROVIDE(__init_array_end = .);
    } > flash
    .fini_array : {
        PROVIDE(__fini_array_start = .);
        KEEP(*(SORT_BY_INIT_PRIORITY(.fini_array.*)))
        KEEP(*(.fini_array))
        PROVIDE(__fini_array_end = .);
    } > flash

    __etext = ALIGN(4);

    .data : AT(__etext) {
        . = ALIGN(4);
        __data_start__ = .;
        *(.data .data.*)
        . = ALIGN(4);
        __data_end__ = .;
    } > ram

    .bss (NOLOAD) : {
        . = ALIGN(4);
        __bss_start__ = .;
        *(.bss .bss.*)
        *(COMMON)
        . = ALIGN(4);
        __bss_end__ = .;
    } > ram

    . = ALIGN(16);
    __end__ = .;
    PROVIDE(end = .);

    __stack_top = ORIGIN(ram) + LENGTH(ram);

    ASSERT(__bss_end__ + STACK_SIZE <= __stack_top,
           "Not enough RAM: .data + .bss leave less than STACK_SIZE for the stack")
}
