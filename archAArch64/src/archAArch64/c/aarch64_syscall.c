/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */

#include "tinker_api_kernel_interface.h"

/*
 * Stage 6: svc #0 with the number in x8 and the arguments in x0 to x6. Until then a system call
 * from user code stops the process.
 */
uint32_t TINKER_API_CALL_7(
		const syscall_function_t,
		mem_t,
		mem_t,
		mem_t,
		mem_t,
		mem_t,
		mem_t,
		mem_t)
{
	__builtin_trap();
}
