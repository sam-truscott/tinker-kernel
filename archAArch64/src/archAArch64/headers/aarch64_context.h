/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */
#ifndef AARCH64_CONTEXT_H_
#define AARCH64_CONTEXT_H_

#include <stddef.h>

#include "tgt_types.h"
#include "process/fp_block.h"

#define AARCH64_CONTEXT_GPR 31u

/* where aarch64_thread.S finds the entry point and exit function of a thread that has not run yet (callee-saved, so they survive the entry point) */
#define AARCH64_CONTEXT_ENTRY_REGISTER 19u
#define AARCH64_CONTEXT_EXIT_REGISTER 20u
#define AARCH64_CONTEXT_FRAME_POINTER_REGISTER 29u
#define AARCH64_STACK_ALIGNMENT 16u

/* the exception stubs in aarch64_vectors.S build this on the stack, so changing it means changing them too */
typedef struct tgt_context_t
{
	uint64_t gpr[AARCH64_CONTEXT_GPR]; /* x0 to x30 */
	uint64_t sp; /* SP_EL0: the interrupted stack for EL0, unused by the kernel (SP_EL1) */
	uint64_t pc; /* ELR_EL1: where the exception returns to */
	uint64_t pstate; /* SPSR_EL1 */
} tgt_context_internal_t;

/*
 * What a thread's tgt_context_t actually points at. The frame is the overlay on the exception stack, so it must
 * be first and is the only part tgt_load_context/tgt_save_context copy. The FP state lives beside it so that
 * exceptions don't have to push the FP/SIMD registers.
 */
typedef struct aarch64_thread_context_t
{
	tgt_context_internal_t frame;
	fp_block_t fp;
} aarch64_thread_context_t;

_Static_assert(offsetof(aarch64_thread_context_t, frame) == 0, "the frame must be the first member");
_Static_assert(offsetof(tgt_context_internal_t, sp) == 248, "aarch64_vectors.S saves SP_EL0 at 248");
_Static_assert(offsetof(tgt_context_internal_t, pc) == 256, "aarch64_vectors.S saves ELR_EL1 at 256");
_Static_assert(offsetof(tgt_context_internal_t, pstate) == 264, "aarch64_vectors.S saves SPSR_EL1 at 264");
_Static_assert(sizeof(tgt_context_internal_t) == 272, "aarch64_vectors.S reserves 272 bytes, which keeps the stack 16 byte aligned");

#endif /* AARCH64_CONTEXT_H_ */
