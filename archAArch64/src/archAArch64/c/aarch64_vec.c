/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */

#include "aarch64_vec.h"

#include "aarch64.h"
#include "aarch64_context.h"
#include "kernel_assert.h"
#include "tgt.h"

/* the vector table, and the page it is in, are in aarch64_vectors.S */
extern const uint8_t aarch64_vector_page[];

static aarch64_vec_handler_t * installed_handler = NULL;

static const char * const source_names[AARCH64_VEC_SOURCE_COUNT] =
{
	"current level SP0",
	"current level SPx",
	"lower level AArch64",
	"lower level AArch32"
};

static const char * const type_names[AARCH64_VEC_TYPE_COUNT] =
{
	"sync",
	"IRQ",
	"FIQ",
	"SError"
};

const char * aarch64_vec_source_name(const aarch64_vec_t vector)
{
	const uint32_t source = aarch64_vec_get_source(vector);
	return source < AARCH64_VEC_SOURCE_COUNT ? source_names[source] : "unknown";
}

const char * aarch64_vec_type_name(const aarch64_vec_t vector)
{
	return type_names[aarch64_vec_get_type(vector)];
}

void aarch64_vec_install(aarch64_vec_handler_t * const handler)
{
	installed_handler = handler;
	aarch64_set_vector_base((mem_t)aarch64_vector_page);
}

void aarch64_vec_dispatch(
		tgt_context_t * const context,
		const aarch64_vec_t vector)
{
	kernel_assert("exception taken with no handler installed", installed_handler != NULL);
	installed_handler(vector, context);
}

mem_t tgt_get_vector_page(void)
{
	return (mem_t)aarch64_vector_page;
}
