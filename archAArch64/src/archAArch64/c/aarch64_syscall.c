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
 * Stage 6: svc #0 with the number in x8. The parameters are 32 bit until the 64-bit audit, so
 * until then a system call from user code stops the process instead of passing half a pointer.
 */
uint32_t TINKER_API_CALL_7(
		const syscall_function_t,
		uint32_t,
		uint32_t,
		uint32_t,
		uint32_t,
		uint32_t,
		uint32_t,
		uint32_t)
{
	__builtin_trap();
}
