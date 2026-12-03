/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2013] Samuel Steven Truscott
 *  All Rights Reserved.
 */
#include "arm_mmu.h"
#include "tgt_types.h"
#include "utils/util_memset.h"
#include "console/print_out.h"

// http://www.embedded-bits.co.uk/2011/mmucode/
// http://www.slideshare.net/prabindh/enabling-two-level-translation-tables-in-armv7-mmu
// http://infocenter.arm.com/help/index.jsp?topic=/com.arm.doc.ddi0198e/ch03s06s01.html
// http://cfile9.uf.tistory.com/image/14626F354C57C985ABA951 <-- picture

#define DEFAULT_DOMAIN 0
#define ECC_OFF 0
#define DEFAULT_TEX 1

#define ARM_MMU_SECTION_SIZE (1 * 1024 * 1024)
#define ARM_MMU_SECTION_PAGES ((ARM_MMU_SECTION_SIZE / MMU_PAGE_SIZE) - 1)


#define NUM_L2_ENTRIES 256

/* PXN (privileged execute never) only exists from ARMv7, on ARMv6 the bits are should-be-zero */
#if __ARM_ARCH >= 7
#define ARM_PXN_SUPPORTED 1u
#else
#define ARM_PXN_SUPPORTED 0u
#endif
#define ARM_LVL1_SECTION_PXN 0x1u
#define ARM_LVL1_COARSE_PXN 0x4u
#define ARM_LVL1_SECTION_XN 0x10u

#pragma pack(push,1)
typedef enum arm_pg_tbl_lvl1_entry
{
	arm_pg_tbl_invalid_lvl1_entry = 0,
	arm_pg_tbl_second_level = 1,
	arm_pg_tbl_section = 2,
	arm_pg_tbl_reserved = 3
} arm_pg_tbl_lvl1_entry_t;

typedef enum arm_pg_tbl_lvl2_entry
{
	arm_pg_tbl_invalid_lvl2_entry = 0,
	arm_pg_tbl_64k_entry = 1,
	arm_pg_tbl_4k_execute_entry = 2,
	arm_pg_tbl_4k_no_execute_entry = 3
} arm_pg_tbl_lvl2_entry_t;

typedef enum arm_pg_tbl_lvl1_ng
{
	arm_pg_tbl_global = 0,
	arm_pg_tbl_process_specific = 1
} arm_pg_tbl_lvl1_ng_t;

typedef enum arm_pg_tbl_lvl1_type
{
	arm_pg_tbl_section_1mb = 0,
	arm_pg_tbl_super_section_16mb = 1
} arm_pg_tbl_lvl1_type_t ;

typedef enum arm_pg_tbl_lvl1_ns
{
	arm_pg_tbl_not_trust_zone = 0,
	arm_pg_tbl_trust_zone = 1
} arm_pg_tbl_lvl1_ns_t;

typedef enum arm_pg_tbl_lvl1_shared {
	arm_pg_tbl_not_shared = 0,
	arm_pg_tbl_shared = 1
} arm_pg_tbl_lvl1_shared_t;

typedef enum arm_pg_tbl_lvl1_apx {
	arm_pg_tbl_apx_off = 0,
	arm_pg_tbl_apx_set = 1
} arm_pg_tbl_lvl1_apx_t;

typedef enum arm_pg_tbl_lvl1_nx {
	arm_pg_tbl_execute = 0,
	arm_pg_tbl_never_execute = 1
} arm_pg_tbl_lvl1_nx_t;

typedef struct l2_tbl
{
	uint32_t l2_tbl[NUM_L2_ENTRIES];
} l2_tbl_t;
#pragma pack(pop)

#define PAGE_TABLE_ALIGNMENT 128 * 1024
#define PAGE_ENTRY_ALIGNMENT 4 * 1024
#define ARM_TTBR_BASE_MASK 0xFFFFC000u

#define ARM_SCTLR_MMU 0x1u
#define ARM_SCTLR_DCACHE 0x4u
#define ARM_SCTLR_ICACHE 0x1000u
/* selects the ARMv6 extended page table format used by this file */
#define ARM_SCTLR_XP 0x800000u

// mmu_privilege_t -> AP
static const uint8_t ap_bits[4] =
{
		0,	// MMU_NO_PRIVILEGE -> 0 (No Access)
		3,	// MMU_USER_ACCESS -> 3 (User & Kernel access)
		1, 	// MMU_KERNEL_ACCESS -> 1 (Kernel access)
		3	// MMU_ALL_ACCESS -> 3 (User & Kernel access)
};

