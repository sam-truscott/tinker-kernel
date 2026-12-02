/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */

#ifndef TESTS_MEMORY_TEST_EXHAUST_H_
#define TESTS_MEMORY_TEST_EXHAUST_H_

#include "memory/mem_pool.h"

#define TEST_EXHAUST_BLOCKS 64

typedef struct test_exhaust_t
{
	mem_pool_info_t * pool;
	uint32_t count;
	void * blocks[TEST_EXHAUST_BLOCKS];
} test_exhaust_t;

/* allocates until even a small request fails, so the next allocation from the pool fails */
void test_exhaust_pool(
		test_exhaust_t * const exhaust,
		mem_pool_info_t * const pool);

void test_release_pool(test_exhaust_t * const exhaust);

#endif /* TESTS_MEMORY_TEST_EXHAUST_H_ */
