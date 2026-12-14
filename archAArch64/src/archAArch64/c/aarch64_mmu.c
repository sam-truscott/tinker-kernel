/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */

#include "aarch64_mmu.h"

#include "aarch64_cache.h"
#include "mmu/aarch64_mmu_memory.h"
#include "tgt.h"
#include "process/process.h"
#include "console/print_out.h"
#include "memory/mem_pool.h"
#include "utils/util_memset.h"

#define AARCH64_MMU_PAGE_MASK ((mem_t)MMU_PAGE_SIZE - 1u)

_Static_assert(sizeof(tgt_pg_tbl_t) == MMU_PAGE_SIZE, "a translation table is one page");
_Static_assert(AARCH64_TABLE_ENTRIES == AARCH64_MMU_INDEX_MASK + 1u, "a table has an entry for every index");

/*
 * The tables of the kernel-only window at the top of the address space, which TTBR1 points at and every process
 * shares. Levels 1 and 2 only have the entry that leads to the window, so none of it needs the pool.
 */
static tgt_pg_tbl_t window_lvl1 __attribute__((aligned(MMU_PAGE_SIZE)));
static tgt_pg_tbl_t window_lvl2 __attribute__((aligned(MMU_PAGE_SIZE)));
static tgt_pg_tbl_t window_lvl3 __attribute__((aligned(MMU_PAGE_SIZE)));

static return_t aarch64_map_user(
		mem_pool_info_t * const pool,
		tgt_pg_tbl_t * const table,
		const mem_t virt,
		const mem_t real,
		const mem_t size,
		const uint64_t attributes);

static return_t aarch64_map_window(
		const mem_t virt,
		const mem_t real,
		const mem_t size,
		const uint64_t attributes);

static return_t aarch64_map_block(
		mem_pool_info_t * const pool,
		tgt_pg_tbl_t * const table,
		const uint64_t virt,
		const mem_t real,
		const uint64_t attributes,
		bool_t * const existing);

static return_t aarch64_map_page(
		mem_pool_info_t * const pool,
		tgt_pg_tbl_t * const table,
		const uint64_t virt,
		const mem_t real,
		const uint64_t attributes,
		bool_t * const existing);

static bool_t aarch64_split_block(
		mem_pool_info_t * const pool,
		uint64_t * const entry);

static uint64_t aarch64_unmap_lvl2(
		mem_pool_info_t * const pool,
		tgt_pg_tbl_t * const lvl2,
		const uint64_t virt,
		const uint64_t end,
		return_t * const result);

static return_t aarch64_unmap_range(
		mem_pool_info_t * const pool,
		tgt_pg_tbl_t * const table,
		const uint64_t start,
		const uint64_t end);

static tgt_pg_tbl_t * aarch64_next_table(
		mem_pool_info_t * const pool,
		uint64_t * const entry);

static tgt_pg_tbl_t * aarch64_alloc_table(mem_pool_info_t * const pool)
{
	tgt_pg_tbl_t * const table = mem_alloc_aligned(pool, sizeof(tgt_pg_tbl_t), MMU_PAGE_SIZE);
	if (table)
	{
		util_memset(table, 0, sizeof(tgt_pg_tbl_t));
	}
	return table;
}

/* the table a level 1 or 2 entry leads to, NULL if it isn't one */
static tgt_pg_tbl_t * aarch64_table_at(const uint64_t descriptor)
{
	return aarch64_mmu_is_table(descriptor) ? (tgt_pg_tbl_t*)(mem_t)aarch64_mmu_descriptor_address(descriptor) : NULL;
}

static bool_t aarch64_table_is_empty(const tgt_pg_tbl_t * const table)
{
	for (uint32_t index = 0 ; index < AARCH64_TABLE_ENTRIES ; index++)
	{
		if (table->entry[index] != 0)
		{
			return false;
		}
	}
	return true;
}

