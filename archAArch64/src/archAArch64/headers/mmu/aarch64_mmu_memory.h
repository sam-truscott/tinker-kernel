/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */

#ifndef ARCH_AARCH64_MMU_AARCH64_MMU_MEMORY_H_
#define ARCH_AARCH64_MMU_AARCH64_MMU_MEMORY_H_

#include "tgt_types.h"
#include "memory/mem_section.h"

/*
 * 4KB granule, 39 bit virtual addresses and three levels. A level 1 entry covers 1GB and is always a table, a
 * level 2 entry covers 2MB and is a table or a block, and a level 3 entry is a 4KB page.
 * TTBR0 translates the lower 512GB, which is each process's own address space, and TTBR1 the top 512GB.
 */
#define AARCH64_MMU_VA_BITS 39u
#define AARCH64_MMU_VA_LIMIT (1ull << AARCH64_MMU_VA_BITS)
#define AARCH64_MMU_PA_LIMIT (1ull << 32)
#define AARCH64_MMU_INDEX_MASK 0x1FFu
#define AARCH64_MMU_LVL1_SHIFT 30u
#define AARCH64_MMU_LVL2_SHIFT 21u
#define AARCH64_MMU_LVL3_SHIFT 12u
#define AARCH64_MMU_LVL1_SIZE (1ull << AARCH64_MMU_LVL1_SHIFT)
#define AARCH64_MMU_BLOCK_SIZE (1ull << AARCH64_MMU_LVL2_SHIFT)

/*
 * The only part of the TTBR1 half the kernel uses is this window at the very top, which holds the vector page.
 * The kernel itself runs from its physical addresses, identity mapped in every process's table.
 */
#define AARCH64_MMU_WINDOW_SIZE AARCH64_MMU_BLOCK_SIZE
#define AARCH64_MMU_WINDOW_START (0ull - AARCH64_MMU_WINDOW_SIZE)

/* the type of an entry is in its bottom two bits; at level 3 only a page (3) is valid */
#define AARCH64_MMU_TYPE_MASK 0x3ull
#define AARCH64_MMU_TYPE_BLOCK 0x1ull
#define AARCH64_MMU_TYPE_TABLE_OR_PAGE 0x3ull
#define AARCH64_MMU_ADDRESS_MASK 0x0000FFFFFFFFF000ull
#define AARCH64_MMU_BLOCK_ADDRESS_MASK 0x0000FFFFFFE00000ull

#define AARCH64_MMU_ATTR_INDEX_SHIFT 2u
#define AARCH64_MMU_AP_SHIFT 6u
#define AARCH64_MMU_SH_SHIFT 8u
#define AARCH64_MMU_AF (1ull << 10)
#define AARCH64_MMU_NG (1ull << 11)
#define AARCH64_MMU_PXN (1ull << 53)
#define AARCH64_MMU_UXN (1ull << 54)

/* MAIR_EL1 holds one device and one normal memory attribute, which a descriptor picks by its index */
#define AARCH64_MMU_ATTR_DEVICE 0u
#define AARCH64_MMU_ATTR_NORMAL 1u
#define AARCH64_MMU_MAIR_DEVICE 0x04ull /* device-nGnRE */
#define AARCH64_MMU_MAIR_NORMAL 0xFFull /* write-back, read and write allocate */
#define AARCH64_MMU_MAIR_EL1 \
	((AARCH64_MMU_MAIR_DEVICE << (8u * AARCH64_MMU_ATTR_DEVICE)) | (AARCH64_MMU_MAIR_NORMAL << (8u * AARCH64_MMU_ATTR_NORMAL)))

#define AARCH64_MMU_SH_OUTER 2ull
#define AARCH64_MMU_SH_INNER 3ull

/* AP[2:1] */
#define AARCH64_MMU_AP_EL1_RW 0ull
#define AARCH64_MMU_AP_ALL_RW 1ull
#define AARCH64_MMU_AP_EL1_RO 2ull
#define AARCH64_MMU_AP_ALL_RO 3ull

/*
 * TCR_EL1: a 39 bit address space for both halves, 4KB granules (TG1 is encoded differently from TG0) and 32 bit
 * physical addresses (IPS 0), which covers all the RAM and peripherals mapped so far. The table walks are
 * write-back cacheable and inner shareable, as the tables are ordinary RAM written through the data cache: the walker
 * sees them without any cache maintenance, only a barrier after they are written.
 */
