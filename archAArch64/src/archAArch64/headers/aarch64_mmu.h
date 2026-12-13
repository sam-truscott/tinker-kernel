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

void aarch64_invalidate_all_tlbs(void);

/*
 * Sets MAIR_EL1, TCR_EL1, TTBR0 to the table and TTBR1 to the kernel-only window's table, then turns the MMU on
 * with the caches as they are. The code that is running must be mapped at the address it is running from.
 */
void aarch64_enable_mmu(tgt_pg_tbl_t * const table);

/* switches the process's address space: the TLB entries are process specific so they are all invalidated */
void aarch64_set_translation_table_base(tgt_pg_tbl_t * const table);

tgt_pg_tbl_t * aarch64_get_translation_table_base(void);

/*
 * Maps the section into the table, using 2MB blocks where the addresses allow and pages otherwise, and
 * unmapping what it mapped if it fails. Mapping over a different mapping is refused. A section in the
 * kernel-only window at the top of the address space goes into the one table every process shares.
 */
return_t aarch64_map_memory(
		mem_pool_info_t * const pool,
		tgt_pg_tbl_t * const table,
		const mem_section_t * const section);

/* splitting a block that is only partly in the section needs memory from the pool, so this can leave part of it mapped */
void aarch64_unmap_memory(
		mem_pool_info_t * const pool,
		tgt_pg_tbl_t * const table,
		const mem_section_t * const section);

#endif /* AARCH64_MMU_H_ */
