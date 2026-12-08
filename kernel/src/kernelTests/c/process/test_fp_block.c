/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */

#include "process/test_fp_block.h"

#include "kernel_assert.h"
#include "memory/memory_manager.h"
#include "memory/test_exhaust.h"
#include "process/fp_block.h"
#if defined(IS_HOST_UNIT_TEST)
#include "host_stubs.h"
#endif /* IS_HOST_UNIT_TEST */

#define SIZE (1024 * 16)
#define DIRTY 0xA5A5A5A5u

static void test_fp_block_dirty(fp_block_t * const block)
{
	for (uint32_t word = 0 ; word < FP_BLOCK_REGISTER_WORDS ; word++)
	{
		block->registers[word] = DIRTY;
	}
	block->fpscr = DIRTY;
	block->fpexc = DIRTY;
	block->fpinst = DIRTY;
	block->fpinst2 = DIRTY;
}

static bool_t test_fp_block_is_clear(const fp_block_t * const block)
{
	bool_t clear = block->fpscr == FP_BLOCK_FPSCR_DEFAULT
			&& block->fpexc == 0 && block->fpinst == 0 && block->fpinst2 == 0;
	for (uint32_t word = 0 ; word < FP_BLOCK_REGISTER_WORDS ; word++)
	{
		clear = clear && block->registers[word] == 0;
	}
	return clear;
}

static void test_fp_block_initialise(void)
{
	fp_block_t block;
	test_fp_block_dirty(&block);
	fp_block_initialise(&block);
	kernel_assert("an initialised block should be clear", test_fp_block_is_clear(&block));
	kernel_assert("room for every NEON register", FP_BLOCK_REGISTER_WORDS == 64);
	fp_block_initialise(NULL);
}

static void test_fp_block_owner(void);

static void test_fp_block_lifecycle(mem_pool_info_t * const pool);

static void test_fp_block_exhausted(mem_pool_info_t * const pool);

#if defined(IS_HOST_UNIT_TEST)
static void test_fp_block_acquire(void);
#endif /* IS_HOST_UNIT_TEST */

void test_fp_block(void)
{
	char * const pool_mem = (char*)mem_alloc(mem_get_default_pool(), SIZE);
	mem_pool_info_t * pool = NULL;
	mem_init_memory_pool((mem_t)pool_mem, SIZE, &pool);

	test_fp_block_initialise();
	test_fp_block_owner();
	test_fp_block_lifecycle(pool);
	test_fp_block_exhausted(pool);
#if defined(IS_HOST_UNIT_TEST)
	test_fp_block_acquire();
#endif /* IS_HOST_UNIT_TEST */

	fp_owner_set(NULL);
	mem_free(mem_get_default_pool(), pool_mem);
}

static void test_fp_block_owner(void)
{
	fp_block_t first;
	fp_block_t second;
	fp_block_initialise(&first);
	fp_block_initialise(&second);
	fp_owner_set(NULL);

	kernel_assert("nobody should own the FPU", fp_owner_get() == NULL);
	kernel_assert("no block should be the owner", !fp_owner_is(&first) && !fp_owner_is(NULL));
	fp_owner_release(&first);
	fp_owner_release(NULL);
	kernel_assert("releasing without an owner changes nothing", fp_owner_get() == NULL);

	fp_owner_set(&first);
	kernel_assert("first should own the FPU", fp_owner_get() == &first && fp_owner_is(&first));
	kernel_assert("second should not own the FPU", !fp_owner_is(&second));
	fp_owner_release(&second);
	fp_owner_release(NULL);
	kernel_assert("releasing a non-owner keeps the owner", fp_owner_is(&first));
	fp_owner_set(&second);
	kernel_assert("ownership should move", fp_owner_is(&second) && !fp_owner_is(&first));
	fp_owner_release(&second);
	kernel_assert("releasing the owner clears it", fp_owner_get() == NULL);
	kernel_assert("a released block is not touched", test_fp_block_is_clear(&second));
}

