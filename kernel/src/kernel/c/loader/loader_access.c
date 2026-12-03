/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */

#include "loader/loader_access.h"
#include "elf.h"

#define LOADER_ACCESS_MASK (PF_R | PF_W | PF_X)

static void loader_add_range(
		loader_range_t * const ranges,
		uint32_t * const count,
		const mem_t start,
		const mem_t end,
		const uint32_t flags);

static inline uint64_t loader_page_start(const mem_t address)
{
	return address & ~(uint64_t)(MMU_PAGE_SIZE - 1);
}

static inline uint64_t loader_page_end(
		const mem_t address,
		const mem_t size)
{
	return ((uint64_t)address + size + (MMU_PAGE_SIZE - 1)) & ~(uint64_t)(MMU_PAGE_SIZE - 1);
}

tinker_access_t loader_access_for_flags(const uint32_t flags)
{
	const bool_t write = (flags & PF_W) != 0;
	const bool_t execute = (flags & PF_X) != 0;
	if (write && execute)
	{
		return MEM_READ_WRITE_EXECUTE;
	}
	if (execute)
	{
		return MEM_READ_EXECUTE;
	}
	if (write)
	{
		return MEM_READ_WRITE;
	}
	return (flags & PF_R) ? MEM_READ_ONLY : MEM_NO_ACCESS;
}

uint32_t loader_flags_for_shared_pages(
		const mem_t vaddr,
		const mem_t size,
		const uint32_t flags,
		const mem_t other_vaddr,
		const mem_t other_size,
		const uint32_t other_flags)
{
	if (size == 0 || other_size == 0)
	{
		return flags;
	}
	const bool_t shared = loader_page_start(vaddr) < loader_page_end(other_vaddr, other_size)
			&& loader_page_start(other_vaddr) < loader_page_end(vaddr, size);
	return shared ? (flags | (other_flags & LOADER_ACCESS_MASK)) : flags;
}

bool_t loader_ranges_overlap(
		const mem_t vaddr,
		const mem_t size,
		const mem_t other_vaddr,
		const mem_t other_size)
{
	if (size == 0 || other_size == 0)
	{
		return false;
	}
	return (uint64_t)vaddr < (uint64_t)other_vaddr + other_size
			&& (uint64_t)other_vaddr < (uint64_t)vaddr + size;
}

uint32_t loader_split_segment(
		const mem_t vaddr,
		const mem_t size,
		const uint32_t flags,
		const uint32_t head_flags,
		const uint32_t tail_flags,
		loader_range_t * const ranges)
{
	uint32_t count = 0;
	if (size == 0)
	{
		loader_add_range(ranges, &count, vaddr, vaddr, flags);
		return count;
	}
	const mem_t end = vaddr + size;
	const mem_t head_end = (mem_t)loader_page_start(vaddr) + MMU_PAGE_SIZE;
	const mem_t tail_start = (mem_t)loader_page_start(end - 1);
	if (head_end > tail_start)
	{
		/* one page */
		loader_add_range(ranges, &count, vaddr, end, head_flags);
		return count;
	}
	loader_add_range(ranges, &count, vaddr, head_end, head_flags);
	if (tail_start > head_end)
	{
		loader_add_range(ranges, &count, head_end, tail_start, flags);
	}
	loader_add_range(ranges, &count, tail_start, end, tail_flags);
	return count;
}

static void loader_add_range(
		loader_range_t * const ranges,
		uint32_t * const count,
		const mem_t start,
		const mem_t end,
		const uint32_t flags)
{
	if (*count >= LOADER_MAX_RANGES)
	{
		return;
	}
	if (*count > 0 && ranges[*count - 1].flags == flags && ranges[*count - 1].start + ranges[*count - 1].size == start)
	{
		ranges[*count - 1].size += end - start;
		return;
	}
	ranges[*count].start = start;
	ranges[*count].size = end - start;
	ranges[*count].flags = flags;
	(*count)++;
}
