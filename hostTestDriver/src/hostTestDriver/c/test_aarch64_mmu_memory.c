/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */

#include "driver_tests.h"

#include "kernel_assert.h"
/* a pure helper, so it is included by path rather than putting the AArch64 headers on the host's include path */
#include "../../../../archAArch64/src/archAArch64/headers/mmu/aarch64_mmu_memory.h"

#define TEST_VECTOR_PAGE 0xFFFFFFFFFFFF0000ull
#define TEST_PAGE 4096ull

static uint64_t test_attr_index(const uint64_t attributes)
{
	return (attributes >> AARCH64_MMU_ATTR_INDEX_SHIFT) & 0x7u;
}

static uint64_t test_shareability(const uint64_t attributes)
{
	return (attributes >> AARCH64_MMU_SH_SHIFT) & 0x3u;
}

static uint64_t test_ap(const uint64_t attributes)
{
	return (attributes >> AARCH64_MMU_AP_SHIFT) & 0x3u;
}

static void test_aarch64_mmu_memory_attr(void)
{
	const uint64_t ram = aarch64_mmu_memory_attr(MMU_RANDOM_ACCESS_MEMORY);
	kernel_assert("RAM should be normal memory", test_attr_index(ram) == AARCH64_MMU_ATTR_NORMAL);
	kernel_assert("RAM should be inner shareable", test_shareability(ram) == AARCH64_MMU_SH_INNER);

	const uint64_t device = aarch64_mmu_memory_attr(MMU_DEVICE_MEMORY);
	kernel_assert("device memory must not be normal memory", test_attr_index(device) == AARCH64_MMU_ATTR_DEVICE);
	kernel_assert("device memory is outer shareable", test_shareability(device) == AARCH64_MMU_SH_OUTER);

	const uint64_t unknown = aarch64_mmu_memory_attr((mmu_memory_t)0x7f);
	kernel_assert("unknown memory should be device memory", test_attr_index(unknown) == AARCH64_MMU_ATTR_DEVICE);
}

static void test_aarch64_mmu_registers(void)
{
	kernel_assert("MAIR_EL1 has device-nGnRE then write-back normal", AARCH64_MMU_MAIR_EL1 == 0xFF04ull);
	kernel_assert("39 bit addresses in TTBR0", (AARCH64_MMU_TCR_EL1 & 0x3Full) == 25u);
	kernel_assert("39 bit addresses in TTBR1", ((AARCH64_MMU_TCR_EL1 >> 16) & 0x3Full) == 25u);
	kernel_assert("4KB granule for TTBR0", ((AARCH64_MMU_TCR_EL1 >> 14) & 0x3ull) == 0u);
	kernel_assert("4KB granule for TTBR1", ((AARCH64_MMU_TCR_EL1 >> 30) & 0x3ull) == 2u);
	kernel_assert("TTBR0 walks are write-back cacheable", ((AARCH64_MMU_TCR_EL1 >> 8) & 0xFull) == 0x5u);
	kernel_assert("TTBR0 walks are inner shareable", ((AARCH64_MMU_TCR_EL1 >> 12) & 0x3ull) == AARCH64_MMU_SH_INNER);
	kernel_assert("TTBR1 walks are write-back cacheable", ((AARCH64_MMU_TCR_EL1 >> 24) & 0xFull) == 0x5u);
	kernel_assert("TTBR1 walks are inner shareable", ((AARCH64_MMU_TCR_EL1 >> 28) & 0x3ull) == AARCH64_MMU_SH_INNER);
	kernel_assert("32 bit physical addresses", ((AARCH64_MMU_TCR_EL1 >> 32) & 0x7ull) == 0u);
	kernel_assert("SCTLR_EL1 caches are C and I", AARCH64_MMU_SCTLR_CACHES == 0x1004ull);
	kernel_assert("EL0 cache maintenance is SCTLR_EL1 bit 26", AARCH64_MMU_SCTLR_UCI == 0x4000000ull);
}

