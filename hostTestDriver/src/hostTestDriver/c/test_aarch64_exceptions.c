/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */

#include "driver_tests.h"

#include "kernel_assert.h"
/* pure helpers, so they are included by path rather than putting the AArch64 headers on the host's include path */
#include "../../../../archAArch64/src/archAArch64/headers/aarch64_esr.h"
#include "../../../../archAArch64/src/archAArch64/headers/aarch64_vec.h"

/* the syndromes the QEMU self-test saw: an SVC #0, and a data abort from the same level with an alignment fault */
#define TEST_ESR_SVC 0x56000000u
#define TEST_ESR_ALIGNMENT_FAULT 0x96000021u

static void test_aarch64_esr_decode(void)
{
	kernel_assert("SVC class", aarch64_esr_get_class(TEST_ESR_SVC) == AARCH64_ESR_CLASS_SVC_A64);
	kernel_assert("SVC immediate", aarch64_esr_get_svc_immediate(TEST_ESR_SVC | 0x1234u) == 0x1234u);
	kernel_assert("SVC has no ISS bits beyond its immediate", aarch64_esr_get_iss(TEST_ESR_SVC) == 0u);
	kernel_assert("data abort class", aarch64_esr_get_class(TEST_ESR_ALIGNMENT_FAULT) == AARCH64_ESR_CLASS_DATA_ABORT_SAME);
	kernel_assert("alignment fault status", aarch64_esr_get_fault_status(TEST_ESR_ALIGNMENT_FAULT) == AARCH64_ESR_FAULT_ALIGNMENT);
	kernel_assert("class of an undefined instruction", aarch64_esr_get_class(0x02000000u) == AARCH64_ESR_CLASS_UNKNOWN);
	kernel_assert("the top class", aarch64_esr_get_class(0xFFFFFFFFu) == AARCH64_ESR_CLASS_MASK);
}

static void test_aarch64_esr_abort(void)
{
	kernel_assert("instruction abort from a lower level", aarch64_esr_is_abort(AARCH64_ESR_CLASS_INSTRUCTION_ABORT_LOWER));
	kernel_assert("instruction abort", aarch64_esr_is_abort(AARCH64_ESR_CLASS_INSTRUCTION_ABORT_SAME));
	kernel_assert("data abort from a lower level", aarch64_esr_is_abort(AARCH64_ESR_CLASS_DATA_ABORT_LOWER));
	kernel_assert("data abort", aarch64_esr_is_abort(AARCH64_ESR_CLASS_DATA_ABORT_SAME));
	kernel_assert("SVC isn't an abort", !aarch64_esr_is_abort(AARCH64_ESR_CLASS_SVC_A64));
	kernel_assert("undefined instruction isn't an abort", !aarch64_esr_is_abort(AARCH64_ESR_CLASS_UNKNOWN));
	kernel_assert("SError isn't an abort", !aarch64_esr_is_abort(AARCH64_ESR_CLASS_SERROR));
}

/* the vectors are in the architecture's order: each source has sync, IRQ, FIQ then SError */
static void test_aarch64_vec_index(void)
{
	kernel_assert("vector 0 source", aarch64_vec_get_source(0) == AARCH64_VEC_SOURCE_CURRENT_SP0);
	kernel_assert("vector 0 type", aarch64_vec_get_type(0) == AARCH64_VEC_TYPE_SYNC);
	kernel_assert("vector 4 source", aarch64_vec_get_source(4) == AARCH64_VEC_SOURCE_CURRENT_SPX);
	kernel_assert("vector 4 type", aarch64_vec_get_type(4) == AARCH64_VEC_TYPE_SYNC);
	kernel_assert("vector 9 source", aarch64_vec_get_source(9) == AARCH64_VEC_SOURCE_LOWER_A64);
	kernel_assert("vector 9 type", aarch64_vec_get_type(9) == AARCH64_VEC_TYPE_IRQ);
	kernel_assert("vector 14 source", aarch64_vec_get_source(14) == AARCH64_VEC_SOURCE_LOWER_A32);
	kernel_assert("vector 14 type", aarch64_vec_get_type(14) == AARCH64_VEC_TYPE_FIQ);
	kernel_assert("vector 15 type", aarch64_vec_get_type(15) == AARCH64_VEC_TYPE_SERROR);
}

void test_aarch64_exceptions(void)
{
	test_aarch64_esr_decode();
	test_aarch64_esr_abort();
	test_aarch64_vec_index();
}
