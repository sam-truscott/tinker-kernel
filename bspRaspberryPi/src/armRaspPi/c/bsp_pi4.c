/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */
#include "board_support.h"

#include "bsp_aarch64.h"

/* the BCM2711 peripherals are at 0xFE000000: UART0 (PL011) at 0xFE201000 */
#define UART_BASE 0xFE201000u

void bsp_initialise(void)
{
	bsp_aarch64_initialise(UART_BASE, "Raspberry Pi 4");
}