static void test_aarch64_mmu_permission_kernel(void)
{
	const uint64_t data = aarch64_mmu_permission(MMU_KERNEL_ACCESS, MMU_READ_WRITE);
	kernel_assert("kernel data is accessible", (data & AARCH64_MMU_AF) != 0);
	kernel_assert("kernel data is not for user mode", test_ap(data) == AARCH64_MMU_AP_EL1_RW);
	kernel_assert("kernel data can't be run", (data & AARCH64_MMU_PXN) != 0 && (data & AARCH64_MMU_UXN) != 0);

	const uint64_t code = aarch64_mmu_permission(MMU_KERNEL_ACCESS, MMU_READ_EXECUTE);
	kernel_assert("kernel code is read only", test_ap(code) == AARCH64_MMU_AP_EL1_RO);
	kernel_assert("the kernel can run kernel code", (code & AARCH64_MMU_PXN) == 0);
	kernel_assert("user mode can't run kernel code", (code & AARCH64_MMU_UXN) != 0);

	const uint64_t both = aarch64_mmu_permission(MMU_KERNEL_ACCESS, MMU_READ_WRITE_EXECUTE);
	kernel_assert("kernel RAM is writable", test_ap(both) == AARCH64_MMU_AP_EL1_RW);
	kernel_assert("the kernel can run RAM", (both & AARCH64_MMU_PXN) == 0);
	kernel_assert("user mode can't run kernel RAM", (both & AARCH64_MMU_UXN) != 0);
}

static void test_aarch64_mmu_permission_user(void)
{
	const uint64_t data = aarch64_mmu_permission(MMU_USER_ACCESS, MMU_READ_WRITE);
	kernel_assert("user data is writable by user mode", test_ap(data) == AARCH64_MMU_AP_ALL_RW);
	kernel_assert("user data can't be run", (data & AARCH64_MMU_PXN) != 0 && (data & AARCH64_MMU_UXN) != 0);

	const uint64_t code = aarch64_mmu_permission(MMU_USER_ACCESS, MMU_READ_EXECUTE);
	kernel_assert("user code is read only", test_ap(code) == AARCH64_MMU_AP_ALL_RO);
	kernel_assert("user mode can run user code", (code & AARCH64_MMU_UXN) == 0);
	kernel_assert("the kernel can't run user-only code", (code & AARCH64_MMU_PXN) != 0);

	const uint64_t shared = aarch64_mmu_permission(MMU_ALL_ACCESS, MMU_READ_WRITE_EXECUTE);
	kernel_assert("shared memory is writable by both", test_ap(shared) == AARCH64_MMU_AP_ALL_RW);
	kernel_assert("both can run shared code", (shared & (AARCH64_MMU_PXN | AARCH64_MMU_UXN)) == 0);

	const uint64_t read_only = aarch64_mmu_permission(MMU_ALL_ACCESS, MMU_READ_ONLY);
	kernel_assert("read only is read only for both", test_ap(read_only) == AARCH64_MMU_AP_ALL_RO);
}

static void test_aarch64_mmu_permission_none(void)
{
	kernel_assert("no access faults on any use", (aarch64_mmu_permission(MMU_ALL_ACCESS, MMU_NO_ACCESS) & AARCH64_MMU_AF) == 0);
	kernel_assert("no privilege faults on any use", (aarch64_mmu_permission(MMU_NO_PRIVILEGE, MMU_READ_WRITE) & AARCH64_MMU_AF) == 0);
	const uint64_t none = aarch64_mmu_permission(MMU_NO_PRIVILEGE, MMU_READ_WRITE_EXECUTE);
	kernel_assert("nothing can run no access memory", (none & AARCH64_MMU_PXN) != 0 && (none & AARCH64_MMU_UXN) != 0);
}

static void test_aarch64_mmu_attributes(void)
{
	const uint64_t attributes = aarch64_mmu_attributes(MMU_DEVICE_MEMORY, MMU_KERNEL_ACCESS, MMU_READ_WRITE);
	kernel_assert("mappings are process specific", (attributes & AARCH64_MMU_NG) != 0);
	kernel_assert("attributes leave the address and the type clear",
			(attributes & (AARCH64_MMU_ADDRESS_MASK | AARCH64_MMU_TYPE_MASK)) == 0);
}

