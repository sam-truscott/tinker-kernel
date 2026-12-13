/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */

#ifndef ARCH_ARM_MMU_ARM_MMU_MEMORY_H_
#define ARCH_ARM_MMU_ARM_MMU_MEMORY_H_

#include "tgt_types.h"
#include "memory/mem_section.h"

/* the TEX, C and B bits of a page table entry (ARMv6 and ARMv7 with the TEX remap off) */
#define ARM_MMU_TEX_STRONGLY_ORDERED 0u
#define ARM_MMU_TEX_NORMAL 1u

typedef struct
{
	uint8_t tex;
	bool_t cached;
	bool_t buffered;
} arm_mmu_memory_attr_t;

/*
 * RAM is normal write-back memory. Peripherals are shared device memory (TEX 0, C 0, B 1) so
 * accesses stay in order and aren't merged or repeated; the default is strongly ordered, the safest
 */
static inline void arm_mmu_memory_attr(
		const mmu_memory_t type,
		arm_mmu_memory_attr_t * const attr)
{
	switch (type)
	{
	case MMU_RANDOM_ACCESS_MEMORY:
		attr->tex = ARM_MMU_TEX_NORMAL;
		attr->cached = true;
		attr->buffered = true;
		break;
	case MMU_DEVICE_MEMORY:
		attr->tex = ARM_MMU_TEX_STRONGLY_ORDERED;
		attr->cached = false;
		attr->buffered = true;
		break;
	default:
		attr->tex = ARM_MMU_TEX_STRONGLY_ORDERED;
		attr->cached = false;
		attr->buffered = false;
		break;
	}
}

#endif /* ARCH_ARM_MMU_ARM_MMU_MEMORY_H_ */
