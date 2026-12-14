/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2013] Samuel Steven Truscott
 *  All Rights Reserved.
 */

#include "kernel_assert.h"
#include "utils/util_case.h"
#include "utils/util_i_to_a.h"
#include "utils/util_memcpy.h"
#include "utils/util_memset.h"
#include "utils/util_reverse_string.h"
#include "utils/util_streq.h"
#include "utils/util_strlen.h"
#include "utils/util_strcpy.h"
#include "utils/util_trim.h"

static void test_streq(void)
{
	kernel_assert("should be true", util_streq(NULL, NULL, 1));
	kernel_assert("should be true", util_streq(NULL, NULL, 2));
	kernel_assert("should be true", util_streq("a", "a", 1));
	kernel_assert("should be false", !util_streq("a", "b", 1));
	kernel_assert("should be true", util_streq("string", "string", 6));
	kernel_assert("should be false", !util_streq("string", "trings", 6));
	kernel_assert("should be false", !util_streq("string", NULL, 6));
	kernel_assert("should be false", !util_streq(NULL, "string", 6));
}

static void test_case(void)
{
	char buffer[10] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
	util_to_lower(NULL);
	util_to_lower(buffer);
	kernel_assert("should be true", util_streq(buffer, "", 0));
	kernel_assert("should be false", !util_streq("abc-", NULL, 4));
	kernel_assert("should be false", !util_streq("ABC-", NULL, 4));

	buffer[0] = 'A';
	buffer[1] = 'B';
	buffer[2] = 'C';
	buffer[3] = '-';
	buffer[5] = 'A';
	util_to_lower(buffer);
	kernel_assert("should be true", util_streq("abc-", buffer, 4));
	util_to_upper(buffer);
	kernel_assert("should be true", util_streq("ABC-", buffer, 4));
}

static void test_memcpy_memset(void)
{
	char source[11];
	char dest[11];
	source[10] = dest[10] = 0;
	for (uint8_t i = 0 ; i < 10 ; i++)
	{
		source[i] = '0' + i;
	}
	kernel_assert("should be true", util_streq("0123456789", source, 10));
	util_memset(dest, '0', 10);
	kernel_assert("should be true", util_streq("0000000000", dest, 10));
	util_memcpy(dest, source, 10);
	kernel_assert("should be true", util_streq("0123456789", dest, 10));
	util_memset(dest, '0', 10);
	util_memcpy(dest, source, 5);
	kernel_assert("should be true", util_streq("0123400000", dest, 10));
	util_memset(dest, '0', 10);
	util_memcpy(dest+5, source+5, 5);
	kernel_assert("should be true", util_streq("0000056789", dest, 10));
}

static void test_memset_alignment(void)
{
	/* up to 90 bytes, so the four-word blocks, the single words and the bytes at both ends are each used at every alignment */
	uint8_t buffer[128];
	for (uint32_t offset = 0 ; offset < 9 ; offset++)
	{
		for (uint32_t length = 0 ; length < 90 ; length++)
		{
			util_memset(buffer, 0xAA, sizeof(buffer));
			util_memset(&buffer[offset], 0x15C, length);
			bool_t correct = true;
			for (uint32_t index = 0 ; index < sizeof(buffer) ; index++)
			{
				const bool_t inside = index >= offset && index < offset + length;
				correct = correct && buffer[index] == (inside ? 0x5C : 0xAA);
			}
			kernel_assert("memset should fill only the bytes asked for, whatever the alignment", correct);
		}
	}
}

static void test_memcpy_alignment(void)
{
	uint8_t source[64];
	uint8_t dest[64];
	for (uint32_t index = 0 ; index < sizeof(source) ; index++)
	{
		source[index] = (uint8_t)(index + 1);
	}
	for (uint32_t dest_offset = 0 ; dest_offset < 9 ; dest_offset++)
	{
		for (uint32_t source_offset = 0 ; source_offset < 9 ; source_offset++)
		{
			for (uint32_t length = 0 ; length < 25 ; length++)
			{
				util_memset(dest, 0xAA, sizeof(dest));
				util_memcpy(&dest[dest_offset], &source[source_offset], length);
				bool_t correct = true;
				for (uint32_t index = 0 ; index < sizeof(dest) ; index++)
				{
					const bool_t inside = index >= dest_offset && index < dest_offset + length;
					correct = correct && dest[index] == (inside ? source[source_offset + index - dest_offset] : 0xAA);
				}
				kernel_assert("memcpy should copy only the bytes asked for, whatever the alignment", correct);
			}
		}
	}
}

