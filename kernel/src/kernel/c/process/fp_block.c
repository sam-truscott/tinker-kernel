/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */

#include "process/fp_block.h"

#include "utils/util_memset.h"

static fp_block_t * fp_owner = NULL;

fp_block_t * fp_owner_get(void)
{
	return fp_owner;
}

void fp_owner_set(fp_block_t * const block)
{
	fp_owner = block;
}

bool_t fp_owner_is(const fp_block_t * const block)
{
	return block != NULL && fp_owner == block;
}

void fp_owner_release(const fp_block_t * const block)
{
	if (fp_owner_is(block))
	{
		fp_owner = NULL;
	}
}

void fp_block_initialise(fp_block_t * const block)
{
	if (!block)
	{
		return;
	}
	util_memset(block, 0, sizeof(fp_block_t));
	block->fpscr = FP_BLOCK_FPSCR_DEFAULT;
}

fp_block_t * fp_block_create(mem_pool_info_t * const pool)
{
	fp_block_t * const block = mem_alloc(pool, sizeof(fp_block_t));
	fp_block_initialise(block);
	return block;
}

void fp_block_destroy(
		mem_pool_info_t * const pool,
		fp_block_t * const block)
{
	if (!block)
	{
		return;
	}
	fp_owner_release(block);
	mem_free(pool, block);
}
