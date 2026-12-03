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
