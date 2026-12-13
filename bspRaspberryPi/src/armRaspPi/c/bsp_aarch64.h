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

/* starts the console on the PL011 UART at uart_base, prints the banner, then initialises the target */
void bsp_aarch64_initialise(
		const mem_t uart_base,
		const char * const board);

#endif /* BSP_AARCH64_H_ */
