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
 * svc #0 with the number in x8, the parameters in x0 to x6 and the result in x0 (see aarch64_abi.h). The kernel
 * restores every other register, so only x0 is an output.
 */
uint32_t TINKER_API_CALL_7(
		const syscall_function_t api,
		mem_t param_1,
		mem_t param_2,
		mem_t param_3,
		mem_t param_4,
		mem_t param_5,
		mem_t param_6,
		mem_t param_7)
{
	register mem_t number __asm__("x8") = (mem_t)api;
	register mem_t arg_0 __asm__("x0") = param_1;
	register mem_t arg_1 __asm__("x1") = param_2;
	register mem_t arg_2 __asm__("x2") = param_3;
	register mem_t arg_3 __asm__("x3") = param_4;
	register mem_t arg_4 __asm__("x4") = param_5;
	register mem_t arg_5 __asm__("x5") = param_6;
	register mem_t arg_6 __asm__("x6") = param_7;
	__asm__ __volatile__(
			"svc #0"
			: "+r"(arg_0)
			: "r"(number),
			  "r"(arg_1),
			  "r"(arg_2),
			  "r"(arg_3),
			  "r"(arg_4),
			  "r"(arg_5),
			  "r"(arg_6)
			: "memory");
	return (uint32_t)arg_0;
}