/* replacing a mapping would silently drop what is mapped there; mapping the same thing again is fine, and noted in existing */
static return_t aarch64_set_entry(
		uint64_t * const entry,
		const uint64_t descriptor,
		bool_t * const existing)
{
	if (*entry != 0 && *entry != descriptor)
	{
		return PARAMETERS_INVALID;
	}
	*existing = *existing || *entry == descriptor;
	*entry = descriptor;
	return NO_ERROR;
}

static tgt_pg_tbl_t * aarch64_get_lvl2_table(
		mem_pool_info_t * const pool,
		tgt_pg_tbl_t * const table,
		const uint64_t virt)
{
	return aarch64_next_table(pool, &table->entry[aarch64_mmu_lvl1_index(virt)]);
}

static void aarch64_link_window(void)
{
	window_lvl1.entry[aarch64_mmu_lvl1_index(AARCH64_MMU_WINDOW_START)] = aarch64_mmu_table_descriptor((mem_t)&window_lvl2);
	window_lvl2.entry[aarch64_mmu_lvl2_index(AARCH64_MMU_WINDOW_START)] = aarch64_mmu_table_descriptor((mem_t)&window_lvl3);
}

/* the barrier makes the table writes visible to the walker, and the isb makes the instructions after it use the new TLB */
static void aarch64_invalidate_all_tlbs(void)
{
	asm volatile("dsb ishst\n\ttlbi vmalle1\n\tdsb ish\n\tisb" : : : "memory");
}

void aarch64_enable_mmu(tgt_pg_tbl_t * const table)
{
	mem_t sctlr;
	asm volatile("mrs %[sctlr], sctlr_el1" : [sctlr]"=r" (sctlr));
	asm volatile(
			"dsb sy\n\t"
			"msr mair_el1, %[mair]\n\t"
			"msr tcr_el1, %[tcr]\n\t"
			"msr ttbr0_el1, %[ttbr0]\n\t"
			"msr ttbr1_el1, %[ttbr1]\n\t"
			"isb"
			:
			: [mair]"r" (AARCH64_MMU_MAIR_EL1),
			  [tcr]"r" (AARCH64_MMU_TCR_EL1),
			  [ttbr0]"r" ((mem_t)table),
			  [ttbr1]"r" ((mem_t)&window_lvl1)
			: "memory");
	aarch64_invalidate_all_tlbs();
	/* whatever the firmware left in the caches (the data may be dirty) goes before they are used */
	aarch64_cache_clean_invalidate_all();
	asm volatile("ic iallu\n\tdsb nsh\n\tisb" : : : "memory");
	const mem_t enabled = sctlr | AARCH64_MMU_SCTLR_M | AARCH64_MMU_SCTLR_CACHES | AARCH64_MMU_SCTLR_UCI;
	asm volatile("msr sctlr_el1, %[sctlr]\n\tisb" : : [sctlr]"r" (enabled) : "memory");
}

void aarch64_set_translation_table_base(tgt_pg_tbl_t * const table)
{
	/* the walker only sees the page table writes once they are complete, so they must be before the switch */
	asm volatile("dsb ishst\n\tmsr ttbr0_el1, %[base]\n\tisb" : : [base]"r" ((mem_t)table) : "memory");
	aarch64_invalidate_all_tlbs();
}

tgt_pg_tbl_t * aarch64_get_translation_table_base(void)
{
	mem_t ttbr;
	asm volatile("mrs %[ttbr], ttbr0_el1" : [ttbr]"=r" (ttbr));
	return (tgt_pg_tbl_t*)(ttbr & AARCH64_MMU_ADDRESS_MASK);
}

