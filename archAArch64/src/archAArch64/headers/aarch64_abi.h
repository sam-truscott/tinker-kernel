/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */
#ifndef AARCH64_ABI_H_
#define AARCH64_ABI_H_

#include "tgt_types.h"

/*
 * The system call ABI: svc #0 with the call's number in x8 and its parameters in x0 to x6, and the result in x0.
 * The kernel counts the number as parameter 0 and the others from 1, as TINKER_API_CALL_7 takes them. Nothing else
 * in the context changes, so user code only has to treat x0 as clobbered.
 */
#define AARCH64_SYSCALL_NUMBER_REGISTER 8u
#define AARCH64_SYSCALL_MAX_PARAM 7u
#define AARCH64_SYSCALL_RESULT_REGISTER 0u
#define AARCH64_NO_REGISTER 0xFFu

static inline uint32_t aarch64_syscall_param_register(const uint8_t param)
{
	if (param == 0)
	{
		return AARCH64_SYSCALL_NUMBER_REGISTER;
	}
	return param <= AARCH64_SYSCALL_MAX_PARAM ? (uint32_t)param - 1u : AARCH64_NO_REGISTER;
}

/*
 * SPSR_EL1 of a thread: user code runs at EL0 using SP_EL0 (EL0t, M[3:0] = 0), in AArch64 state (M[4] = 0) with
 * D, A and I clear (so a timer interrupt pre-empts it) and F set: FIQ is never wanted, as on the 32-bit ports' kernel.
 * Of a saved SPSR only the condition flags (N, Z, C and V) are the thread's own, so nothing else can make an exception
 * return land in a different mode or state.
 */
#define AARCH64_PSTATE_EL0T 0ull
#define AARCH64_PSTATE_FIQ_MASKED 0x40ull
#define AARCH64_PSTATE_CONDITION_FLAGS 0xF0000000ull

static inline uint64_t aarch64_pstate_for_user(const uint64_t saved)
{
	return AARCH64_PSTATE_EL0T | AARCH64_PSTATE_FIQ_MASKED | (saved & AARCH64_PSTATE_CONDITION_FLAGS);
}

#endif /* AARCH64_ABI_H_ */