#define AARCH64_MMU_TCR_WALK_WB 1ull /* IRGN and ORGN: write-back, read and write allocate */
#define AARCH64_MMU_TCR_T0SZ (64ull - AARCH64_MMU_VA_BITS)
#define AARCH64_MMU_TCR_IRGN0_WB (AARCH64_MMU_TCR_WALK_WB << 8)
#define AARCH64_MMU_TCR_ORGN0_WB (AARCH64_MMU_TCR_WALK_WB << 10)
#define AARCH64_MMU_TCR_SH0_INNER (AARCH64_MMU_SH_INNER << 12)
#define AARCH64_MMU_TCR_T1SZ ((64ull - AARCH64_MMU_VA_BITS) << 16)
#define AARCH64_MMU_TCR_IRGN1_WB (AARCH64_MMU_TCR_WALK_WB << 24)
#define AARCH64_MMU_TCR_ORGN1_WB (AARCH64_MMU_TCR_WALK_WB << 26)
#define AARCH64_MMU_TCR_SH1_INNER (AARCH64_MMU_SH_INNER << 28)
#define AARCH64_MMU_TCR_TG1_4KB (2ull << 30)
#define AARCH64_MMU_TCR_WALKS \
	(AARCH64_MMU_TCR_IRGN0_WB | AARCH64_MMU_TCR_ORGN0_WB | AARCH64_MMU_TCR_SH0_INNER \
	| AARCH64_MMU_TCR_IRGN1_WB | AARCH64_MMU_TCR_ORGN1_WB | AARCH64_MMU_TCR_SH1_INNER)
#define AARCH64_MMU_TCR_EL1 \
	(AARCH64_MMU_TCR_T0SZ | AARCH64_MMU_TCR_T1SZ | AARCH64_MMU_TCR_TG1_4KB | AARCH64_MMU_TCR_WALKS)

#define AARCH64_MMU_SCTLR_M 0x1ull
/* data accesses and instruction fetches may be cached (the page's attributes still decide whether they are) */
#define AARCH64_MMU_SCTLR_C 0x4ull
#define AARCH64_MMU_SCTLR_I 0x1000ull
#define AARCH64_MMU_SCTLR_CACHES (AARCH64_MMU_SCTLR_C | AARCH64_MMU_SCTLR_I)
/* EL0 may clean and invalidate by address: DC CVAU and IC IVAU, to run code it wrote (DC CVAC and CIVAC are allowed with them) */
#define AARCH64_MMU_SCTLR_UCI (1ull << 26)

/*
 * RAM is normal memory. Peripherals are device memory so accesses stay in order and aren't merged or repeated,
 * and so is anything unknown, as the safest choice.
 */
static inline uint64_t aarch64_mmu_memory_attr(const mmu_memory_t type)
{
	switch (type)
	{
	case MMU_RANDOM_ACCESS_MEMORY:
		return (AARCH64_MMU_ATTR_NORMAL << AARCH64_MMU_ATTR_INDEX_SHIFT) | (AARCH64_MMU_SH_INNER << AARCH64_MMU_SH_SHIFT);
	case MMU_DEVICE_MEMORY:
	default:
		return (AARCH64_MMU_ATTR_DEVICE << AARCH64_MMU_ATTR_INDEX_SHIFT) | (AARCH64_MMU_SH_OUTER << AARCH64_MMU_SH_SHIFT);
	}
}

static inline bool_t aarch64_mmu_is_executable(const mmu_access_t acc)
{
	return acc == MMU_READ_EXECUTE || acc == MMU_READ_WRITE_EXECUTE;
}

static inline bool_t aarch64_mmu_is_read_only(const mmu_access_t acc)
{
	return acc == MMU_READ_ONLY || acc == MMU_READ_EXECUTE;
}

/* the kernel (EL1) can use everything but pages with no privilege, and user mode (EL0) what is given to the user */
static inline bool_t aarch64_mmu_is_user_accessible(const mmu_privilege_t priv)
{
	return priv == MMU_USER_ACCESS || priv == MMU_ALL_ACCESS;
}

static inline uint64_t aarch64_mmu_access_permission(
		const mmu_privilege_t priv,
		const mmu_access_t acc)
{
	const bool_t read_only = aarch64_mmu_is_read_only(acc);
	if (aarch64_mmu_is_user_accessible(priv))
	{
		return read_only ? AARCH64_MMU_AP_ALL_RO : AARCH64_MMU_AP_ALL_RW;
	}
	return read_only ? AARCH64_MMU_AP_EL1_RO : AARCH64_MMU_AP_EL1_RW;
}

/*
 * The permission model of the 32 bit port: user-only code can't be run by the kernel (PXN), kernel-only code
 * can't be run by the user (UXN) and neither can run data. AArch64 has no 'no access', so a mapping of nothing
 * has its access flag clear, which faults on any use.
 */
static inline uint64_t aarch64_mmu_permission(
		const mmu_privilege_t priv,
		const mmu_access_t acc)
{
	if (acc == MMU_NO_ACCESS || priv == MMU_NO_PRIVILEGE)
	{
		return AARCH64_MMU_PXN | AARCH64_MMU_UXN;
	}
	const bool_t executable = aarch64_mmu_is_executable(acc);
	uint64_t bits = AARCH64_MMU_AF | (aarch64_mmu_access_permission(priv, acc) << AARCH64_MMU_AP_SHIFT);
	bits |= (executable && aarch64_mmu_is_user_accessible(priv)) ? 0ull : AARCH64_MMU_UXN;
	bits |= (executable && priv != MMU_USER_ACCESS) ? 0ull : AARCH64_MMU_PXN;
	return bits;
}

