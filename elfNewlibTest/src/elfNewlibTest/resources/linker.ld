/*
 *
 * SOS Source Code
 * __________________
 *
 *  [2009] - [2016] Samuel Steven Truscott
 *  All Rights Reserved.
 */
ENTRY (_start)

SECTIONS{

    . = 0x10000000; /* outside the kernel's identity mapped RAM */

    /* code */
    .text : {
        *(.text*)
        *(.api)
    }

    /* read only data */
    .rodata : {
        *(.rodata*)
        *(.eh_frame)
    }

    .ARM.exidx : {
        *(.ARM.exidx*)
    }

    /* the writable sections start on a new page so no page is both writable and executable */
    .data ALIGN (0x1000) : {
        *(.data*)
        *(.got*)
    }

    /* Block Started by Symbol (crt0 references its bounds) */
    .bss : {
        __bss_start__ = .;
        *(.bss*)
        *(COMMON)
        __bss_end__ = .;
    }
}
