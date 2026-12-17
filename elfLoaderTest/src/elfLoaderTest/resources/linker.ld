/*
 *
 * SOS Source Code
 * __________________
 *
 *  [2009] - [2016] Samuel Steven Truscott
 *  All Rights Reserved.
 */
ENTRY (main)

SECTIONS{

    . = 0x10000000; /* outside the kernel's identity mapped RAM */

    /* code and read only data share the read + execute pages */
    .text ALIGN (0x1000) : {
        *(.text)
        *(.api)
    }

    /* read only data */
    .rodata : {
        *(.rodata)
        *(.rodata*)
        *(.eh_frame)
        *(.eh_frame_hdr)
    }

    /* the writable sections start on a new page so no page is both writable and executable */

    /* Small Block Started by Symbol */
    .sbss ALIGN (0x1000) : {
        *(.sbss)
    }

    /* static data */
    .sdata : {
        *(.sdata)
    }

    /* data */
    .data : {
        *(.data.*)
        *(.got .got.plt)
        *(.got2)
        *(.fixup)
    }

    /* Block Started by Symbol */
    .bss : {
        *(COMMON)
        *(.bss)
    }
}
