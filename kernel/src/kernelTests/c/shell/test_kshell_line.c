/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */

#include "shell/test_kshell_line.h"

#include "kernel_assert.h"
#include "memory/memory_manager.h"
#include "shell/kshell_line.h"
#include "utils/util_streq.h"
#include "utils/util_strlen.h"

#define OVERSIZED_LINE (KSHELL_MAX_LINE_INPUT * 2)

static bool_t add_all_pending(
		kshell_line_t * const line,
		const char input,
		const uint32_t count)
{
	bool_t all_pending = true;
	for (uint32_t index = 0 ; index < count ; index++)
	{
		all_pending = (kshell_line_add(line, input) == KSHELL_LINE_PENDING) && all_pending;
	}
	return all_pending;
}

static bool_t add_text_pending(
		kshell_line_t * const line,
		const char * const text)
{
	bool_t all_pending = true;
	const uint32_t length = util_strlen(text, KSHELL_MAX_LINE_INPUT);
	for (uint32_t index = 0 ; index < length ; index++)
	{
		all_pending = (kshell_line_add(line, text[index]) == KSHELL_LINE_PENDING) && all_pending;
	}
	return all_pending;
}

static void test_kshell_line_null(void)
{
	kernel_assert("null line is invalid", kshell_line_add(NULL, 'a') == KSHELL_LINE_INVALID);
	kernel_assert("null line reads as empty", util_strlen(kshell_line_get(NULL), KSHELL_MAX_LINE_INPUT) == 0);
	kernel_assert("null pool gives no line", kshell_line_create(NULL) == NULL);
	kshell_line_reset(NULL);
	kshell_line_delete(NULL);
}

static void test_kshell_line_commands(kshell_line_t * const line)
{
	kernel_assert("empty line on lf", kshell_line_add(line, '\n') == KSHELL_LINE_EMPTY);
	kernel_assert("empty line on cr", kshell_line_add(line, '\r') == KSHELL_LINE_EMPTY);
	kernel_assert("still empty", util_strlen(kshell_line_get(line), KSHELL_MAX_LINE_INPUT) == 0);

	kernel_assert("command chars pending", add_text_pending(line, "procs"));
	kernel_assert("command ready on cr", kshell_line_add(line, '\r') == KSHELL_LINE_READY);
	kernel_assert("command text kept", util_streq(kshell_line_get(line), "procs", KSHELL_MAX_LINE_INPUT));
	kshell_line_reset(line);
	kernel_assert("lf after cr is empty", kshell_line_add(line, '\n') == KSHELL_LINE_EMPTY);
}

static void test_kshell_line_longest(kshell_line_t * const line)
{
	kshell_line_reset(line);
	kernel_assert("longest line pending", add_all_pending(line, 'a', KSHELL_MAX_LINE_INPUT - 1));
	kernel_assert("longest line ready", kshell_line_add(line, '\n') == KSHELL_LINE_READY);
	kernel_assert("longest line terminated",
			util_strlen(kshell_line_get(line), KSHELL_MAX_LINE_INPUT) == KSHELL_MAX_LINE_INPUT - 1);
	kshell_line_reset(line);
}

static void test_kshell_line_too_long(kshell_line_t * const line)
{
	kshell_line_reset(line);
	kernel_assert("one over the limit pending", add_all_pending(line, 'b', KSHELL_MAX_LINE_INPUT));
	kernel_assert("one over the limit rejected", kshell_line_add(line, '\r') == KSHELL_LINE_TOO_LONG);
	kernel_assert("rejected line discarded", util_strlen(kshell_line_get(line), KSHELL_MAX_LINE_INPUT) == 0);

	kernel_assert("oversized line pending", add_all_pending(line, 'c', OVERSIZED_LINE));
	kernel_assert("oversized line stays bounded",
			util_strlen(kshell_line_get(line), KSHELL_MAX_LINE_INPUT) == KSHELL_MAX_LINE_INPUT - 1);
	kernel_assert("oversized line rejected", kshell_line_add(line, '\n') == KSHELL_LINE_TOO_LONG);
	kernel_assert("lf after rejected line is empty", kshell_line_add(line, '\n') == KSHELL_LINE_EMPTY);

	kernel_assert("next command pending", add_text_pending(line, "mem"));
	kernel_assert("next command ready", kshell_line_add(line, '\n') == KSHELL_LINE_READY);
	kernel_assert("next command intact", util_streq(kshell_line_get(line), "mem", KSHELL_MAX_LINE_INPUT));
}

void test_kshell_line(void)
{
	test_kshell_line_null();

	mem_pool_info_t * const pool = mem_get_default_pool();
	kshell_line_t * const line = kshell_line_create(pool);
	kernel_assert("line created", line != NULL);
	if (!line)
	{
		return;
	}

	test_kshell_line_commands(line);
	test_kshell_line_longest(line);
	test_kshell_line_too_long(line);

	kshell_line_delete(line);
}
