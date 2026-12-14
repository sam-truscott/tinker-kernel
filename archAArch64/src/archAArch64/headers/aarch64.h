/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */
#ifndef AARCH64_H_
#define AARCH64_H_

#include "tgt_types.h"

/* the exception level (1 once the boot code has dropped from EL2) */
uint8_t aarch64_get_exception_level(void);

/* the generic timer's physical count since the counter was reset (power on, on a real board) and the frequency the firmware set */
mem_t aarch64_get_counter(void);

mem_t aarch64_get_counter_frequency(void);

/* DAIF as MRS reads it: the F (FIQ) mask is bit 6 */
#define AARCH64_DAIF_F 0x40u

uint32_t aarch64_get_daif(void);

/* the syndrome and the faulting address of the last exception taken to EL1 (FAR is only valid for aborts and alignment faults) */
uint32_t aarch64_get_esr(void);

mem_t aarch64_get_far(void);

void aarch64_set_vector_base(const mem_t vector_base);

#endif /* AARCH64_H_ */
