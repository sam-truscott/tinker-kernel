/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */
#include "memory/mem_pages.h"

#include "tgt_mem.h"
#include "utils/util_memset.h"

typedef enum
{
	PAGE_FREE = 0,
	PAGE_FIRST,
	PAGE_NEXT
} page_state_t;

typedef struct mem_pages_t
{
	mem_t base;
	uint32_t count;
	uint8_t state[];
} mem_pages_internal_t;

mem_pages_t * mem_pages_create(
		mem_pool_info_t * const pool,
		const mem_t base,
		const mem_t size)
{
	const uint32_t count = size / MMU_PAGE_SIZE;
	mem_pages_t * const pages = mem_alloc(pool, sizeof(mem_pages_t) + count);
	if (pages)
	{
		pages->base = base;
		pages->count = count;
		util_memset(pages->state, PAGE_FREE, count);
	}
	return pages;
}

void mem_pages_delete(
		mem_pool_info_t * const pool,
		mem_pages_t * const pages)
{
	if (pages)
	{
		mem_free(pool, pages);
	}
}

mem_t mem_pages_alloc(
		mem_pages_t * const pages,
		const mem_t size)
{
	if (!pages || size == 0 || size > pages->count * MMU_PAGE_SIZE)
	{
		return 0;
	}
	const uint32_t needed = (size + MMU_PAGE_SIZE - 1) / MMU_PAGE_SIZE;
	uint32_t run = 0;
	for (uint32_t page = 0 ; page < pages->count ; page++)
	{
		run = (pages->state[page] == PAGE_FREE) ? run + 1 : 0;
		if (run == needed)
		{
			const uint32_t first = page + 1 - needed;
			pages->state[first] = PAGE_FIRST;
			for (uint32_t next = first + 1 ; next <= page ; next++)
			{
				pages->state[next] = PAGE_NEXT;
			}
			return pages->base + (first * MMU_PAGE_SIZE);
		}
	}
	return 0;
}

void mem_pages_free(
		mem_pages_t * const pages,
		const mem_t address)
{
	if (!pages || address < pages->base || ((address - pages->base) % MMU_PAGE_SIZE) != 0)
	{
		return;
	}
	uint32_t page = (address - pages->base) / MMU_PAGE_SIZE;
	if (page >= pages->count || pages->state[page] != PAGE_FIRST)
	{
		return;
	}
	do
	{
		pages->state[page++] = PAGE_FREE;
	}
	while (page < pages->count && pages->state[page] == PAGE_NEXT);
}

uint32_t mem_pages_total(const mem_pages_t * const pages)
{
	return pages ? pages->count : 0;
}

uint32_t mem_pages_used(const mem_pages_t * const pages)
{
	uint32_t used = 0;
	for (uint32_t page = 0 ; page < mem_pages_total(pages) ; page++)
	{
		used += (pages->state[page] != PAGE_FREE);
	}
	return used;
}
