/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */

#include "memory/test_exhaust.h"

#include "kernel_assert.h"

#define TEST_EXHAUST_LARGEST (64 * 1024)
#define TEST_EXHAUST_SMALLEST 8

void test_exhaust_pool(
		test_exhaust_t * const exhaust,
		mem_pool_info_t * const pool)
{
	exhaust->pool = pool;
	exhaust->count = 0;
	for (mem_t size = TEST_EXHAUST_LARGEST ; size >= TEST_EXHAUST_SMALLEST ; size /= 2)
	{
		bool_t allocated = true;
		while (allocated && exhaust->count < TEST_EXHAUST_BLOCKS)
		{
			exhaust->blocks[exhaust->count] = mem_alloc(pool, size);
			allocated = (exhaust->blocks[exhaust->count] != NULL);
			exhaust->count += allocated ? 1 : 0;
		}
	}
	kernel_assert("pool too large to exhaust", exhaust->count < TEST_EXHAUST_BLOCKS);
}

void test_release_pool(test_exhaust_t * const exhaust)
{
	for (uint32_t block = 0 ; block < exhaust->count ; block++)
	{
		mem_free(exhaust->pool, exhaust->blocks[block]);
	}
	exhaust->count = 0;
}
