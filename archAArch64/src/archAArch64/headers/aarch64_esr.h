/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */
#ifndef AARCH64_ESR_H_
#define AARCH64_ESR_H_

#include "tgt_types.h"

/* ESR_EL1: the exception class is bits 31:26 and the rest is the syndrome (ISS), whose meaning depends on the class */
#define AARCH64_ESR_CLASS_SHIFT 26u
#define AARCH64_ESR_CLASS_MASK 0x3Fu
#define AARCH64_ESR_ISS_MASK 0x1FFFFFFu
#define AARCH64_ESR_SVC_IMMEDIATE_MASK 0xFFFFu
#define AARCH64_ESR_FAULT_STATUS_MASK 0x3Fu

#define AARCH64_ESR_CLASS_UNKNOWN 0x00u
#define AARCH64_ESR_CLASS_FP_ACCESS 0x07u
#define AARCH64_ESR_CLASS_SVC_A64 0x15u
#define AARCH64_ESR_CLASS_INSTRUCTION_ABORT_LOWER 0x20u
#define AARCH64_ESR_CLASS_INSTRUCTION_ABORT_SAME 0x21u
#define AARCH64_ESR_CLASS_PC_ALIGNMENT 0x22u
#define AARCH64_ESR_CLASS_DATA_ABORT_LOWER 0x24u
#define AARCH64_ESR_CLASS_DATA_ABORT_SAME 0x25u
#define AARCH64_ESR_CLASS_SP_ALIGNMENT 0x26u
#define AARCH64_ESR_CLASS_SERROR 0x2Fu

/* for data and instruction aborts the fault status is ISS bits 5:0, for example 0x21 is an alignment fault */
#define AARCH64_ESR_FAULT_ALIGNMENT 0x21u

static inline uint32_t aarch64_esr_get_class(const uint32_t esr)
{
	return (esr >> AARCH64_ESR_CLASS_SHIFT) & AARCH64_ESR_CLASS_MASK;
}

static inline uint32_t aarch64_esr_get_iss(const uint32_t esr)
{
	return esr & AARCH64_ESR_ISS_MASK;
}

static inline uint32_t aarch64_esr_get_svc_immediate(const uint32_t esr)
{
	return esr & AARCH64_ESR_SVC_IMMEDIATE_MASK;
}

static inline uint32_t aarch64_esr_get_fault_status(const uint32_t esr)
{
	return esr & AARCH64_ESR_FAULT_STATUS_MASK;
}

static inline bool_t aarch64_esr_is_abort(const uint32_t exception_class)
{
	return exception_class == AARCH64_ESR_CLASS_INSTRUCTION_ABORT_LOWER
		|| exception_class == AARCH64_ESR_CLASS_INSTRUCTION_ABORT_SAME
		|| exception_class == AARCH64_ESR_CLASS_DATA_ABORT_LOWER
		|| exception_class == AARCH64_ESR_CLASS_DATA_ABORT_SAME;
}

/* a class the kernel doesn't decode gets a generic name: it is still reported with its number */
const char * aarch64_esr_class_name(const uint32_t exception_class);

#endif /* AARCH64_ESR_H_ */