#define ARM_GET_LVL1_SECTION_INDEX(v) \
	((v & 0xFFF00000u) >> 20)

#define ARM_GET_LVL2_PAGE_INDEX(v) \
	((v & 0x000FF000u) >> 12)

#define ARM_GET_LVL2_VIRT_ADDR(v) \
	(v & 0xFFFFF000u)

#define ARM_GET_LVL2_ENTRY(v, t) \
		&t->l2_tbl[ARM_GET_LVL2_PAGE_INDEX(v)];

static return_t arm_unmap_range(
		mem_pool_info_t * const pool,
		tgt_pg_tbl_t * const table,
		const uint64_t start,
		const uint64_t end);

static bool_t arm_lvl1_has_execute(const uint32_t lvl1);

static inline void arm_set_cp15_c1(const uint32_t sctlr)
{
	asm volatile("mcr p15, 0, %[sctlr], c1, c0, 0" :: [sctlr]"r" (sctlr) : "memory");
}

static inline void arm_set_translation_control(const uint32_t ctl)
{
	asm volatile("mcr p15, 0, %[ctl], c2, c0, 2" :: [ctl]"r" (ctl) : "memory");
}

static bool_t arm_lvl1_in_use(const uint32_t lvl1);

static bool_t arm_pxn_conflict(
		const uint32_t lvl1,
		const mmu_privilege_t priv,
		const mmu_access_t acc);

static void arm_release_stale_pxn(
		tgt_pg_tbl_t * const table,
		const uint64_t start,
		const uint64_t end);

static inline bool_t arm_is_executable(const mmu_access_t acc)
{
	return acc == MMU_READ_EXECUTE || acc == MMU_READ_WRITE_EXECUTE;
}

static inline bool_t arm_is_read_only(const mmu_access_t acc)
{
	return acc == MMU_READ_ONLY || acc == MMU_READ_EXECUTE;
}

static inline uint8_t arm_get_ap(
		const mmu_privilege_t priv,
		const mmu_access_t acc)
{
	return (acc == MMU_NO_ACCESS) ? 0 : ap_bits[priv];
}

/* the kernel runs this mapping, so the megabyte it is in can't be PXN */
static inline bool_t arm_is_kernel_executable(
		const mmu_privilege_t priv,
		const mmu_access_t acc)
{
	return arm_is_executable(acc) && priv != MMU_USER_ACCESS && priv != MMU_NO_PRIVILEGE;
}

/* only user mode runs this mapping, so the kernel is stopped from running it through PXN */
static inline bool_t arm_wants_pxn(
		const mmu_privilege_t priv,
		const mmu_access_t acc)
{
	return arm_is_executable(acc) && priv == MMU_USER_ACCESS;
}

static inline bool_t arm_lvl1_is_section(const uint32_t lvl1)
{
	/* bit 0 of a section is PXN so only bit 1 identifies it */
	return (lvl1 & 2u) != 0;
}

static inline bool_t arm_lvl1_has_pxn(const uint32_t lvl1)
{
	if (!ARM_PXN_SUPPORTED)
	{
		return false;
	}
	return (lvl1 & (arm_lvl1_is_section(lvl1) ? ARM_LVL1_SECTION_PXN : ARM_LVL1_COARSE_PXN)) != 0;
}

static inline uint32_t arm_generate_lvl1_course(
		const l2_tbl_t * const base,
		const uint8_t p,
		const uint8_t domain,
		const arm_pg_tbl_lvl1_ns_t ns,
		const bool_t pxn)
{
	uint32_t lvl1 = arm_pg_tbl_second_level;
	lvl1 += (pxn ? ARM_PXN_SUPPORTED : 0u) << 2;
	lvl1 += (ns << 3);
	lvl1 += (domain << 5);
	lvl1 += (p << 9);
	lvl1 += ((uint32_t)base & (0x3FFFFF << 10));
	return lvl1;
}

