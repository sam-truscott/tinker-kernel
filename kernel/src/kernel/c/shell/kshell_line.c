/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */
#include "shell/kshell_line.h"

#include "utils/util_memset.h"

typedef struct kshell_line_t
{
	mem_pool_info_t * pool;
	uint32_t length;
	bool_t overflowed;
	char buffer[KSHELL_MAX_LINE_INPUT];
} kshell_line_t_internal;

static inline bool_t kshell_line_is_end(const char input)
{
	return input == '\r' || input == '\n';
}

static kshell_line_state_t kshell_line_end(kshell_line_t * const line);

kshell_line_t * kshell_line_create(mem_pool_info_t * const pool)
{
	if (!pool)
	{
		return NULL;
	}
	kshell_line_t * const line = (kshell_line_t*)mem_alloc(pool, sizeof(kshell_line_t));
	if (line)
	{
		kshell_line_initialise(line, pool);
	}
	return line;
}

void kshell_line_initialise(
		kshell_line_t * const line,
		mem_pool_info_t * const pool)
{
	if (!line)
	{
		return;
	}
	line->pool = pool;
	kshell_line_reset(line);
}

void kshell_line_delete(kshell_line_t * const line)
{
	if (line && line->pool)
	{
		mem_free(line->pool, line);
	}
}

void kshell_line_reset(kshell_line_t * const line)
{
	if (!line)
	{
		return;
	}
	line->length = 0;
	line->overflowed = false;
	util_memset(line->buffer, 0, sizeof(line->buffer));
}

kshell_line_state_t kshell_line_add(
		kshell_line_t * const line,
		const char input)
{
	if (!line)
	{
		return KSHELL_LINE_INVALID;
	}
	if (kshell_line_is_end(input))
	{
		return kshell_line_end(line);
	}
	if (line->overflowed)
	{
		return KSHELL_LINE_PENDING;
	}
	if (line->length >= (sizeof(line->buffer) - 1))
	{
		line->overflowed = true;
		return KSHELL_LINE_PENDING;
	}
	if (input == '\b' || input == 127)
	{
		if (line->length == 0)
		{
			return KSHELL_LINE_PENDING;
		}
		line->buffer[line->length - 1] = '\0';
		line->length--;
		return KSHELL_LINE_PENDING;
	}
	line->buffer[line->length] = input;
	line->length++;
	line->buffer[line->length] = '\0';
	return KSHELL_LINE_PENDING;
}

const char * kshell_line_get(const kshell_line_t * const line)
{
	return line ? line->buffer : "";
}

static kshell_line_state_t kshell_line_end(kshell_line_t * const line)
{
	if (line->overflowed)
	{
		kshell_line_reset(line);
		return KSHELL_LINE_TOO_LONG;
	}
	if (line->length == 0)
	{
		return KSHELL_LINE_EMPTY;
	}
	line->buffer[line->length] = '\0';
	return KSHELL_LINE_READY;
}
