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
#if defined(__aarch64__)
#define RETURN_INSTRUCTION 0xD65F03C0u /* ret */
#else
#define RETURN_INSTRUCTION 0xE12FFF1Eu /* bx lr */
#endif

typedef void (data_code_t)(void);

static uint32_t scratch[4] = { 1, 2, 3, 4 };

/*
 * This app's code and data share a page (see the linker script), so the page is read, write
 * and execute: the loader must give both segments the permissions of both, or this aborts.
 */
void main(void)
{
	SAY("nx-test: code and data share a page\n");
	scratch[0] = RETURN_INSTRUCTION;
	/* the word is in the data cache, where instruction fetches don't look: the kernel writes it back and drops the stale instructions */
	if (tinker_code_written(scratch, sizeof(scratch)) != NO_ERROR)
	{
		SAY("nx-test: FAILED, code written system call refused\n");
		return;
	}
	((data_code_t*)(uintptr_t)scratch)();
	SAY("nx-test: shared page ok\n");
}