static inline uint32_t arm_generate_lvl1_section(
		const uint32_t real,
		const arm_pg_tbl_lvl1_ng_t ng,
		const arm_pg_tbl_lvl1_shared_t s,
		const arm_pg_tbl_lvl1_apx_t apx,
		const uint8_t tex,
		const uint8_t ap,
		const uint8_t p,
		const uint8_t domain,
		const arm_pg_tbl_lvl1_nx_t nx,
		const bool_t pxn,
		const bool_t cached,
		const bool_t buffered)
{
	uint32_t lvl1 = arm_pg_tbl_section;
	lvl1 += (pxn ? ARM_PXN_SUPPORTED : 0u);
	lvl1 += buffered << 2;
	lvl1 += cached << 3;
	lvl1 += nx << 4;
	lvl1 += domain << 5;
	lvl1 += p << 9;
	lvl1 += ap << 10;
	lvl1 += tex << 12;
	lvl1 += apx << 15;
	lvl1 += s << 16;
	lvl1 += ng << 17;
	lvl1 += ((uint32_t)real & 0xFFF00000u);
	return lvl1;
}

static inline uint32_t arm_generate_lvl2(
		const uint32_t real,
		const arm_pg_tbl_lvl1_ng_t ng,
		const arm_pg_tbl_lvl1_shared_t s,
		const arm_pg_tbl_lvl1_apx_t apx,
		const uint8_t tex,
		const uint8_t ap,
		const arm_pg_tbl_lvl1_nx_t nx,
		const bool_t cached,
		const bool_t buffered)
{
	uint32_t lvl2 = 0;
	lvl2 += (nx == arm_pg_tbl_never_execute) ? arm_pg_tbl_4k_no_execute_entry : arm_pg_tbl_4k_execute_entry;
	lvl2 += (buffered << 2);
	lvl2 += (cached << 3);
	lvl2 += (ap << 4);
	lvl2 += (tex << 6);
	lvl2 += (apx << 9);
	lvl2 += (s << 10);
	lvl2 += (ng << 11);
	lvl2 += ARM_GET_LVL2_VIRT_ADDR(real);
	return lvl2;
}

static l2_tbl_t * arm_alloc_lvl2_table(mem_pool_info_t * const pool)
{
	l2_tbl_t * const entry = mem_alloc_aligned(pool, sizeof(l2_tbl_t), PAGE_ENTRY_ALIGNMENT);
	if (entry)
	{
		util_memset(entry, 0, sizeof(l2_tbl_t));
	}
	return entry;
}

/* replace a 1MB section with a coarse table of equivalent 4K pages so part of it can be remapped */
static l2_tbl_t * arm_split_section(
		const uint16_t virt_section,
		mem_pool_info_t * const pool,
		tgt_pg_tbl_t * const table)
{
	l2_tbl_t * const entry = arm_alloc_lvl2_table(pool);
	if (!entry)
	{
		return NULL;
	}
	const uint32_t section = table->lvl1_entry[virt_section];
	const uint32_t real = section & 0xFFF00000u;
	for (uint32_t page = 0 ; page < NUM_L2_ENTRIES ; page++)
	{
		entry->l2_tbl[page] = arm_generate_lvl2(
				real + (page * MMU_PAGE_SIZE),
				(arm_pg_tbl_lvl1_ng_t)((section >> 17) & 1u),
				(arm_pg_tbl_lvl1_shared_t)((section >> 16) & 1u),
				(arm_pg_tbl_lvl1_apx_t)((section >> 15) & 1u),
				(uint8_t)((section >> 12) & 7u),
				(uint8_t)((section >> 10) & 3u),
				(arm_pg_tbl_lvl1_nx_t)((section & ARM_LVL1_SECTION_XN) != 0),
				(section >> 3) & 1u,
				(section >> 2) & 1u);
	}
	table->lvl1_entry[virt_section] = arm_generate_lvl1_course(
			entry,
			(uint8_t)((section >> 9) & 1u),
			(uint8_t)((section >> 5) & 0xFu),
			arm_pg_tbl_not_trust_zone,
			arm_lvl1_has_pxn(section));
	return entry;
}

