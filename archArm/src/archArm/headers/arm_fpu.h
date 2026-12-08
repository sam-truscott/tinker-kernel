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

#endif /* ARM_FPU_H_ */