static void test_aarch64_mmu_descriptors(void)
{
	const uint64_t attributes = aarch64_mmu_attributes(MMU_RANDOM_ACCESS_MEMORY, MMU_ALL_ACCESS, MMU_READ_WRITE);
	const uint64_t page = aarch64_mmu_page_descriptor(0x3F201234ull, attributes);
	kernel_assert("a page is the address, the attributes and type 3", page == (0x3F201000ull | attributes | 3ull));
	kernel_assert("a page's address is page aligned", aarch64_mmu_descriptor_address(page) == 0x3F201000ull);
	kernel_assert("a page keeps its attributes", aarch64_mmu_descriptor_attributes(page) == attributes);

	const uint64_t block = aarch64_mmu_block_descriptor(0x00234000ull, attributes);
	kernel_assert("a block is the 2MB aligned address, the attributes and type 1", block == (0x00200000ull | attributes | 1ull));
	kernel_assert("a block keeps its attributes", aarch64_mmu_descriptor_attributes(block) == attributes);
	kernel_assert("a block is a block", aarch64_mmu_is_block(block) && !aarch64_mmu_is_table(block));

	const uint64_t table = aarch64_mmu_table_descriptor(0x00123000ull);
	kernel_assert("a table is its address and type 3", table == 0x00123003ull);
	kernel_assert("a table is a table", aarch64_mmu_is_table(table) && !aarch64_mmu_is_block(table));
	kernel_assert("an empty entry is neither", !aarch64_mmu_is_table(0) && !aarch64_mmu_is_block(0));
	kernel_assert("a high address survives", aarch64_mmu_descriptor_address(aarch64_mmu_page_descriptor(0x0000800000001000ull, attributes)) == 0x0000800000001000ull);
}

static void test_aarch64_mmu_indexes(void)
{
	kernel_assert("an index has nine bits", AARCH64_MMU_INDEX_MASK == 511u);
	kernel_assert("a user address at 3GB", aarch64_mmu_lvl1_index(0xC0000000ull) == 3u);
	kernel_assert("the kernel image start, level 2", aarch64_mmu_lvl2_index(0x80000ull) == 0u);
	kernel_assert("the kernel image start, level 3", aarch64_mmu_lvl3_index(0x80000ull) == 0x80u);
	kernel_assert("the vector page, level 1", aarch64_mmu_lvl1_index(TEST_VECTOR_PAGE) == 511u);
	kernel_assert("the vector page, level 2", aarch64_mmu_lvl2_index(TEST_VECTOR_PAGE) == 511u);
	kernel_assert("the vector page, level 3", aarch64_mmu_lvl3_index(TEST_VECTOR_PAGE) == 0x1F0u);
	kernel_assert("the top of the lower half", aarch64_mmu_lvl1_index(AARCH64_MMU_VA_LIMIT - 1) == 511u);
}

static void test_aarch64_mmu_ranges(void)
{
	kernel_assert("the whole lower half", aarch64_mmu_is_user_range(0, AARCH64_MMU_VA_LIMIT));
	kernel_assert("the last page of the lower half", aarch64_mmu_is_user_range(AARCH64_MMU_VA_LIMIT - TEST_PAGE, TEST_PAGE));
	kernel_assert("past the end of the lower half", !aarch64_mmu_is_user_range(AARCH64_MMU_VA_LIMIT - TEST_PAGE, 2 * TEST_PAGE));
	kernel_assert("starting at the end of the lower half", !aarch64_mmu_is_user_range(AARCH64_MMU_VA_LIMIT, 0));
	kernel_assert("a size that wraps", !aarch64_mmu_is_user_range(TEST_PAGE, ~0ull));
	kernel_assert("the vector page isn't a user address", !aarch64_mmu_is_user_range(TEST_VECTOR_PAGE, TEST_PAGE));

	kernel_assert("the peripherals are in physical range", aarch64_mmu_is_physical_range(0x3F201000ull, TEST_PAGE));
	kernel_assert("the last physical page", aarch64_mmu_is_physical_range(AARCH64_MMU_PA_LIMIT - TEST_PAGE, TEST_PAGE));
	kernel_assert("past the physical range", !aarch64_mmu_is_physical_range(AARCH64_MMU_PA_LIMIT - TEST_PAGE, 2 * TEST_PAGE));
	kernel_assert("a physical address beyond the walker", !aarch64_mmu_is_physical_range(AARCH64_MMU_PA_LIMIT, TEST_PAGE));

	kernel_assert("the vector page is in the window", aarch64_mmu_is_window_range(TEST_VECTOR_PAGE, TEST_PAGE));
	kernel_assert("the whole window", aarch64_mmu_is_window_range(AARCH64_MMU_WINDOW_START, AARCH64_MMU_WINDOW_SIZE));
	kernel_assert("the window starts at the top 2MB", AARCH64_MMU_WINDOW_START == 0xFFFFFFFFFFE00000ull);
	kernel_assert("past the top of memory", !aarch64_mmu_is_window_range(0xFFFFFFFFFFFFF000ull, 2 * TEST_PAGE));
	kernel_assert("below the window", !aarch64_mmu_is_window_range(AARCH64_MMU_WINDOW_START - TEST_PAGE, TEST_PAGE));
	kernel_assert("a lower address isn't in the window", !aarch64_mmu_is_window_range(0x80000ull, TEST_PAGE));
}

