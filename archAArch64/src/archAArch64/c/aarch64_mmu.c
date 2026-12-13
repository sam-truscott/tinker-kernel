/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */

#include "aarch64.h"

#include "tgt.h"

/* stage 5: the MMU */

tgt_pg_tbl_t * tgt_initialise_page_table(mem_pool_info_t * const)
{
	aarch64_not_implemented(__func__);
}

return_t tgt_map_memory(
		const process_t * const,
		const mem_section_t * const)
{
	aarch64_not_implemented(__func__);
}

void tgt_unmap_memory(
		const process_t * const,
		const mem_section_t * const)
{
	aarch64_not_implemented(__func__);
}

void tgt_leave_page_table(
		const process_t * const,
		const process_t * const)
{
	aarch64_not_implemented(__func__);
}
