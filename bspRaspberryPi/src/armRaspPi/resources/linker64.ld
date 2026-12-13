/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */

/* The AArch64 Raspberry Pi layout: the firmware loads kernel8.img at 0x80000 and starts it there. The sections are in the same order as linker.ld. */
ENTRY (kernel_start)

__BOOT_STACK_SIZE = 0x2000;

MEMORY
{
	RAM : ORIGIN = 0x00080000, LENGTH = 0x3FF80000 /* the 1GB of a Pi 3, less the 512KB below the kernel */
}

SECTIONS{

    . = 0x80000;
    __kernel_start = .;
    .entry : {
    	*(.entry)
    } > RAM

    /* the stack pointer must be 16 byte aligned */
    .boots ALIGN (16) (NOLOAD) : {
        __boots = .;
        . += __BOOT_STACK_SIZE;
        __bootse = .;
    } > RAM

    /* the exception vectors get their own page in stage 4 */

    /* the boot code zeroes this a pair of words at a time, so both ends are 16 byte aligned */
    .bss ALIGN (0x1000) : {
        _bss_start = .;
        *(.bss .bss.*)
        *(COMMON)
        . = ALIGN(16);
        _bss_end = .;
    } > RAM

    .rodata ALIGN (0x1000) : {
        *(.rodata .rodata.*)
        *(.eh_frame)
        *(.eh_frame_hdr)
    } > RAM

    .sbss ALIGN (0x1000) : {
        *(.sbss)
    } > RAM

    .sdata ALIGN (0x1000) : {
        *(.sdata)
    } > RAM

    .data ALIGN (0x1000) : {
        *(.data .data.*)
        *(.got .got.plt)
        . = ALIGN(0x1000);
        __data_end = .;
    } > RAM

    .api ALIGN (0x1000) : {
        __api = .;
        *(.api)
        . = ALIGN(0x1000);
        __api_end = .;
    } > RAM

    /* last, so the application table can follow it at __text_end */
    .text ALIGN (0x1000) : {
        __text = .;
        *(.boot)
        *(.vector_code)
        . = ALIGN(4);
        *(.text .text.*)
        __text_end = .;
    } > RAM

    end_of_the_world = .;
    .memory_pool ALIGN (0x1000) (NOLOAD) : {
        end_of_the_world_aligned = .;
    } > RAM
}