static void test_aarch64_mmu_blocks(void)
{
	const uint64_t block = AARCH64_MMU_BLOCK_SIZE;
	kernel_assert("aligned and long enough", aarch64_mmu_is_block_mappable(block, block, 2 * block));
	kernel_assert("aligned and exactly long enough", aarch64_mmu_is_block_mappable(block, 4 * block, 2 * block));
	kernel_assert("too short", !aarch64_mmu_is_block_mappable(block, block, 2 * block - TEST_PAGE));
	kernel_assert("virtual address not aligned", !aarch64_mmu_is_block_mappable(block + TEST_PAGE, block, 4 * block));
	kernel_assert("real address not aligned", !aarch64_mmu_is_block_mappable(block, block + TEST_PAGE, 4 * block));
	kernel_assert("the kernel image start isn't aligned", !aarch64_mmu_is_block_mappable(0x80000ull, 0x80000ull, 4 * block));
}

static void test_aarch64_mmu_user_ram(void)
{
	kernel_assert("the kernel process's RAM is split", aarch64_mmu_is_user_write_kernel_exec(MMU_ALL_ACCESS, MMU_READ_WRITE_EXECUTE));
	kernel_assert("kernel RWX isn't split", !aarch64_mmu_is_user_write_kernel_exec(MMU_KERNEL_ACCESS, MMU_READ_WRITE_EXECUTE));
	kernel_assert("user read-write isn't split", !aarch64_mmu_is_user_write_kernel_exec(MMU_ALL_ACCESS, MMU_READ_WRITE));
	kernel_assert("user read-execute isn't split", !aarch64_mmu_is_user_write_kernel_exec(MMU_ALL_ACCESS, MMU_READ_EXECUTE));
}

static void test_aarch64_mmu_size_before(void)
{
	kernel_assert("all of it is before", aarch64_mmu_size_before(0x1000, 0x1000, 0x3000) == 0x1000);
	kernel_assert("part of it is before", aarch64_mmu_size_before(0x1000, 0x4000, 0x3000) == 0x2000);
	kernel_assert("none of it is before", aarch64_mmu_size_before(0x3000, 0x1000, 0x3000) == 0);
	kernel_assert("the boundary is below the start", aarch64_mmu_size_before(0x3000, 0x1000, 0x1000) == 0);
	kernel_assert("it ends on the boundary", aarch64_mmu_size_before(0x2000, 0x1000, 0x3000) == 0x1000);
}

void test_aarch64_mmu_memory(void)
{
	test_aarch64_mmu_memory_attr();
	test_aarch64_mmu_registers();
	test_aarch64_mmu_permission_kernel();
	test_aarch64_mmu_permission_user();
	test_aarch64_mmu_permission_none();
	test_aarch64_mmu_attributes();
	test_aarch64_mmu_descriptors();
	test_aarch64_mmu_indexes();
	test_aarch64_mmu_ranges();
	test_aarch64_mmu_blocks();
	test_aarch64_mmu_user_ram();
	test_aarch64_mmu_size_before();
}
