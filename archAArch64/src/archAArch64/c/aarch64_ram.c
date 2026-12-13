/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */

#include "aarch64_mmu.h"

#include "mmu/aarch64_mmu_memory.h"
#include "memory/mem_section_private.h"

#define AARCH64_RAM_PAGE_MASK ((mem_t)MMU_PAGE_SIZE - 1u)

/* the linker script puts the system call API and then the kernel's code at the end of the image: that is all that is executable */
extern uint8_t __api[];
extern uint8_t __text_end[];

static return_t aarch64_map_ram_part(
		mem_pool_info_t * const pool,
		tgt_pg_tbl_t * const table,
		const mem_section_t * const section,
		const mem_t offset,
		const mem_t size,
		const mmu_access_t access);

return_t aarch64_map_user_ram(
		mem_pool_info_t * const pool,
		tgt_pg_tbl_t * const table,
		const mem_section_t * const section)
{
	const mem_t real = mem_sec_get_real_addr(section);
	const mem_t size = mem_sec_get_size(section);
	const mem_t code_end = ((mem_t)__text_end + AARCH64_RAM_PAGE_MASK) & ~AARCH64_RAM_PAGE_MASK;
	const mem_t code_start = aarch64_mmu_size_before(real, size, (mem_t)__api);
	const mem_t code_stop = aarch64_mmu_size_before(real, size, code_end);
	return_t result = aarch64_map_ram_part(pool, table, section, 0, code_start, MMU_READ_WRITE);
	if (result == NO_ERROR)
	{
		result = aarch64_map_ram_part(pool, table, section, code_start, code_stop - code_start, MMU_READ_EXECUTE);
	}
	if (result == NO_ERROR)
	{
		result = aarch64_map_ram_part(pool, table, section, code_stop, size - code_stop, MMU_READ_WRITE);
	}
	if (result != NO_ERROR)
	{
		aarch64_unmap_memory(pool, table, section);
	}
	return result;
}

static return_t aarch64_map_ram_part(
		mem_pool_info_t * const pool,
		tgt_pg_tbl_t * const table,
		const mem_section_t * const section,
		const mem_t offset,
		const mem_t size,
		const mmu_access_t access)
{
	mem_section_t part;
	mem_sec_initialise(
			&part,
			NULL,
			mem_sec_get_real_addr(section) + offset,
			mem_sec_get_virt_addr(section) + offset,
			size,
			mem_sec_get_mem_type(section),
			mem_sec_get_priv(section),
			access,
			mem_sec_get_name(section));
	return aarch64_map_memory(pool, table, &part);
}
