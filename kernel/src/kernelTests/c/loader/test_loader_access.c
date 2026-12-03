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

static void test_loader_access_flags(void);
static void test_loader_access_shared_page(void);
static void test_loader_access_split_single(void);
static void test_loader_access_split_shared(void);
static void test_loader_access_overlap(void);

static void test_loader_access_values(void)
{
	kernel_assert("no access values should match", (int)MMU_NO_ACCESS == (int)MEM_NO_ACCESS);
	kernel_assert("read only values should match", (int)MMU_READ_ONLY == (int)MEM_READ_ONLY);
	kernel_assert("read write values should match", (int)MMU_READ_WRITE == (int)MEM_READ_WRITE);
	kernel_assert("read execute values should match", (int)MMU_READ_EXECUTE == (int)MEM_READ_EXECUTE);
	kernel_assert("read write execute values should match", (int)MMU_READ_WRITE_EXECUTE == (int)MEM_READ_WRITE_EXECUTE);
}

void test_loader_access(void)
{
	test_loader_access_values();
	test_loader_access_flags();
	test_loader_access_shared_page();
	test_loader_access_split_single();
	test_loader_access_split_shared();
	test_loader_access_overlap();
}

static void test_loader_access_split_single(void)
{
	const uint32_t code = TEST_PF_R | TEST_PF_X;
	const uint32_t both = TEST_PF_R | TEST_PF_W | TEST_PF_X;
	loader_range_t ranges[LOADER_MAX_RANGES];

	kernel_assert("an unshared segment should be one range",
			loader_split_segment(TEST_BASE, 2 * TEST_PAGE, code, code, code, ranges) == 1);
	kernel_assert("the range should start with the segment", ranges[0].start == TEST_BASE);
	kernel_assert("the range should cover the segment", ranges[0].size == 2 * TEST_PAGE);
	kernel_assert("the range should have the segment's flags", ranges[0].flags == code);

	kernel_assert("a segment in one page should be one range",
			loader_split_segment(TEST_BASE + 0x100, 0x200, code, both, both, ranges) == 1);
	kernel_assert("the range should be the whole segment", ranges[0].start == TEST_BASE + 0x100 && ranges[0].size == 0x200);
	kernel_assert("the range should have the page's flags", ranges[0].flags == both);

	kernel_assert("an empty segment should be one empty range",
			loader_split_segment(TEST_BASE, 0, code, code, code, ranges) == 1);
	kernel_assert("the empty range should be empty", ranges[0].size == 0);
}

/* only the pages that are shared get more permissions, the rest of the segment must keep its own */
static void test_loader_access_split_shared(void)
{
	const uint32_t code = TEST_PF_R | TEST_PF_X;
	const uint32_t both = TEST_PF_R | TEST_PF_W | TEST_PF_X;
	loader_range_t ranges[LOADER_MAX_RANGES];

	kernel_assert("code ending in a shared page should be two ranges",
			loader_split_segment(TEST_BASE, TEST_PAGE + 0x800, code, code, both, ranges) == 2);
	kernel_assert("the first page should keep the code's flags",
			ranges[0].start == TEST_BASE && ranges[0].size == TEST_PAGE && ranges[0].flags == code);
	kernel_assert("the shared page should have both",
			ranges[1].start == TEST_BASE + TEST_PAGE && ranges[1].size == 0x800 && ranges[1].flags == both);

	kernel_assert("a segment shared at both ends should be three ranges",
			loader_split_segment(TEST_BASE + 0x100, (3 * TEST_PAGE) - 0x200, code, both, both, ranges) == 3);
	kernel_assert("the head should be the rest of the first page",
			ranges[0].start == TEST_BASE + 0x100 && ranges[0].size == TEST_PAGE - 0x100 && ranges[0].flags == both);
	kernel_assert("the middle should keep the segment's flags",
			ranges[1].start == TEST_BASE + TEST_PAGE && ranges[1].size == TEST_PAGE && ranges[1].flags == code);
	kernel_assert("the tail should be the start of the last page",
			ranges[2].start == TEST_BASE + (2 * TEST_PAGE) && ranges[2].size == TEST_PAGE - 0x100 && ranges[2].flags == both);

	kernel_assert("a segment of two shared pages should be one range",
			loader_split_segment(TEST_BASE, 2 * TEST_PAGE, code, both, both, ranges) == 1);
	kernel_assert("the range should cover both pages", ranges[0].size == 2 * TEST_PAGE && ranges[0].flags == both);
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

static void test_loader_access_overlap(void)
{
	kernel_assert("ranges one after the other should not overlap",
			!loader_ranges_overlap(TEST_BASE, 0x100, TEST_BASE + 0x100, 0x100)
			&& !loader_ranges_overlap(TEST_BASE + 0x100, 0x100, TEST_BASE, 0x100));
	kernel_assert("ranges in the same page but apart should not overlap",
			!loader_ranges_overlap(TEST_BASE, 0x100, TEST_BASE + 0x800, 0x100));
	kernel_assert("a range inside another should overlap",
			loader_ranges_overlap(TEST_BASE, 3 * TEST_PAGE, TEST_BASE + TEST_PAGE, 0x100)
			&& loader_ranges_overlap(TEST_BASE + TEST_PAGE, 0x100, TEST_BASE, 3 * TEST_PAGE));
	kernel_assert("ranges sharing one byte should overlap",
			loader_ranges_overlap(TEST_BASE, 0x101, TEST_BASE + 0x100, 0x100));
	kernel_assert("an empty range should overlap nothing",
			!loader_ranges_overlap(TEST_BASE, 0, TEST_BASE, 0x100)
			&& !loader_ranges_overlap(TEST_BASE, 0x100, TEST_BASE + 0x10, 0));
}
