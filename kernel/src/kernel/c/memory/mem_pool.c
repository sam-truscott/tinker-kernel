/*
 *
 * TINKER Source Code
 * 
 *
 *  [2009] - [2013] Samuel Steven Truscott
 *  All Rights Reserved.
 */
#include "memory/mem_pool.h"

#include "tinker_api_types.h"
#include "tgt_mem.h"
#include "kernel_assert.h"
#include "console/print_out.h"
#include "memory/dlmalloc/malloc.h"

/*
 * this structure is used to manage the blocks
 * stored on the heap
 */
typedef struct mem_pool_info_t
{
	/* dlmalloc memory space */
	mspace space;
	/* total heap in bytes */
	mem_t pool_alloc_size;
	/* usable bytes of the allocations not yet freed */
	mem_t pool_used;
} mem_pool_info_internal_t;

static mem_t mem_pool_block_size(const void * const base)
{
	return base ? mspace_usable_size(base) : 0;
}

static void mem_pool_use(
		mem_pool_info_t * const pool,
		const mem_t size)
{
	pool->pool_used += size;
}

static void mem_pool_unuse(
		mem_pool_info_t * const pool,
		const mem_t size)
{
	kernel_assert("mem: freed more than the pool handed out\n", size <= pool->pool_used);
	pool->pool_used -= size;
}

bool_t 	mem_init_memory_pool(
		const mem_t base_addr,
		const mem_t pool_size,
		mem_pool_info_t ** const pool)
{
	mem_pool_info_t * pool_info = NULL;

	if (is_debug_enabled(MEMORY))
	{
		debug_print(MEMORY, "mem: creating new pool at 0x%x for %d bytes\n", base_addr, pool_size);
	}

	if (base_addr == 0 || pool_size <= sizeof(mem_pool_info_t))
	{
		return false;
	}

	/*
	 * put the first info block after the heap at the beginning
	 * of the next page. this gives access to the full heap
	 */
	pool_info = (mem_pool_info_t*)(base_addr);
	if (is_debug_enabled(MEMORY))
	{
		debug_prints(MEMORY, "mem: creating mspace\n");
	}
	const mspace space = create_mspace_with_base((void*)(base_addr + sizeof(mem_pool_info_t)), pool_size - sizeof(mem_pool_info_t), 0);
	if (!space)
	{
		return false;
	}
	pool_info->pool_alloc_size = pool_size;
	pool_info->pool_used = 0;
	pool_info->space = space;

	if (is_debug_enabled(MEMORY))
	{
		debug_prints(MEMORY, "mem: mspace created\n");
	}
	if (pool)
	{
		*pool = pool_info;
	}

	if (is_debug_enabled(MEMORY))
	{
		debug_print(MEMORY, "mem: new pool is at %x\n", pool_info);
	}

	return true;
}

void *	mem_alloc(
		mem_pool_info_t * const pool,
		const mem_t size)
{
	return mem_alloc_aligned(pool, size, 0);
}

void *  mem_realloc(
		mem_pool_info_t * const pool,
		void * mem,
		const mem_t size)
{
	kernel_assert("mem: attempt to allocate to a null pool\n", pool != NULL);
	const mem_t old_size = mem_pool_block_size(mem);
	void * const new_base = mspace_realloc(pool->space, mem, size);
	/* a failed realloc leaves the old block alone */
	if (new_base)
	{
		mem_pool_unuse(pool, old_size);
		mem_pool_use(pool, mem_pool_block_size(new_base));
	}
	if (is_debug_enabled(MEMORY))
	{
		debug_print(MEMORY, "mem: base at 0x%x, size 0x%x, now 0x%x\n", mem, size, new_base);
	}
	return new_base;
}

void* mem_alloc_aligned(
		mem_pool_info_t * const pool,
		const mem_t size,
		const mem_t alignment)
{
	void* new_base = NULL;

	kernel_assert("mem: attempt to allocate to a null pool\n", pool != NULL);
	if (is_debug_enabled(MEMORY))
	{
		debug_print(MEMORY, "mem: alloc %d bytes (align 0x%x) in pool 0x%x (t=%X/u=%X)\n", size, alignment, pool,
				pool->pool_alloc_size,
				pool->pool_used);
	}

	if (alignment == 0)
	{
		new_base = mspace_malloc(pool->space, size);
	}
	else
	{
		new_base = mspace_memalign(pool->space, alignment, size);
	}
	mem_pool_use(pool, mem_pool_block_size(new_base));

	if (is_debug_enabled(MEMORY))
	{
		debug_print(MEMORY, "mem: base at 0x%x, size 0x%x\n", new_base, size);
	}

	return new_base;
}

void mem_free(
		mem_pool_info_t * const pool,
		const void * const base)
{
	if (is_debug_enabled(MEMORY))
	{
		debug_print(MEMORY, "mem: free pool 0x%x, base 0x%x\n", pool, base);
	}
	mem_pool_unuse(pool, mem_pool_block_size(base));
	mspace_free(pool->space, (void*)base);
}

mem_t mem_get_start_addr(const mem_pool_info_t * const pool)
{
	return (mem_t)(pool);
}

mem_t mem_get_alloc_size(const mem_pool_info_t * const pool)
{
	mem_t size;
	if (pool)
	{
		size = pool->pool_alloc_size;
	}
	else
	{
		size = 0;
	}
	return size;
}

mem_t mem_get_allocd_size(const mem_pool_info_t * const pool)
{
	return pool ? pool->pool_used : 0;
}
