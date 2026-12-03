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

#endif /* LOADER_ACCESS_H_ */