/* every mapping is process specific (nG), as there are no ASIDs and the TLBs are flushed on a switch */
static inline uint64_t aarch64_mmu_attributes(
		const mmu_memory_t type,
		const mmu_privilege_t priv,
		const mmu_access_t acc)
{
	return aarch64_mmu_memory_attr(type) | aarch64_mmu_permission(priv, acc) | AARCH64_MMU_NG;
}

static inline uint64_t aarch64_mmu_descriptor_attributes(const uint64_t descriptor)
{
	return descriptor & ~(AARCH64_MMU_ADDRESS_MASK | AARCH64_MMU_TYPE_MASK);
}

static inline uint64_t aarch64_mmu_descriptor_address(const uint64_t descriptor)
{
	return descriptor & AARCH64_MMU_ADDRESS_MASK;
}

static inline bool_t aarch64_mmu_is_table(const uint64_t descriptor)
{
	return (descriptor & AARCH64_MMU_TYPE_MASK) == AARCH64_MMU_TYPE_TABLE_OR_PAGE;
}

static inline bool_t aarch64_mmu_is_block(const uint64_t descriptor)
{
	return (descriptor & AARCH64_MMU_TYPE_MASK) == AARCH64_MMU_TYPE_BLOCK;
}

/* a table has no attributes of its own to set, so all the restrictions are left to the entries in it */
static inline uint64_t aarch64_mmu_table_descriptor(const mem_t table)
{
	return (table & AARCH64_MMU_ADDRESS_MASK) | AARCH64_MMU_TYPE_TABLE_OR_PAGE;
}

static inline uint64_t aarch64_mmu_block_descriptor(
		const mem_t real,
		const uint64_t attributes)
{
	return (real & AARCH64_MMU_BLOCK_ADDRESS_MASK) | attributes | AARCH64_MMU_TYPE_BLOCK;
}

static inline uint64_t aarch64_mmu_page_descriptor(
		const mem_t real,
		const uint64_t attributes)
{
	return (real & AARCH64_MMU_ADDRESS_MASK) | attributes | AARCH64_MMU_TYPE_TABLE_OR_PAGE;
}

static inline uint32_t aarch64_mmu_lvl1_index(const uint64_t virt)
{
	return (uint32_t)((virt >> AARCH64_MMU_LVL1_SHIFT) & AARCH64_MMU_INDEX_MASK);
}

static inline uint32_t aarch64_mmu_lvl2_index(const uint64_t virt)
{
	return (uint32_t)((virt >> AARCH64_MMU_LVL2_SHIFT) & AARCH64_MMU_INDEX_MASK);
}

static inline uint32_t aarch64_mmu_lvl3_index(const uint64_t virt)
{
	return (uint32_t)((virt >> AARCH64_MMU_LVL3_SHIFT) & AARCH64_MMU_INDEX_MASK);
}

/* a range of a process's own address space, which TTBR0 translates */
static inline bool_t aarch64_mmu_is_user_range(
		const mem_t start,
		const mem_t size)
{
	return start < AARCH64_MMU_VA_LIMIT && size <= AARCH64_MMU_VA_LIMIT - start;
}

/* a range of physical addresses the walker is set up for (TCR_EL1.IPS), so none is masked off or faults */
static inline bool_t aarch64_mmu_is_physical_range(
		const mem_t start,
		const mem_t size)
{
	return start < AARCH64_MMU_PA_LIMIT && size <= AARCH64_MMU_PA_LIMIT - start;
}

/* a range inside the kernel-only window at the top of the address space */
static inline bool_t aarch64_mmu_is_window_range(
		const mem_t start,
		const mem_t size)
{
	return start >= AARCH64_MMU_WINDOW_START && size <= (0ull - start);
}

/* a block maps real rounded down to 2MB, so both addresses must be aligned and the block must fit in the range */
static inline bool_t aarch64_mmu_is_block_mappable(
		const uint64_t virt,
		const mem_t real,
		const uint64_t end)
{
	return ((virt | real) & (AARCH64_MMU_BLOCK_SIZE - 1)) == 0
			&& (end - virt) >= AARCH64_MMU_BLOCK_SIZE;
}

/*
 * EL1 can't execute a page that EL0 can write, so a section that is open to both and executable (RAM in the kernel
 * process, whose threads run at EL0) is mapped executable only where it overlaps the kernel's code, which is read-only.
 */
static inline bool_t aarch64_mmu_is_user_write_kernel_exec(
		const mmu_privilege_t priv,
		const mmu_access_t acc)
{
	return priv == MMU_ALL_ACCESS && acc == MMU_READ_WRITE_EXECUTE;
}

/* how much of [start, start + size) is before the boundary */
static inline mem_t aarch64_mmu_size_before(
		const mem_t start,
		const mem_t size,
		const mem_t boundary)
{
	if (boundary <= start)
	{
		return 0;
	}
	return (boundary - start) < size ? boundary - start : size;
}

#endif /* ARCH_AARCH64_MMU_AARCH64_MMU_MEMORY_H_ */
