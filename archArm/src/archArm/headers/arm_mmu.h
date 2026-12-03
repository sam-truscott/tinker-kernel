/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2013] Samuel Steven Truscott
 *  All Rights Reserved.
 */

#ifndef ARCH_ARM_ARM_MMU_H_
#define ARCH_ARM_ARM_MMU_H_

#include "tgt_mem.h"
#include "memory/mem_section.h"
#include "tinker_api_errors.h"

#define ARM_DACR_CLIENT(domain) (1u << ((domain) * 2))

void arm_print_page_table(tgt_pg_tbl_t * const base);

void arm_invalidate_all_tlbs(void);

void arm_disable_mmu(void);

void arm_enable_mmu(const bool_t cache);

uint32_t arm_get_cp15_c1(void);

uint32_t arm_get_data_fault_address(void);

uint32_t arm_get_data_fault_status(void);

uint32_t arm_get_instruction_fault_status(void);

void arm_set_domain_access_register(const uint32_t dar);

void arm_set_translation_table_base(tgt_pg_tbl_t * const base);

tgt_pg_tbl_t * arm_get_translation_table_base(void);

return_t arm_map_memory(
		mem_pool_info_t * const pool,
		tgt_pg_tbl_t * const table,
		const mem_section_t * const section);

void arm_unmap_memory(
		mem_pool_info_t * const pool,
		tgt_pg_tbl_t * const table,
		const mem_section_t * const section);

#endif /* ARCH_ARM_ARM_MMU_H_ */