static l2_tbl_t * arm_get_lvl2_table(
		const uint32_t virtual,
		const bool_t create_if_missing,
		mem_pool_info_t * const pool,
		tgt_pg_tbl_t * const table)
{
	l2_tbl_t * entry = NULL;
	if (table)
	{
		const uint16_t virt_section = ARM_GET_LVL1_SECTION_INDEX(virtual);
		const uint32_t lvl1 = table->lvl1_entry[virt_section];
		if (arm_lvl1_is_section(lvl1))
		{
			if (create_if_missing)
			{
				entry = arm_split_section(virt_section, pool, table);
			}
		}
		else if ((lvl1 & 3u) == arm_pg_tbl_second_level)
		{
			entry = (l2_tbl_t*)(lvl1 & 0xFFFFFC00u);
		}
		else if (lvl1 == 0 && create_if_missing)
		{
			entry = arm_alloc_lvl2_table(pool);
			if (entry)
			{
				table->lvl1_entry[virt_section] = arm_generate_lvl1_course(
						entry,
						ECC_OFF,
						DEFAULT_DOMAIN,
						arm_pg_tbl_not_trust_zone,
						false);
			}
		}
	}
	return entry;
}

static bool_t arm_is_1mb_section(
		const uint32_t virt,
		const uint32_t real,
		const uint64_t end)
{
	// a section maps the real address rounded down to 1MB, so both must be aligned
	return ((virt % ARM_MMU_SECTION_SIZE) == 0)
			&& ((real % ARM_MMU_SECTION_SIZE) == 0)
			&& ((end - virt) >= ARM_MMU_SECTION_SIZE);
}

tgt_pg_tbl_t * tgt_initialise_page_table(mem_pool_info_t * const pool)
{
	tgt_pg_tbl_t * const table = (tgt_pg_tbl_t*)mem_alloc_aligned(pool, PAGE_TABLE_SIZE, PAGE_TABLE_ALIGNMENT);
	if (table)
	{
		util_memset(table, 0, PAGE_TABLE_SIZE);
	}
	return table;
}

static return_t arm_map_section(
		const mem_section_t * const section,
		const uint32_t virt,
		const uint32_t real,
		tgt_pg_tbl_t* const table)
{
	const mmu_memory_t mem_type = mem_sec_get_mem_type(section);
	const mmu_privilege_t priv = mem_sec_get_priv(section);
	const mmu_access_t acc = mem_sec_get_access(section);
	const uint32_t entry = arm_generate_lvl1_section(
			real,
			arm_pg_tbl_process_specific,
			arm_pg_tbl_not_shared,
			arm_is_read_only(acc),
			DEFAULT_TEX,
			arm_get_ap(priv, acc),
			ECC_OFF,
			DEFAULT_DOMAIN,
			arm_is_executable(acc) ? arm_pg_tbl_execute : arm_pg_tbl_never_execute,
			arm_wants_pxn(priv, acc),
			(mem_type == MMU_RANDOM_ACCESS_MEMORY),
			(mem_type == MMU_RANDOM_ACCESS_MEMORY));
	const uint32_t previous = table->lvl1_entry[ARM_GET_LVL1_SECTION_INDEX(virt)];
	/* replacing a megabyte would silently drop what is mapped in it */
	if (previous != entry && arm_lvl1_in_use(previous))
	{
		return PARAMETERS_INVALID;
	}
	table->lvl1_entry[ARM_GET_LVL1_SECTION_INDEX(virt)] = entry;
	if (is_debug_enabled(TARGET))
	{
		debug_print(TARGET, "MMU: S [%s]: %8x -> %8x: %8x = %8x\n",
				mem_sec_get_name(section),
				real,
				virt,
				ARM_GET_LVL1_SECTION_INDEX(virt),
				table->lvl1_entry[ARM_GET_LVL1_SECTION_INDEX(virt)]);
	}
	return NO_ERROR;
}

