/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */
#ifndef AARCH64_FPU_H_
#define AARCH64_FPU_H_

#include "tgt_types.h"
#include "process/fp_block.h"

/* all in aarch64_fpu.S, and need FP/SIMD access to be enabled: v0-v31 to or from FP_BLOCK_REGISTER_WORDS words, v0 first */
void aarch64_fpu_store_registers(uint32_t * const words);

void aarch64_fpu_load_registers(const uint32_t * const words);

uint32_t aarch64_fpu_get_fpcr(void);

uint32_t aarch64_fpu_get_fpsr(void);

void aarch64_fpu_set_fpcr(const uint32_t value);

void aarch64_fpu_set_fpsr(const uint32_t value);

#endif /* AARCH64_FPU_H_ */
