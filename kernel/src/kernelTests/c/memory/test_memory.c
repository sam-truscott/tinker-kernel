/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2013] Samuel Steven Truscott
 *  All Rights Reserved.
 */
#include "memory/test_memory.h"

#include "kernel_assert.h"
#include "memory/memory_manager.h"
#include "memory/mem_pages.h"
#include "tgt_mem.h"

static void test_mem_pages(mem_pool_info_t * const pool)
{
	const uint32_t allocated = mem_get_allocd_size(pool);
	const mem_t base = 0x10000;
	mem_pages_t * const pages = mem_pages_create(pool, base, 8 * MMU_PAGE_SIZE);
	kernel_assert("pages created", pages != NULL && mem_pages_total(pages) == 8);

	kernel_assert("one page", mem_pages_alloc(pages, 1) == base);
	const mem_t two = mem_pages_alloc(pages, 2 * MMU_PAGE_SIZE);
	kernel_assert("two pages", two == base + MMU_PAGE_SIZE);
	kernel_assert("rounds up", mem_pages_alloc(pages, MMU_PAGE_SIZE + 1) == base + (3 * MMU_PAGE_SIZE));
	kernel_assert("five used", mem_pages_used(pages) == 5);
	kernel_assert("no room", mem_pages_alloc(pages, 4 * MMU_PAGE_SIZE) == 0);
	kernel_assert("zero size", mem_pages_alloc(pages, 0) == 0);
	kernel_assert("huge size", mem_pages_alloc(pages, 0xFFFFFFFFu) == 0);

	mem_pages_free(pages, two);
	kernel_assert("freed", mem_pages_used(pages) == 3);
	mem_pages_free(pages, two);
	mem_pages_free(pages, base + (4 * MMU_PAGE_SIZE));
	mem_pages_free(pages, base + 1);
	mem_pages_free(pages, 0);
	kernel_assert("bad frees ignored", mem_pages_used(pages) == 3);
	kernel_assert("reused", mem_pages_alloc(pages, 2 * MMU_PAGE_SIZE) == two);

	mem_pages_delete(pool, pages);
	kernel_assert("pages memory leak in pool", allocated == mem_get_allocd_size(pool));
}

/* a pool that can't hold its own bookkeeping must be refused rather than handed out as a NULL mspace */
static void test_mem_pool_too_small(mem_pool_info_t * const pool)
{
	const mem_t size = 64;
	void * const block = mem_alloc(pool, size);
	kernel_assert("a block for the small pool", block != NULL);
	mem_pool_info_t * small = NULL;
	kernel_assert("a pool too small for an mspace is refused", !mem_init_memory_pool((mem_t)block, size, &small));
	kernel_assert("a refused pool gives no pool", small == NULL);
	kernel_assert("a pool smaller than its header is refused", !mem_init_memory_pool((mem_t)block, 4, &small));
	kernel_assert("a pool without memory is refused", !mem_init_memory_pool(0, size, &small));
	kernel_assert("refused pools give no pool", small == NULL);
	mem_free(pool, block);
}

/* the pool keeps its own count of what's allocated, it must follow every way memory comes and goes */
static void test_mem_used(mem_pool_info_t * const pool)
{
	const mem_t start = mem_get_allocd_size(pool);
	void * const small = mem_alloc(pool, 100);
	kernel_assert("an allocation is counted", mem_get_allocd_size(pool) >= start + 100);
	void * const aligned = mem_alloc_aligned(pool, 100, MMU_PAGE_SIZE);
	kernel_assert("an aligned allocation is counted", mem_get_allocd_size(pool) >= start + 200);
	void * const grown = mem_realloc(pool, small, 1000);
	kernel_assert("growing is counted", mem_get_allocd_size(pool) >= start + 1100);
	mem_free(pool, aligned);
	kernel_assert("freeing is counted", mem_get_allocd_size(pool) >= start + 1000
			&& mem_get_allocd_size(pool) < start + 1100);
	const mem_t before_failure = mem_get_allocd_size(pool);
	kernel_assert("an impossible allocation fails", mem_alloc(pool, mem_get_alloc_size(pool)) == NULL);
	kernel_assert("a failed allocation costs nothing", mem_get_allocd_size(pool) == before_failure);
	void * const shrunk = mem_realloc(pool, grown, 10);
	kernel_assert("shrinking keeps a block", shrunk != NULL);
	kernel_assert("shrinking is counted", mem_get_allocd_size(pool) >= start + 10
			&& mem_get_allocd_size(pool) < start + 1000);
	mem_free(pool, shrunk);
	kernel_assert("everything was returned", mem_get_allocd_size(pool) == start);
	mem_free(pool, NULL);
	kernel_assert("freeing nothing costs nothing", mem_get_allocd_size(pool) == start);
}

void test_memory(void)
{
	mem_pool_info_t * const pool = mem_get_default_pool();
	kernel_assert("collection present", pool != NULL);
	const uint32_t allocated = mem_get_allocd_size(pool);

	void * base = mem_realloc(pool, 0, 128);
	mem_free(pool, base);

	kernel_assert("collection memory leak in pool", allocated == mem_get_allocd_size(pool));

	base = mem_realloc(pool, 0, 128);
	base = mem_realloc(pool, base, 256);
	mem_free(pool, base);

	kernel_assert("collection memory leak in pool", allocated == mem_get_allocd_size(pool));

	test_mem_pages(pool);
	test_mem_pool_too_small(pool);
	test_mem_used(pool);
	kernel_assert("small pool memory leak", allocated == mem_get_allocd_size(pool));
}


