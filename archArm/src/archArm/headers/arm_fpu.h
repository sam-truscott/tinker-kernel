/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2013] Samuel Steven Truscott
 *  All Rights Reserved.
 */

#ifndef ARM_FPU_H_
#define ARM_FPU_H_

#include "tgt_types.h"

/*
 * Gives CP10/CP11 (VFP/NEON) full access, leaves FPEXC.EN clear so the first use traps (lazy switching),
 * and records what the CPU has. The kernel itself is soft-float and never touches the FPU.
 */
void arm_fpu_initialise(void);

bool_t arm_fpu_is_present(void);

/* 0 without an FPU, otherwise 16 (VFPv2, VFPv3-D16) or 32 (NEON) */
uint32_t arm_fpu_get_double_register_count(void);

/* all of these do nothing without an FPU */
bool_t arm_fpu_is_enabled(void);

/* sets or clears FPEXC.EN only, the registers keep their values */
void arm_fpu_enable(void);

void arm_fpu_disable(void);

/*
 * writes every register the CPU has plus FPSCR, FPEXC and, if FPEXC.EX is set, FPINST/FPINST2. The FPU must be
 * enabled. Leaves FPEXC as EN only (EX and FP2V cleared) so the next owner's loads can't bounce.
 */
void arm_fpu_save(fp_block_t * const block);

/* the reverse of save; the FPU must be enabled and is left enabled (with the block's own FPEXC, EX included) */
void arm_fpu_load(const fp_block_t * const block);

/* every register and FPSCR to zero and FPEXC to EN only; the FPU must be enabled and is left enabled */
void arm_fpu_zero(void);

#endif /* ARM_FPU_H_ */
