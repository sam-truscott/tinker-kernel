/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */

#ifndef FP_BLOCK_H_
#define FP_BLOCK_H_

#include "tgt_types.h"
#include "memory/mem_pool.h"

/*
 * A thread's saved FPU state. The registers are 32 bit words so that the block only needs word alignment, as the
 * save and restore instructions do. A port with FPCR and FPSR instead of the VFP's FPSCR and FPEXC (AArch64)
 * defines FP_BLOCK_FPCR_FPSR in tgt_mem.h and gets the second layout.
 */
#ifndef FP_BLOCK_FPCR_FPSR

/* the most double registers any supported FPU has (NEON: d0-d31), the block always has room for all of them */
#define FP_BLOCK_DOUBLE_REGISTERS 32u
#define FP_BLOCK_REGISTER_WORDS (FP_BLOCK_DOUBLE_REGISTERS * 2u)

/* round to nearest, no exception trapping */
#define FP_BLOCK_FPSCR_DEFAULT 0u

/* d0 is words 0 and 1, and so on */
struct fp_block_t
{
	uint32_t registers[FP_BLOCK_REGISTER_WORDS];
	uint32_t fpscr;
	uint32_t fpexc;
	uint32_t fpinst;
	uint32_t fpinst2;
};

#else

/* v0-v31 are 128 bits each: v0 is words 0 to 3, and so on. Zero is the default of FPCR and FPSR */
#define FP_BLOCK_VECTOR_REGISTERS 32u
#define FP_BLOCK_REGISTER_WORDS (FP_BLOCK_VECTOR_REGISTERS * 4u)

struct fp_block_t
{
	uint32_t registers[FP_BLOCK_REGISTER_WORDS];
	uint32_t fpcr;
	uint32_t fpsr;
};

#endif /* FP_BLOCK_FPCR_FPSR */

/* zeroes the registers and sets the control registers to their defaults */
void fp_block_initialise(fp_block_t * const block);

/* NULL if the pool is out of memory */
fp_block_t * fp_block_create(mem_pool_info_t * const pool);

/* releases ownership if the block has it, then frees it */
void fp_block_destroy(
		mem_pool_info_t * const pool,
		fp_block_t * const block);

/*
 * Single core, so there is one owner: the block whose values are currently live in the FPU registers,
 * or NULL if they belong to nobody (or, after boot, haven't been used yet).
 */
fp_block_t * fp_owner_get(void);

void fp_owner_set(fp_block_t * const block);

bool_t fp_owner_is(const fp_block_t * const block);

/* clears the owner if it is this block - for a block that is about to be freed. Never saves anything. */
void fp_owner_release(const fp_block_t * const block);

/*
 * A thread is about to use the FPU. If the block isn't the owner this saves the owner's registers (if any), zeroes
 * every register and FPSCR so nothing of the previous owner is visible, loads the block and makes it the owner.
 * The FPU is left enabled.
 */
void fp_owner_acquire(fp_block_t * const block);

/* a thread is about to run: its FPU use traps (FPU disabled) unless its block is the owner and so holds the registers */
void fp_owner_switch_to(const fp_block_t * const block);

#endif /* FP_BLOCK_H_ */
