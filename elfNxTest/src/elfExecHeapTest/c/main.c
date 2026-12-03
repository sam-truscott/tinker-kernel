/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */

#include <stdint.h>
#include "tinker_api_process.h"

#define SAY(message) tinker_debug(message, sizeof(message) - 1)
#define ARM_BX_LR 0xE12FFF1Eu

typedef void (heap_code_t)(void);

/* the heap is mapped read + write only, so running code from it must abort this process */
void main(void)
{
	SAY("nx-test: running code from the heap\n");
	uint32_t * const heap = (uint32_t*)tinker_sbrk(sizeof(uint32_t));
	if (heap == (uint32_t*)(uintptr_t)-1)
	{
		SAY("nx-test: FAILED, no heap\n");
		return;
	}
	heap[0] = ARM_BX_LR;
	((heap_code_t*)(uintptr_t)heap)();
	SAY("nx-test: FAILED, ran code from the heap\n");
}
