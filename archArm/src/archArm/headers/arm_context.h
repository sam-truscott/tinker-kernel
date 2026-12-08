/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */

#ifndef ARM_CONTEXT_H_
#define ARM_CONTEXT_H_

#include <stddef.h>

#include "arm_vec.h"
#include "process/fp_block.h"

/*
 * What a thread's tgt_context_t actually points at. The frame is the overlay on the exception stack, so it must
 * be first and is the only part tgt_load_context/tgt_save_context copy. The FP state lives beside it so that
 * exceptions don't have to push the VFP registers.
 */
typedef struct arm_thread_context_t
{
	tgt_context_internal_t frame;
	fp_block_t fp;
} arm_thread_context_t;

_Static_assert(offsetof(arm_thread_context_t, frame) == 0, "the frame must be the first member");

#endif /* ARM_CONTEXT_H_ */
