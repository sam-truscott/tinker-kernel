/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */

#ifndef LOADER_ACCESS_H_
#define LOADER_ACCESS_H_

#include "tinker_api_process.h"
#include "tgt_mem.h"

/* the permissions for ELF segment flags (PF_R, PF_W, PF_X); the MMU can't map write or execute without read */
tinker_access_t loader_access_for_flags(const uint32_t flags);

/*
 * A page has one set of permissions, so segments sharing a page both need
 * the union of the permissions: returns the flags with those of the other segment
 * added if the two segments share a page, otherwise the flags unchanged
 */
uint32_t loader_flags_for_shared_pages(
		const mem_t vaddr,
		const mem_t size,
		const uint32_t flags,
		const mem_t other_vaddr,
		const mem_t other_size,
		const uint32_t other_flags);

/* true if the two virtual address ranges share any address, empty ranges overlap nothing */
bool_t loader_ranges_overlap(
		const mem_t vaddr,
		const mem_t size,
		const mem_t other_vaddr,
		const mem_t other_size);

/* a first page, last page and everything between can have three different permissions */
#define LOADER_MAX_RANGES 3

typedef struct loader_range_t
{
	mem_t start;
	mem_t size;
	uint32_t flags;
} loader_range_t;

/*
 * Splits a segment so only the pages it shares with another segment get the extra permissions:
 * head_flags are those of the page it starts in, tail_flags the page it ends in (the flags
 * unchanged if they are not shared). Fills ranges (LOADER_MAX_RANGES entries) with consecutive
 * ranges that cover the segment exactly, joining neighbours with the same flags, and returns how many.
 */
uint32_t loader_split_segment(
		const mem_t vaddr,
		const mem_t size,
		const uint32_t flags,
		const uint32_t head_flags,
		const uint32_t tail_flags,
		loader_range_t * const ranges);

#endif /* LOADER_ACCESS_H_ */