static return_t arm_map_page(
		const mem_section_t * const section,
		mem_pool_info_t * const pool,
		tgt_pg_tbl_t * const table,
		const uint32_t virt,
		const uint32_t real)
{
	const mmu_privilege_t priv = mem_sec_get_priv(section);
	const mmu_access_t acc = mem_sec_get_access(section);
	const uint16_t virt_section = ARM_GET_LVL1_SECTION_INDEX(virt);
	if (arm_pxn_conflict(table->lvl1_entry[virt_section], priv, acc))
	{
		return PARAMETERS_INVALID;
	}
	l2_tbl_t * const lvl2_tbl = arm_get_lvl2_table(virt, true, pool, table);
	if (!lvl2_tbl)
	{
		return OUT_OF_MEMORY;
	}
	uint32_t * const lvl2_entry = ARM_GET_LVL2_ENTRY(virt, lvl2_tbl);
	const mmu_memory_t mem_type = mem_sec_get_mem_type(section);
	*lvl2_entry = arm_generate_lvl2(
			real,
			arm_pg_tbl_process_specific,
			arm_pg_tbl_not_shared,
			arm_is_read_only(acc),
			DEFAULT_TEX,
			arm_get_ap(priv, acc),
			arm_is_executable(acc) ? arm_pg_tbl_execute : arm_pg_tbl_never_execute,
			(mem_type == MMU_RANDOM_ACCESS_MEMORY),
			(mem_type == MMU_RANDOM_ACCESS_MEMORY));
	if (arm_wants_pxn(priv, acc))
	{
		/* PXN covers the whole megabyte the coarse table is for */
		table->lvl1_entry[virt_section] |= (ARM_PXN_SUPPORTED * ARM_LVL1_COARSE_PXN);
	}
	if (is_debug_enabled(TARGET))
	{
		debug_print(TARGET, "MMU: P [%s]: %8x -> %8x: %8x = %8x\n", mem_sec_get_name(section), real, virt, lvl2_entry, *lvl2_entry);
	}
	return NO_ERROR;
}

return_t arm_map_memory(
		mem_pool_info_t * const pool,
		tgt_pg_tbl_t * const table,
		const mem_section_t * const section)
{
	if (!table || !section)
	{
		return PARAMETERS_NULL;
	}
	const uint32_t vstart = mem_sec_get_virt_addr(section);
	const uint32_t rstart = mem_sec_get_real_addr(section);
	// a page maps virt -> real with the same offset within the page
	if (((vstart ^ rstart) & (MMU_PAGE_SIZE - 1)) != 0)
	{
		return PARAMETERS_INVALID;
	}
	const uint64_t end = (uint64_t)vstart + mem_sec_get_size(section);
	const uint64_t first = vstart & ~(MMU_PAGE_SIZE - 1);
	uint64_t virt = first;
	uint32_t real = rstart & ~(MMU_PAGE_SIZE - 1);
	return_t ret = NO_ERROR;
	while (virt < end && ret == NO_ERROR)
	{
		if (arm_is_1mb_section((uint32_t)virt, real, end))
		{
			ret = arm_map_section(section, (uint32_t)virt, real, table);
			if (ret == NO_ERROR)
			{
				virt += ARM_MMU_SECTION_SIZE;
				real += ARM_MMU_SECTION_SIZE;
			}
		}
		else
		{
			ret = arm_map_page(section, pool, table, (uint32_t)virt, real);
			if (ret == NO_ERROR)
			{
				virt += MMU_PAGE_SIZE;
				real += MMU_PAGE_SIZE;
			}
		}
	}
	if (ret != NO_ERROR)
	{
		/* all or nothing: the pages mapped so far were split out, so unmapping them needs no allocation */
		(void)arm_unmap_range(pool, table, first, virt);
	}
	arm_invalidate_all_tlbs();
	return ret;
}

void arm_unmap_memory(
		mem_pool_info_t * const pool,
		tgt_pg_tbl_t * const table,
		const mem_section_t * const section)
{
	if (table && section)
	{
		const uint32_t vstart = mem_sec_get_virt_addr(section);
		if (arm_unmap_range(
				pool,
				table,
				vstart & ~(MMU_PAGE_SIZE - 1),
				(uint64_t)vstart + mem_sec_get_size(section)) != NO_ERROR)
		{
			debug_prints(TARGET, "MMU: out of memory splitting a section, part of the region is still mapped\n");
		}
		arm_invalidate_all_tlbs();
	}
}