return_t aarch64_map_memory(
		mem_pool_info_t * const pool,
		tgt_pg_tbl_t * const table,
		const mem_section_t * const section)
{
	if (!table || !section)
	{
		return PARAMETERS_NULL;
	}
	const mem_t virt = mem_sec_get_virt_addr(section);
	const mem_t real = mem_sec_get_real_addr(section);
	const mem_t size = mem_sec_get_size(section);
	/* a page maps virt -> real with the same offset within the page */
	if (((virt ^ real) & AARCH64_MMU_PAGE_MASK) != 0 || !aarch64_mmu_is_physical_range(real, size))
	{
		return PARAMETERS_INVALID;
	}
	if (size == 0)
	{
		return NO_ERROR;
	}
	const uint64_t attributes = aarch64_mmu_attributes(
			mem_sec_get_mem_type(section),
			mem_sec_get_priv(section),
			mem_sec_get_access(section));
	if (is_debug_enabled(TARGET))
	{
		debug_print(TARGET, "MMU: [%s]: %P -> %P, %P bytes = %P\n", mem_sec_get_name(section), real, virt, size, attributes);
	}
	if (aarch64_mmu_is_window_range(virt, size))
	{
		return aarch64_map_window(virt, real, size, attributes);
	}
	if (!aarch64_mmu_is_user_range(virt, size))
	{
		return PARAMETERS_INVALID;
	}
	return aarch64_map_user(pool, table, virt, real, size, attributes);
}

void aarch64_unmap_memory(
		mem_pool_info_t * const pool,
		tgt_pg_tbl_t * const table,
		const mem_section_t * const section)
{
	const mem_t virt = section ? mem_sec_get_virt_addr(section) : 0;
	const mem_t size = section ? mem_sec_get_size(section) : 0;
	/* the window is shared by every process and lasts as long as the kernel, so a process doesn't unmap it */
	if (!table || !section || size == 0 || !aarch64_mmu_is_user_range(virt, size))
	{
		return;
	}
	if (aarch64_unmap_range(pool, table, virt & ~AARCH64_MMU_PAGE_MASK, virt + size) != NO_ERROR)
	{
		debug_prints(TARGET, "MMU: out of memory splitting a block, part of the region is still mapped\n");
	}
	aarch64_invalidate_all_tlbs();
}

tgt_pg_tbl_t * tgt_initialise_page_table(mem_pool_info_t * const pool)
{
	return aarch64_alloc_table(pool);
}

return_t tgt_map_memory(
		const process_t * const process,
		const mem_section_t * const section)
{
	if (!process || !section)
	{
		return PARAMETERS_INVALID;
	}
	mem_pool_info_t * const pool = process_get_mem_pool(process);
	tgt_pg_tbl_t * const table = process_get_page_table(process);
	if (aarch64_mmu_is_user_write_kernel_exec(mem_sec_get_priv(section), mem_sec_get_access(section)))
	{
		return aarch64_map_user_ram(pool, table, section);
	}
	return aarch64_map_memory(pool, table, section);
}

void tgt_unmap_memory(
		const process_t * const process,
		const mem_section_t * const section)
{
	if (process && section)
	{
		aarch64_unmap_memory(process_get_mem_pool(process), process_get_page_table(process), section);
	}
}

void tgt_leave_page_table(
		const process_t * const process,
		const process_t * const fallback)
{
	if (process && fallback && aarch64_get_translation_table_base() == process_get_page_table(process))
	{
		aarch64_set_translation_table_base(process_get_page_table(fallback));
	}
}

