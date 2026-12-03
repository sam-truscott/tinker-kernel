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

/* volatile so the compiler's analysis doesn't reject writing to a function */
static volatile uintptr_t code_address;

/* the code is mapped read + execute, so writing to it must abort this process */
void main(void)
{
	SAY("nx-test: writing to code\n");
	code_address = (uintptr_t)&main;
	*(volatile uint32_t*)code_address = 0;
	SAY("nx-test: FAILED, wrote to code\n");
}
