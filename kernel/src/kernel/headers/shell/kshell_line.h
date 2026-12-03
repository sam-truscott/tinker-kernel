/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */
#ifndef KSHELL_LINE_H_
#define KSHELL_LINE_H_

#include "tinker_api_types.h"
#include "memory/memory_manager.h"

/* includes the '\0' terminator, so a line holds at most KSHELL_MAX_LINE_INPUT - 1 characters */
#define KSHELL_MAX_LINE_INPUT 256

typedef enum kshell_line_state
{
	KSHELL_LINE_INVALID,
	KSHELL_LINE_PENDING,
	KSHELL_LINE_READY,
	KSHELL_LINE_EMPTY,
	KSHELL_LINE_TOO_LONG
} kshell_line_state_t;

typedef struct kshell_line_t kshell_line_t;

kshell_line_t * kshell_line_create(mem_pool_info_t * const pool);

void kshell_line_initialise(
		kshell_line_t * const line,
		mem_pool_info_t * const pool);

void kshell_line_delete(kshell_line_t * const line);

void kshell_line_reset(kshell_line_t * const line);

kshell_line_state_t kshell_line_add(
		kshell_line_t * const line,
		const char input);

const char * kshell_line_get(const kshell_line_t * const line);

#endif /* KSHELL_LINE_H_ */
