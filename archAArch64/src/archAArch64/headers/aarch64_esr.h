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

/* ESR_EL1: the exception class is bits 31:26 and the rest is the syndrome, whose meaning depends on the class */
#define AARCH64_ESR_CLASS_SHIFT 26u
#define AARCH64_ESR_CLASS_MASK 0x3Fu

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

static inline uint32_t aarch64_esr_get_class(const uint32_t esr)
{
	return (esr >> AARCH64_ESR_CLASS_SHIFT) & AARCH64_ESR_CLASS_MASK;
}

static inline bool_t aarch64_esr_is_abort(const uint32_t exception_class)
{
	return exception_class == AARCH64_ESR_CLASS_INSTRUCTION_ABORT_LOWER
		|| exception_class == AARCH64_ESR_CLASS_INSTRUCTION_ABORT_SAME
		|| exception_class == AARCH64_ESR_CLASS_DATA_ABORT_LOWER
		|| exception_class == AARCH64_ESR_CLASS_DATA_ABORT_SAME;
}

/* the fault status of an abort is ISS bits 5:0: 0b0001xx is a translation fault (nothing mapped), xx being the table level */
#define AARCH64_ESR_FAULT_STATUS_MASK 0x3Cu
#define AARCH64_ESR_FAULT_TRANSLATION 0x04u

static inline bool_t aarch64_esr_is_translation_fault(const uint32_t esr)
{
	return (esr & AARCH64_ESR_FAULT_STATUS_MASK) == AARCH64_ESR_FAULT_TRANSLATION;
}

/* 0b0011xx is a permission fault: the page is mapped but its AP, UXN or PXN bits forbid the access */
#define AARCH64_ESR_FAULT_PERMISSION 0x0Cu

static inline bool_t aarch64_esr_is_permission_fault(const uint32_t esr)
{
	return (esr & AARCH64_ESR_FAULT_STATUS_MASK) == AARCH64_ESR_FAULT_PERMISSION;
}

/* a class the kernel doesn't decode gets a generic name: it is still reported with its number */
const char * aarch64_esr_class_name(const uint32_t exception_class);

#endif /* AARCH64_ESR_H_ */
