/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */
#ifndef AARCH64_VEC_H_
#define AARCH64_VEC_H_

#include "tgt_types.h"

/*
 * The 16 vectors are four sources of four types. A vector is its index in the table: source * 4 + type.
 * The kernel runs at EL1 on SP_EL1 (SPx), so SP0 vectors and 32 bit lower levels are never expected.
 */
#define AARCH64_VEC_SOURCE_COUNT 4u
#define AARCH64_VEC_TYPE_COUNT 4u

#define AARCH64_VEC_SOURCE_CURRENT_SP0 0u
#define AARCH64_VEC_SOURCE_CURRENT_SPX 1u
#define AARCH64_VEC_SOURCE_LOWER_A64 2u
#define AARCH64_VEC_SOURCE_LOWER_A32 3u

#define AARCH64_VEC_TYPE_SYNC 0u
#define AARCH64_VEC_TYPE_IRQ 1u
#define AARCH64_VEC_TYPE_FIQ 2u
#define AARCH64_VEC_TYPE_SERROR 3u

typedef uint8_t aarch64_vec_t;

typedef void aarch64_vec_handler_t(
		const aarch64_vec_t vector,
		tgt_context_t * const context);

static inline uint32_t aarch64_vec_get_source(const aarch64_vec_t vector)
{
	return vector / AARCH64_VEC_TYPE_COUNT;
}

static inline uint32_t aarch64_vec_get_type(const aarch64_vec_t vector)
{
	return vector % AARCH64_VEC_TYPE_COUNT;
}

const char * aarch64_vec_source_name(const aarch64_vec_t vector);

const char * aarch64_vec_type_name(const aarch64_vec_t vector);

/* the vector table, and the page it is in, are in aarch64_vectors.S */
extern const uint8_t aarch64_vector_page[];

/* only called by the vector stubs in aarch64_vectors.S, once they have saved the context on the stack */
void aarch64_vec_dispatch(
		tgt_context_t * const context,
		const aarch64_vec_t vector);

/* points VBAR_EL1 at the vector table; the handler is called with the context of every exception, with FIQ masked */
void aarch64_vec_install(aarch64_vec_handler_t * const handler);

/* moves VBAR_EL1 to the page at TGT_VECTOR_PAGE_ADDRESS: the MMU must be on with the vector page mapped there */
void aarch64_vec_use_high_vectors(void);

#endif /* AARCH64_VEC_H_ */