void arm_print_page_table(tgt_pg_tbl_t * const table)
{
	if (is_debug_enabled(TARGET))
	{
		debug_prints(TARGET, "Print page table\n");
	}
	for (uint16_t section = 0 ; section < NUM_L1_ENTRIES ; section++)
	{
		if (arm_lvl1_is_section(table->lvl1_entry[section]))
		{
			if (is_debug_enabled(TARGET))
			{
				debug_print(TARGET, "%d: Section entry\n", section);
			}
		}
		else if ((table->lvl1_entry[section] & 1) == 1)
		{
			if (is_debug_enabled(TARGET))
			{
				debug_print(TARGET, "%d: Course table\n", section);
			}
			l2_tbl_t * const lvl2 = arm_get_lvl2_table(
					section * ARM_MMU_SECTION_SIZE,
					false,
					NULL,
					table);
			for (uint16_t page = 0 ; page < NUM_L2_ENTRIES ; page++)
			{
				/* bit 0 of a 4K entry is XN, so only bit 1 tells it from a 64K entry */
				if ((lvl2->l2_tbl[page] & 2) == 2)
				{
					if (is_debug_enabled(TARGET))
					{
						debug_print(TARGET, "%x -> %x (c=%d, b=%d, ap=%d, tex=%d)\n",
								(section * ARM_MMU_SECTION_SIZE) + (page * MMU_PAGE_SIZE),
								lvl2->l2_tbl[page] & 0xFFFFF000,
								(lvl2->l2_tbl[page] & 0x4) >> 2,
								(lvl2->l2_tbl[page] & 0x8) >> 3,
								(lvl2->l2_tbl[page] & 0x30) >> 4,
								(lvl2->l2_tbl[page] >> 6) & 0x7);
					}
				}
				else if ((lvl2->l2_tbl[page] & 1) == 1)
				{
					debug_prints(TARGET, "64K entry\n");
				}
			}
		}
	}
}

/*
 * PXN is per megabyte, so it can't be set where the kernel runs code and
 * a megabyte with code the kernel runs can't be given PXN for user-only code
 */
static bool_t arm_pxn_conflict(
		const uint32_t lvl1,
		const mmu_privilege_t priv,
		const mmu_access_t acc)
{
	if (!ARM_PXN_SUPPORTED)
	{
		return false;
	}
	if (arm_is_kernel_executable(priv, acc))
	{
		return arm_lvl1_has_pxn(lvl1);
	}
	return arm_wants_pxn(priv, acc)
			&& lvl1 != 0
			&& !arm_lvl1_has_pxn(lvl1)
			&& arm_lvl1_has_execute(lvl1);
}

/* an empty coarse table, left behind when its pages were unmapped, is not in use */
static bool_t arm_lvl1_in_use(const uint32_t lvl1)
{
	if (arm_lvl1_is_section(lvl1))
	{
		return true;
	}
	if ((lvl1 & 3u) != arm_pg_tbl_second_level)
	{
		return false;
	}
	const l2_tbl_t * const lvl2 = (const l2_tbl_t*)(lvl1 & 0xFFFFFC00u);
	for (uint32_t page = 0 ; page < NUM_L2_ENTRIES ; page++)
	{
		if (lvl2->l2_tbl[page] != 0)
		{
			return true;
		}
	}
	return false;
}

/* PXN is only ever set for user-only code, so a table with no executable pages left no longer needs it */
static void arm_release_stale_pxn(
		tgt_pg_tbl_t * const table,
		const uint64_t start,
		const uint64_t end)
{
	if (!ARM_PXN_SUPPORTED || end <= start)
	{
		return;
	}
	const uint64_t last = (end - 1) / ARM_MMU_SECTION_SIZE;
	for (uint64_t index = start / ARM_MMU_SECTION_SIZE ; index <= last && index < NUM_L1_ENTRIES ; index++)
	{
		const uint32_t lvl1 = table->lvl1_entry[index];
		if (!arm_lvl1_is_section(lvl1) && arm_lvl1_has_pxn(lvl1) && !arm_lvl1_has_execute(lvl1))
		{
			table->lvl1_entry[index] = lvl1 & ~ARM_LVL1_COARSE_PXN;
		}
	}
}

static bool_t arm_lvl1_has_execute(const uint32_t lvl1)
{
	if (arm_lvl1_is_section(lvl1))
	{
		return (lvl1 & ARM_LVL1_SECTION_XN) == 0;
	}
	if ((lvl1 & 3u) != arm_pg_tbl_second_level)
	{
		return false;
	}
	const l2_tbl_t * const lvl2 = (const l2_tbl_t*)(lvl1 & 0xFFFFFC00u);
	for (uint32_t page = 0 ; page < NUM_L2_ENTRIES ; page++)
	{
		if ((lvl2->l2_tbl[page] & 3u) == arm_pg_tbl_4k_execute_entry)
		{
			return true;
		}
	}
	return false;
}

/*
 * The caller invalidates the TLBs.
 * A section only partly in the range that can't be split is left mapped (clearing it
 * would unmap its neighbours) and OUT_OF_MEMORY is returned once the rest is unmapped.
 */
