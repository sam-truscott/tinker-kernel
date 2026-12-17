/*
 * The data segment starts straight after the code, in the code's last page, so
 * that page must be mapped with the permissions of both segments.
 */
ENTRY (main)

PHDRS
{
    code PT_LOAD FLAGS (5); /* read + execute */
    data PT_LOAD FLAGS (6); /* read + write */
}

SECTIONS{

    . = 0x10000000; /* outside the kernel's identity mapped RAM */

    .text : {
        *(.text)
        *(.api)
        *(.rodata*)
    } :code

    .data : {
        *(.data*)
        *(.got .got.plt)
        *(.bss*)
        *(COMMON)
    } :data

    ASSERT((ADDR(.data) & 0xfff) != 0, "the data must start inside the code's last page for this test to share a page")
}
