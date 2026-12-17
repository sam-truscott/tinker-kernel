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
/* udf #0: permanently undefined on every ARM architecture version */
#if defined(__aarch64__)
#define UNDEFINED_INSTRUCTION 0x00000000u
#else
#define UNDEFINED_INSTRUCTION 0xE7F000F0u
#endif

/*
 * The FPU is disabled when a thread starts, so the first trap here is taken as a request for the FPU and
 * retried; the instruction is still undefined, so it traps again and must then abort this process.
 */
void main(void)
{
	SAY("undef-test: executing an undefined instruction\n");
	__asm__ volatile(".word %c0" : : "i" (UNDEFINED_INSTRUCTION));
	SAY("undef-test: FAILED, survived an undefined instruction\n");
}
