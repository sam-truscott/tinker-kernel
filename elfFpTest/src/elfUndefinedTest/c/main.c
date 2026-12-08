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
#define ARM_UDF 0xE7F000F0u

/*
 * The FPU is disabled when a thread starts, so the first trap here is taken as a request for the FPU and
 * retried; the instruction is still undefined, so it traps again and must then abort this process.
 */
void main(void)
{
	SAY("undef-test: executing an undefined instruction\n");
	asm volatile(".word %c0" : : "i" (ARM_UDF));
	SAY("undef-test: FAILED, survived an undefined instruction\n");
}