static void test_strlen(void)
{
	kernel_assert("should be 0", 0 == util_strlen(NULL, 1));
	kernel_assert("should be 0", 0 == util_strlen("", 1));
	kernel_assert("should be 1", 1 == util_strlen("A", 1));
	kernel_assert("should be 1", 1 == util_strlen("A\0B", 3));
	kernel_assert("should be 2", 2 == util_strlen("AB", 2));
}

static void test_strcpy(void)
{
	char buffer[5];
	util_memset(buffer, 'X', sizeof(buffer));
	util_strcpy(buffer, "AB", 4);
	kernel_assert("short copy should be terminated", buffer[2] == '\0' && util_streq("AB", buffer, 4));

	util_memset(buffer, 'X', sizeof(buffer));
	util_strcpy(buffer, "ABCDEFG", 4);
	kernel_assert("long copy should be cut at max and terminated", buffer[4] == '\0' && util_streq("ABCD", buffer, 4));

	util_memset(buffer, 'X', sizeof(buffer));
	util_strcpy(buffer, "", 4);
	kernel_assert("empty copy should be terminated", buffer[0] == '\0');
}

static void test_trim(void)
{
	uint32_t length = util_trim(NULL, 0);
	kernel_assert("should be true", length == 0);

	char buffer[4];
	util_memset(buffer, 0, 4);

	length = util_trim(buffer, 4);
	kernel_assert("should be true", util_streq("", buffer, length));

	buffer[0] = '0';
	length = util_trim(buffer, 1);
	kernel_assert("should be true", util_streq("", buffer, length));

	buffer[0] = 'A';
	length = util_trim(buffer, 1);
	kernel_assert("should be true", util_streq("A", buffer, length));

	buffer[0] = 'A';
	buffer[1] = '0';
	buffer[2] = '\0';
	length = util_trim(buffer, 2);
	kernel_assert("should be true", util_streq("A", buffer, length));

	buffer[0] = 'A';
	buffer[1] = '0';
	buffer[2] = '0';
	buffer[3] = '\0';
	length = util_trim(buffer, 3);
	kernel_assert("should be true", util_streq("A", buffer, length));

	buffer[0] = 'A';
	buffer[1] = '0';
	buffer[2] = 'A';
	buffer[3] = '\0';
	length = util_trim(buffer, 3);
	kernel_assert("should be true", util_streq("A0A", buffer, length));
}

static void test_reverse(void)
{
	char buffer[11];
	char buffer2[11];
	util_memset(buffer, 0, 11);
	util_memset(buffer2, 0, 11);

	util_reverse_string(NULL, 10, buffer);
	kernel_assert("should be true", util_streq("", buffer, 10));

	util_memcpy(buffer2, "0123456789", 10);
	util_reverse_string(buffer2, 10, buffer);
	kernel_assert("should be true", util_streq("9876543210", buffer, 10));
}

static void test_i_to_a(void)
{
	char buffer[11];
	util_memset(buffer, 0, 11);

	util_i_to_a(0, buffer, 10);
	kernel_assert("should be true", util_streq("0", buffer, 10));

	util_memset(buffer, 0, 11);
	util_i_to_a(123456789, buffer, 10);
	kernel_assert("should be true", util_streq("123456789", buffer, 10));

	util_memset(buffer, 0, 11);
	util_i_to_a(-123456789, buffer, 10);
	kernel_assert("should be true", util_streq("-123456789", buffer, 10));

	util_memset(buffer, 0, 11);
	util_i_to_h(123456789, buffer, 10);
	kernel_assert("should be true", util_streq("75BCD15", buffer, 10));

#if UINTPTR_MAX > 0xFFFFFFFFu
	char wide[2 * sizeof(mem_t) + 1];
	util_memset(wide, 0, sizeof(wide));
	util_i_to_h((mem_t)0x123456789ABCDEF0ull, wide, 2 * sizeof(mem_t));
	kernel_assert("a hex number should keep all of a 64-bit value", util_streq("123456789ABCDEF0", wide, 16));
#endif
}

void test_utils(void)
{
	test_streq();
	test_case();
	test_memcpy_memset();
	test_memset_alignment();
	test_memcpy_alignment();
	test_strlen();
	test_strcpy();
	test_trim();
	test_reverse();
	test_i_to_a();
}


