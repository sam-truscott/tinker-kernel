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
#include "aarch64_esr.h"
#include "aarch64_fpu.h"

#include "tgt.h"

/*
 * The kernel is built -mgeneral-regs-only and never uses FP/SIMD, so FP/SIMD is trapped (CPACR_EL1.FPEN = 0) whenever
 * the thread that runs doesn't own the registers (process/fp_block.c), and enabled for the owner. The first use by
 * another thread is the trap that gives it the registers. Everything that touches them is named aarch64_fpu_* and is
 * in aarch64_fpu.S, which scripts/check-kernel-soft-float.sh allows and nothing else.
 *
 * fp_block_t has the 32-bit ports' names: FPCR is kept in fpscr, the control register, and FPSR in fpexc, which
 * (like fpinst and fpinst2) is state of the VFP11 that AArch64 doesn't have.
 */

#define AARCH64_CPACR_FPEN_ENABLED 0x300000ull

/* all zero, which is also what loading it leaves the registers as */
static const fp_block_t aarch64_fpu_zero_block;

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

/* ESR_EL1 is still the syndrome of this exception: the BSP handles exceptions with everything masked */
bool_t tgt_fpu_is_access_trap(const tgt_context_t * const)
{
	return aarch64_esr_get_class(aarch64_get_esr()) == AARCH64_ESR_CLASS_FP_ACCESS;
}

/* the isb makes the new access apply to the next instruction */
void tgt_fpu_enable(void)
{
	asm volatile("msr cpacr_el1, %[fpen]\n\tisb" : : [fpen]"r" (AARCH64_CPACR_FPEN_ENABLED) : "memory");
}

void tgt_fpu_disable(void)
{
	asm volatile("msr cpacr_el1, xzr\n\tisb" : : : "memory");
}

/* the FP/SIMD access must be enabled */
void tgt_fpu_save(fp_block_t * const block)
{
	if (!block)
	{
		return;
	}
	aarch64_fpu_store_registers(block->registers);
	block->fpscr = aarch64_fpu_get_fpcr();
	block->fpexc = aarch64_fpu_get_fpsr();
}

void tgt_fpu_load(const fp_block_t * const block)
{
	if (!block)
	{
		return;
	}
	aarch64_fpu_load_registers(block->registers);
	aarch64_fpu_set_fpcr(block->fpscr);
	aarch64_fpu_set_fpsr(block->fpexc);
}

void tgt_fpu_zero(void)
{
	tgt_fpu_load(&aarch64_fpu_zero_block);
}
