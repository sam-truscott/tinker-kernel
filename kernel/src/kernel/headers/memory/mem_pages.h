/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */

#ifndef MEMORY_MEM_PAGES_H_
#define MEMORY_MEM_PAGES_H_

#include "memory/mem_pool.h"

/*
 * Allocates whole pages from a region. The bookkeeping lives in the pool
 * given to mem_pages_create, never in the region, so the region can be
 * mapped writable to user processes.
 */
typedef struct mem_pages_t mem_pages_t;

mem_pages_t * mem_pages_create(
		mem_pool_info_t * const pool,
		const mem_t base,
		const mem_t size);

void mem_pages_delete(
		mem_pool_info_t * const pool,
		mem_pages_t * const pages);

/* returns the address of size bytes rounded up to whole pages, or 0 */
mem_t mem_pages_alloc(
		mem_pages_t * const pages,
		const mem_t size);

/* frees an allocation; addresses that aren't the start of one are ignored */
void mem_pages_free(
		mem_pages_t * const pages,
		const mem_t address);

uint32_t mem_pages_total(const mem_pages_t * const pages);

uint32_t mem_pages_used(const mem_pages_t * const pages);

#endif /* MEMORY_MEM_PAGES_H_ */
