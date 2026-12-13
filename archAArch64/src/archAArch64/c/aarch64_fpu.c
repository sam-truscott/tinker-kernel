/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */

#include "aarch64.h"
#include "aarch64_context.h"

#include "tgt.h"

/*
 * Until stage 7 FP/SIMD is trapped (CPACR_EL1.FPEN = 0, for the kernel and user code) and the trap isn't an access
 * the kernel recognises, so user code that uses it is stopped as a fatal program error and no thread ever owns the
 * registers. That is why the functions that would act on them stop the kernel if they are reached.
 */

fp_block_t * tgt_get_fp_block(tgt_context_t * const context)
{
	if (!context)
	{
		return NULL;
	}
	/* every tgt_context_t that tgt_initialise_context hands out is the frame of an aarch64_thread_context_t */
	void * const frame = context;
	aarch64_thread_context_t * const thread_context = frame;
	return &thread_context->fp;
}

bool_t tgt_fpu_is_access_trap(const tgt_context_t * const)
{
	return false;
}

void tgt_fpu_enable(void)
{
	aarch64_not_implemented(__func__);
}

/* the isb makes the trap apply to the next instruction */
void tgt_fpu_disable(void)
{
	asm volatile("msr cpacr_el1, xzr\n\tisb" : : : "memory");
}

void tgt_fpu_save(fp_block_t * const)
{
	aarch64_not_implemented(__func__);
}

void tgt_fpu_zero(void)
{
	aarch64_not_implemented(__func__);
}

void tgt_fpu_load(const fp_block_t * const)
{
	aarch64_not_implemented(__func__);
}