static void test_fp_block_lifecycle(mem_pool_info_t * const pool)
{
	const mem_t pool_used = mem_get_allocd_size(pool);
	fp_owner_set(NULL);

	fp_block_t * const block = fp_block_create(pool);
	kernel_assert("a block should be created", block != NULL);
	kernel_assert("a created block should be clear", test_fp_block_is_clear(block));
	kernel_assert("a block should use memory", mem_get_allocd_size(pool) > pool_used);
	fp_block_destroy(pool, block);
	kernel_assert("destroying should free the block", mem_get_allocd_size(pool) == pool_used);

	fp_block_t * const other = fp_block_create(pool);
	fp_block_t * const owner = fp_block_create(pool);
	kernel_assert("blocks should be created", other != NULL && owner != NULL);
	fp_owner_set(owner);
	fp_block_destroy(pool, other);
	kernel_assert("destroying a non-owner keeps the owner", fp_owner_get() == owner);
	fp_block_destroy(pool, owner);
	kernel_assert("destroying the owner clears it", fp_owner_get() == NULL);
	fp_block_destroy(pool, NULL);
	kernel_assert("everything should be freed", mem_get_allocd_size(pool) == pool_used);
}

static void test_fp_block_exhausted(mem_pool_info_t * const pool)
{
	const mem_t pool_used = mem_get_allocd_size(pool);
	test_exhaust_t exhaust;
	test_exhaust_pool(&exhaust, pool);
	kernel_assert("no block from an exhausted pool", fp_block_create(pool) == NULL);
	test_release_pool(&exhaust);
	kernel_assert("a failed create should leak nothing", mem_get_allocd_size(pool) == pool_used);
	fp_block_t * const block = fp_block_create(pool);
	kernel_assert("a block should be created once there is room", block != NULL);
	fp_block_destroy(pool, block);
}

#if defined(IS_HOST_UNIT_TEST)
/* the host's tgt_fpu_* stubs record what they were asked to do, see host_stubs.h */
static bool_t test_fp_block_calls_are(const char * const expected)
{
	uint32_t index = 0;
	while (expected[index] != 0 && index < host_fpu_call_count)
	{
		if (expected[index] != host_fpu_calls[index])
		{
			return false;
		}
		index++;
	}
	return expected[index] == 0 && index == host_fpu_call_count;
}

static void test_fp_block_acquire(void)
{
	fp_block_t first;
	fp_block_t second;
	fp_block_initialise(&first);
	fp_block_initialise(&second);
	fp_owner_set(NULL);
	host_fpu_reset();

	fp_owner_acquire(NULL);
	kernel_assert("no block, no FPU change", test_fp_block_calls_are(""));

	fp_owner_acquire(&first);
	kernel_assert("first use enables, zeroes and loads, with nothing to save", test_fp_block_calls_are("EZL"));
	kernel_assert("first should be loaded and own the FPU", host_fpu_loaded == &first && host_fpu_saved == NULL && fp_owner_is(&first));

	host_fpu_reset();
	fp_owner_acquire(&first);
	kernel_assert("the owner only re-enables, it keeps its own values", test_fp_block_calls_are("E"));

	host_fpu_reset();
	fp_owner_acquire(&second);
	kernel_assert("a new owner saves the old, zeroes then loads", test_fp_block_calls_are("ESZL"));
	kernel_assert("first is saved, second loaded", host_fpu_saved == &first && host_fpu_loaded == &second);
	kernel_assert("second should own the FPU", fp_owner_is(&second) && !fp_owner_is(&first));

	host_fpu_reset();
	fp_owner_release(&second);
	fp_owner_acquire(&first);
	kernel_assert("a released owner is never saved", test_fp_block_calls_are("EZL") && host_fpu_saved == NULL);
	kernel_assert("first should own the FPU again", fp_owner_is(&first));

	host_fpu_reset();
	fp_owner_switch_to(&first);
	kernel_assert("switching to the owner leaves the FPU enabled", test_fp_block_calls_are("E"));
	host_fpu_reset();
	fp_owner_switch_to(&second);
	kernel_assert("switching to a non-owner disables the FPU", test_fp_block_calls_are("D"));
	host_fpu_reset();
	fp_owner_switch_to(NULL);
	kernel_assert("switching to nothing disables the FPU", test_fp_block_calls_are("D"));
	kernel_assert("switching never changes the owner", fp_owner_is(&first));

	fp_owner_set(NULL);
	host_fpu_reset();
}
#endif /* IS_HOST_UNIT_TEST */
