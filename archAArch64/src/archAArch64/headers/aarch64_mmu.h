/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */

#ifndef AARCH64_MMU_H_
#define AARCH64_MMU_H_

#include "tgt_mem.h"
#include "memory/mem_section.h"
#include "tinker_api_errors.h"

/*
 * Sets MAIR_EL1, TCR_EL1, TTBR0 to the table and TTBR1 to the kernel-only window's table, then turns the MMU on
 * and the data and instruction caches on, after cleaning and invalidating whatever the firmware left in them. The
 * code that is running must be mapped at the address it is running from.
 */
void aarch64_enable_mmu(tgt_pg_tbl_t * const table);

/* switches the process's address space: the TLB entries are process specific so they are all invalidated */
void aarch64_set_translation_table_base(tgt_pg_tbl_t * const table);

tgt_pg_tbl_t * aarch64_get_translation_table_base(void);

/*
 * Maps the section into the table, using 2MB blocks where the addresses allow and pages otherwise, and
 * unmapping what it mapped if it fails. Mapping over a different mapping is refused, but the same one is fine
 * (and then a failure leaves everything mapped, as the new entries can't be told from the old). A section in the
 * kernel-only window at the top of the address space goes into the one table every process shares.
 */
return_t aarch64_map_memory(
		mem_pool_info_t * const pool,
		tgt_pg_tbl_t * const table,
		const mem_section_t * const section);

/*
 * Maps a section that is open to user and kernel and executable (aarch64_mmu_is_user_write_kernel_exec) as above:
 * the kernel's code and the system call API are read-execute, the rest read-write and not executable.
 */
return_t aarch64_map_user_ram(
		mem_pool_info_t * const pool,
		tgt_pg_tbl_t * const table,
		const mem_section_t * const section);

/*
 * Unmaps whatever is in the section's range, whether the section mapped it or not (so cleaning up after a map that was
 * refused unmaps the mapping in the way). Splitting a block that is only partly in the range needs memory from the pool,
 * so this can leave part of it mapped.
 */
void aarch64_unmap_memory(
		mem_pool_info_t * const pool,
		tgt_pg_tbl_t * const table,
		const mem_section_t * const section);

#endif /* AARCH64_MMU_H_ */