static return_t aarch64_map_user(
		mem_pool_info_t * const pool,
		tgt_pg_tbl_t * const table,
		const mem_t virt,
		const mem_t real,
		const mem_t size,
		const uint64_t attributes)
{
	const uint64_t end = (uint64_t)virt + size;
	const uint64_t first = virt & ~AARCH64_MMU_PAGE_MASK;
	uint64_t next_virt = first;
	mem_t next_real = real & ~AARCH64_MMU_PAGE_MASK;
	return_t ret = NO_ERROR;
	bool_t existing = false;
	while (next_virt < end && ret == NO_ERROR)
	{
		const bool_t block = aarch64_mmu_is_block_mappable(next_virt, next_real, end);
		if (block)
		{
			ret = aarch64_map_block(pool, table, next_virt, next_real, attributes, &existing);
		}
		else
		{
			ret = aarch64_map_page(pool, table, next_virt, next_real, attributes, &existing);
		}
		if (ret == NO_ERROR)
		{
			const mem_t step = block ? AARCH64_MMU_BLOCK_SIZE : MMU_PAGE_SIZE;
			next_virt += step;
			next_real += step;
		}
	}
	if (ret != NO_ERROR && !existing)
	{
		/*
		 * all or nothing: the blocks and pages mapped so far were whole, so unmapping them needs no allocation.
		 * If some were already mapped like this, which can't be told from the ones just made, they are all left.
		 */
		(void)aarch64_unmap_range(pool, table, first, next_virt);
	}
	aarch64_invalidate_all_tlbs();
	return ret;
}

/* every process maps the same page, so the new mapping is checked against the old before any of it is written */
static return_t aarch64_map_window(
		const mem_t virt,
		const mem_t real,
		const mem_t size,
		const uint64_t attributes)
{
	aarch64_link_window();
	const mem_t offset = virt & AARCH64_MMU_PAGE_MASK;
	const uint32_t first = aarch64_mmu_lvl3_index(virt);
	const uint32_t pages = (uint32_t)((offset + size + AARCH64_MMU_PAGE_MASK) / MMU_PAGE_SIZE);
	const mem_t first_real = real & ~AARCH64_MMU_PAGE_MASK;
	for (uint32_t page = 0 ; page < pages ; page++)
	{
		const uint64_t entry = window_lvl3.entry[first + page];
		if (entry != 0 && entry != aarch64_mmu_page_descriptor(first_real + ((mem_t)page * MMU_PAGE_SIZE), attributes))
		{
			return PARAMETERS_INVALID;
		}
	}
	for (uint32_t page = 0 ; page < pages ; page++)
	{
		window_lvl3.entry[first + page] = aarch64_mmu_page_descriptor(first_real + ((mem_t)page * MMU_PAGE_SIZE), attributes);
	}
	aarch64_invalidate_all_tlbs();
	return NO_ERROR;
}

static return_t aarch64_map_block(
		mem_pool_info_t * const pool,
		tgt_pg_tbl_t * const table,
		const uint64_t virt,
		const mem_t real,
		const uint64_t attributes,
		bool_t * const existing)
{
	tgt_pg_tbl_t * const lvl2 = aarch64_get_lvl2_table(pool, table, virt);
	if (!lvl2)
	{
		return OUT_OF_MEMORY;
	}
	uint64_t * const entry = &lvl2->entry[aarch64_mmu_lvl2_index(virt)];
	/* a table left behind when its pages were unmapped is no obstacle */
	if (aarch64_mmu_is_table(*entry) && aarch64_table_is_empty(aarch64_table_at(*entry)))
	{
		mem_free(pool, aarch64_table_at(*entry));
		*entry = 0;
	}
	return aarch64_set_entry(entry, aarch64_mmu_block_descriptor(real, attributes), existing);
}

static return_t aarch64_map_page(
		mem_pool_info_t * const pool,
		tgt_pg_tbl_t * const table,
		const uint64_t virt,
		const mem_t real,
		const uint64_t attributes,
		bool_t * const existing)
{
	tgt_pg_tbl_t * const lvl2 = aarch64_get_lvl2_table(pool, table, virt);
	if (!lvl2)
	{
		return OUT_OF_MEMORY;
	}
	uint64_t * const lvl2_entry = &lvl2->entry[aarch64_mmu_lvl2_index(virt)];
	/* part of a block that is already mapped */
	if (aarch64_mmu_is_block(*lvl2_entry))
	{
		return PARAMETERS_INVALID;
	}
	tgt_pg_tbl_t * const lvl3 = aarch64_next_table(pool, lvl2_entry);
	if (!lvl3)
	{
		return OUT_OF_MEMORY;
	}
	return aarch64_set_entry(&lvl3->entry[aarch64_mmu_lvl3_index(virt)], aarch64_mmu_page_descriptor(real, attributes), existing);
}

