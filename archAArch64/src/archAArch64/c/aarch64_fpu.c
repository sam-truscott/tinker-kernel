/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */

#include "aarch64.h"

#include "tgt.h"

/* stage 7: floating point and SIMD */

fp_block_t * tgt_get_fp_block(tgt_context_t * const)
{
	aarch64_not_implemented(__func__);
}

bool_t tgt_fpu_is_access_trap(const tgt_context_t * const)
{
	aarch64_not_implemented(__func__);
}

void tgt_fpu_enable(void)
{
	aarch64_not_implemented(__func__);
}

void tgt_fpu_disable(void)
{
	aarch64_not_implemented(__func__);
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