static return_t arm_unmap_range(
		mem_pool_info_t * const pool,
		tgt_pg_tbl_t * const table,
		const uint64_t start,
		const uint64_t end)
{
	return_t ret = NO_ERROR;
	uint64_t virt = start;
	while (virt < end)
	{
		const uint16_t virt_section = ARM_GET_LVL1_SECTION_INDEX((uint32_t)virt);
		const uint32_t lvl1 = table->lvl1_entry[virt_section];
		const uint64_t next_section = (virt & ~(uint64_t)(ARM_MMU_SECTION_SIZE - 1)) + ARM_MMU_SECTION_SIZE;
		const bool_t is_section = arm_lvl1_is_section(lvl1);
		if (lvl1 == 0)
		{
			virt = next_section;
		}
		else if (is_section && (next_section - virt) == ARM_MMU_SECTION_SIZE && next_section <= end)
		{
			// the whole section is in the region
			table->lvl1_entry[virt_section] = 0;
			virt = next_section;
		}
		else if (is_section && !arm_split_section(virt_section, pool, table))
		{
			ret = OUT_OF_MEMORY;
			virt = next_section;
		}
		else
		{
			l2_tbl_t * const lvl2_tbl = arm_get_lvl2_table((uint32_t)virt, false, pool, table);
			if (lvl2_tbl)
			{
				lvl2_tbl->l2_tbl[ARM_GET_LVL2_PAGE_INDEX((uint32_t)virt)] = 0;
			}
			virt += MMU_PAGE_SIZE;
		}
	}
	arm_release_stale_pxn(table, start, end);
	return ret;
}

void arm_invalidate_all_tlbs(void)
{
	const uint32_t zero = 0;
	asm volatile(
			"mcr p15, 0, %[zero], c8, c5, 0\n\t"	/* instruction */
			"mcr p15, 0, %[zero], c8, c6, 0\n\t"	/* data */
			"mcr p15, 0, %[zero], c8, c7, 0"		/* unified */
			:: [zero]"r" (zero) : "memory");
}

void arm_disable_mmu(void)
{
	arm_set_cp15_c1(arm_get_cp15_c1() & ~(ARM_SCTLR_MMU | ARM_SCTLR_DCACHE | ARM_SCTLR_ICACHE));
}

void arm_enable_mmu(const bool_t cache)
{
	// the domain access register is set by the caller (client mode, so AP bits apply)
	const uint32_t caches = cache ? (ARM_SCTLR_DCACHE | ARM_SCTLR_ICACHE) : 0u;
	arm_set_cp15_c1(arm_get_cp15_c1() | ARM_SCTLR_XP | ARM_SCTLR_MMU | caches);
}

void arm_set_domain_access_register(const uint32_t dar)
{
	asm volatile("mcr p15, 0, %[dar], c3, c0, 0" :: [dar]"r" (dar) : "memory");
}

void arm_set_translation_table_base(tgt_pg_tbl_t * const base)
{
	/* the memory clobber makes the page table writes land before the switch */
	asm volatile("mcr p15, 0, %[base], c2, c0, 0" :: [base]"r" (base) : "memory");
	arm_set_translation_control(0);
}

tgt_pg_tbl_t * arm_get_translation_table_base(void)
{
	uint32_t ttbr;
	asm volatile("mrc p15, 0, %[ttbr], c2, c0, 0" : [ttbr]"=r" (ttbr));
	return (tgt_pg_tbl_t*)(ttbr & ARM_TTBR_BASE_MASK);
}

uint32_t arm_get_cp15_c1(void)
{
	uint32_t r;
	asm volatile("mrc p15, 0, %[ps], c1, c0, 0" : [ps]"=r" (r));
	return r;
}

uint32_t arm_get_data_fault_address(void)
{
	uint32_t r;
	asm volatile("mrc p15, 0, %[far], c6, c0, 0" : [far]"=r" (r));
	return r;
}

uint32_t arm_get_data_fault_status(void)
{
	uint32_t r;
	asm volatile("mrc p15, 0, %[fsr], c5, c0, 0" : [fsr]"=r" (r));
	return r;
}

uint32_t arm_get_instruction_fault_status(void)
{
	uint32_t status;
	asm volatile("mrc p15, 0, %[fsr], c5, c0, 1" : [fsr]"=r" (status));
	return status;
}