/* the table an empty or table entry leads to, made if the entry is empty; NULL if there is no memory (or it is a block) */
static tgt_pg_tbl_t * aarch64_next_table(
		mem_pool_info_t * const pool,
		uint64_t * const entry)
{
	if (*entry != 0)
	{
		return aarch64_table_at(*entry);
	}
	tgt_pg_tbl_t * const created = aarch64_alloc_table(pool);
	if (created)
	{
		*entry = aarch64_mmu_table_descriptor((mem_t)created);
	}
	return created;
}

/* replaces a 2MB block with a table of equivalent pages so part of it can be unmapped */
static bool_t aarch64_split_block(
		mem_pool_info_t * const pool,
		uint64_t * const entry)
{
	tgt_pg_tbl_t * const lvl3 = aarch64_alloc_table(pool);
	if (!lvl3)
	{
		return false;
	}
	const mem_t real = *entry & AARCH64_MMU_BLOCK_ADDRESS_MASK;
	const uint64_t attributes = aarch64_mmu_descriptor_attributes(*entry);
	for (uint32_t page = 0 ; page < AARCH64_TABLE_ENTRIES ; page++)
	{
		lvl3->entry[page] = aarch64_mmu_page_descriptor(real + ((mem_t)page * MMU_PAGE_SIZE), attributes);
	}
	*entry = aarch64_mmu_table_descriptor((mem_t)lvl3);
	return true;
}

/* unmaps what it can of the 2MB that holds virt, and returns where to carry on from */
static uint64_t aarch64_unmap_lvl2(
		mem_pool_info_t * const pool,
		tgt_pg_tbl_t * const lvl2,
		const uint64_t virt,
		const uint64_t end,
		return_t * const result)
{
	uint64_t * const entry = &lvl2->entry[aarch64_mmu_lvl2_index(virt)];
	const uint64_t block_start = virt & ~(AARCH64_MMU_BLOCK_SIZE - 1);
	const uint64_t next_block = block_start + AARCH64_MMU_BLOCK_SIZE;
	if (*entry == 0)
	{
		return next_block;
	}
	if (aarch64_mmu_is_block(*entry) && virt == block_start && next_block <= end)
	{
		/* the whole block is in the region */
		*entry = 0;
		return next_block;
	}
	if (aarch64_mmu_is_block(*entry) && !aarch64_split_block(pool, entry))
	{
		*result = OUT_OF_MEMORY;
		return next_block;
	}
	tgt_pg_tbl_t * const lvl3 = aarch64_table_at(*entry);
	if (lvl3)
	{
		lvl3->entry[aarch64_mmu_lvl3_index(virt)] = 0;
	}
	return virt + MMU_PAGE_SIZE;
}

/*
 * The caller invalidates the TLBs.
 * A block only partly in the range that can't be split is left mapped (clearing it
 * would unmap its neighbours) and OUT_OF_MEMORY is returned once the rest is unmapped.
 */
static return_t aarch64_unmap_range(
		mem_pool_info_t * const pool,
		tgt_pg_tbl_t * const table,
		const uint64_t start,
		const uint64_t end)
{
	return_t ret = NO_ERROR;
	uint64_t virt = start;
	while (virt < end)
	{
		tgt_pg_tbl_t * const lvl2 = aarch64_table_at(table->entry[aarch64_mmu_lvl1_index(virt)]);
		if (lvl2)
		{
			virt = aarch64_unmap_lvl2(pool, lvl2, virt, end, &ret);
		}
		else
		{
			virt = (virt & ~(AARCH64_MMU_LVL1_SIZE - 1)) + AARCH64_MMU_LVL1_SIZE;
		}
	}
	return ret;
}
