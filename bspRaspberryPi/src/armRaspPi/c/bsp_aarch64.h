/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */
#ifndef BSP_AARCH64_H_
#define BSP_AARCH64_H_

#include "tgt_types.h"

/* what the AArch64 boards (bsp_pi3.c, bsp_pi4.c) share: the early console on the PL011 UART at uart_base, the banner, then the target */
void bsp_aarch64_initialise(
		const mem_t uart_base,
		const char * const board);

#endif /* BSP_AARCH64_H_ */
