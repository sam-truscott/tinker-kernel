/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */

#include "aarch64_esr.h"

const char * aarch64_esr_class_name(const uint32_t exception_class)
{
	switch (exception_class)
	{
	case AARCH64_ESR_CLASS_UNKNOWN:
		return "undefined instruction";
	case AARCH64_ESR_CLASS_FP_ACCESS:
		return "FP/SIMD access";
	case AARCH64_ESR_CLASS_SVC_A64:
		return "SVC";
	case AARCH64_ESR_CLASS_INSTRUCTION_ABORT_LOWER:
		return "instruction abort from a lower level";
	case AARCH64_ESR_CLASS_INSTRUCTION_ABORT_SAME:
		return "instruction abort";
	case AARCH64_ESR_CLASS_PC_ALIGNMENT:
		return "PC alignment";
	case AARCH64_ESR_CLASS_DATA_ABORT_LOWER:
		return "data abort from a lower level";
	case AARCH64_ESR_CLASS_DATA_ABORT_SAME:
		return "data abort";
	case AARCH64_ESR_CLASS_SP_ALIGNMENT:
		return "SP alignment";
	case AARCH64_ESR_CLASS_SERROR:
		return "SError";
	default:
		return "other";
	}
}
