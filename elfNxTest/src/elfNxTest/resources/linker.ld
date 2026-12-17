/*
 * Code and read only data in one read + execute segment, anything writable in
 * its own segment on a new page, so no page is both writable and executable.
 */
ENTRY (main)

SECTIONS{

    . = 0x10000000; /* outside the kernel's identity mapped RAM */

    .text : {
        *(.text)
        *(.api)
        *(.rodata*)
    }

    .data ALIGN (0x1000) : {
        *(.data*)
        *(.got .got.plt)
        *(.bss*)
        *(COMMON)
    }
}
