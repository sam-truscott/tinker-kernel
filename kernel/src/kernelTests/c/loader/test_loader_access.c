/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */

#include "loader/test_loader_access.h"

#include "kernel_assert.h"
#include "loader/loader_access.h"
#include "memory/mem_section_private.h"

/* the ELF specification's values, so these don't depend on libelf */
#define TEST_PF_X 0x1u
#define TEST_PF_W 0x2u
#define TEST_PF_R 0x4u

#define TEST_PAGE 4096u
#define TEST_BASE 0x10000000u

static void test_loader_access_values(void)
{
	kernel_assert("no access values should match", (int)MMU_NO_ACCESS == (int)MEM_NO_ACCESS);
	kernel_assert("read only values should match", (int)MMU_READ_ONLY == (int)MEM_READ_ONLY);
	kernel_assert("read write values should match", (int)MMU_READ_WRITE == (int)MEM_READ_WRITE);
	kernel_assert("read execute values should match", (int)MMU_READ_EXECUTE == (int)MEM_READ_EXECUTE);
	kernel_assert("read write execute values should match", (int)MMU_READ_WRITE_EXECUTE == (int)MEM_READ_WRITE_EXECUTE);
}

static void test_loader_access_flags(void)
{
	kernel_assert("no flags should be no access", loader_access_for_flags(0) == MEM_NO_ACCESS);
	kernel_assert("R should be read only", loader_access_for_flags(TEST_PF_R) == MEM_READ_ONLY);
	kernel_assert("RW should be read write", loader_access_for_flags(TEST_PF_R | TEST_PF_W) == MEM_READ_WRITE);
	kernel_assert("RX should be read execute", loader_access_for_flags(TEST_PF_R | TEST_PF_X) == MEM_READ_EXECUTE);
	kernel_assert("RWX should be read write execute",
			loader_access_for_flags(TEST_PF_R | TEST_PF_W | TEST_PF_X) == MEM_READ_WRITE_EXECUTE);
	kernel_assert("W alone can't be mapped without read", loader_access_for_flags(TEST_PF_W) == MEM_READ_WRITE);
	kernel_assert("X alone can't be mapped without read", loader_access_for_flags(TEST_PF_X) == MEM_READ_EXECUTE);
	kernel_assert("WX alone can't be mapped without read",
			loader_access_for_flags(TEST_PF_W | TEST_PF_X) == MEM_READ_WRITE_EXECUTE);
	kernel_assert("only the permission flags count", loader_access_for_flags(0xFFFFFFF8u) == MEM_NO_ACCESS);
}

/* code then data in the same page, so the page needs both permissions */
static void test_loader_access_shared_page(void)
{
	const uint32_t code = TEST_PF_R | TEST_PF_X;
	const uint32_t data = TEST_PF_R | TEST_PF_W;
	const uint32_t both = TEST_PF_R | TEST_PF_W | TEST_PF_X;
	kernel_assert("code sharing a page with data should be writable",
			loader_flags_for_shared_pages(TEST_BASE, 0x800, code, TEST_BASE + 0x900, 0x100, data) == both);
	kernel_assert("data sharing a page with code should be executable",
			loader_flags_for_shared_pages(TEST_BASE + 0x900, 0x100, data, TEST_BASE, 0x800, code) == both);
	kernel_assert("a segment sharing a page with itself should be unchanged",
			loader_flags_for_shared_pages(TEST_BASE, 0x800, code, TEST_BASE, 0x800, code) == code);
	kernel_assert("a segment ending on a page boundary should not share the next page",
			loader_flags_for_shared_pages(TEST_BASE, TEST_PAGE, code, TEST_BASE + TEST_PAGE, 0x100, data) == code);
	kernel_assert("a segment starting on a page boundary should not share the previous page",
			loader_flags_for_shared_pages(TEST_BASE + TEST_PAGE, 0x100, data, TEST_BASE, TEST_PAGE, code) == data);
	kernel_assert("a segment one byte into the next page should share it",
			loader_flags_for_shared_pages(TEST_BASE, TEST_PAGE + 1, code, TEST_BASE + TEST_PAGE, 0x100, data) == both);
	kernel_assert("an empty segment shares nothing",
			loader_flags_for_shared_pages(TEST_BASE, 0x800, code, TEST_BASE + 0x900, 0, data) == code);
	kernel_assert("an empty segment takes nothing",
			loader_flags_for_shared_pages(TEST_BASE + 0x900, 0, data, TEST_BASE, 0x800, code) == data);
	kernel_assert("distant segments should be unchanged",
			loader_flags_for_shared_pages(TEST_BASE, 0x800, code, TEST_BASE + (4 * TEST_PAGE), 0x100, data) == code);
	kernel_assert("only the permission flags are merged",
			loader_flags_for_shared_pages(TEST_BASE, 0x800, code, TEST_BASE + 0x900, 0x100, data | 0x100000u) == both);
}

void test_loader_access(void)
{
	test_loader_access_values();
	test_loader_access_flags();
	test_loader_access_shared_page();
}
