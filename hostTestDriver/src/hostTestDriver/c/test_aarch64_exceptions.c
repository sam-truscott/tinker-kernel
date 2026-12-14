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
#include "../../../../archAArch64/src/archAArch64/headers/aarch64_abi.h"
#include "../../../../archAArch64/src/archAArch64/headers/aarch64_esr.h"
#include "../../../../archAArch64/src/archAArch64/headers/aarch64_vec.h"

/* the syndromes the QEMU self-test saw: an SVC #0, and a data abort from the same level with an alignment fault */
#define TEST_ESR_SVC 0x56000000u
#define TEST_ESR_ALIGNMENT_FAULT 0x96000021u

static void test_aarch64_esr_decode(void)
{
	kernel_assert("SVC class", aarch64_esr_get_class(TEST_ESR_SVC) == AARCH64_ESR_CLASS_SVC_A64);
	kernel_assert("data abort class", aarch64_esr_get_class(TEST_ESR_ALIGNMENT_FAULT) == AARCH64_ESR_CLASS_DATA_ABORT_SAME);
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

/* the data abort the self-test takes on an unmapped address (a translation fault at level 3), and other fault statuses */
#define TEST_ESR_TRANSLATION_FAULT 0x96000007u
#define TEST_ESR_PERMISSION_FAULT 0x9600004Fu
#define TEST_ESR_ACCESS_FLAG_FAULT 0x9600000Bu

static void test_aarch64_esr_translation_fault(void)
{
	kernel_assert("translation fault at level 3", aarch64_esr_is_translation_fault(TEST_ESR_TRANSLATION_FAULT));
	kernel_assert("translation fault at level 0", aarch64_esr_is_translation_fault(0x96000004u));
	kernel_assert("a permission fault isn't a translation fault", !aarch64_esr_is_translation_fault(TEST_ESR_PERMISSION_FAULT));
	kernel_assert("an access flag fault isn't a translation fault", !aarch64_esr_is_translation_fault(TEST_ESR_ACCESS_FLAG_FAULT));
	kernel_assert("an alignment fault isn't a translation fault", !aarch64_esr_is_translation_fault(TEST_ESR_ALIGNMENT_FAULT));
	kernel_assert("an address size fault isn't a translation fault", !aarch64_esr_is_translation_fault(0x96000003u));
}

static void test_aarch64_esr_permission_fault(void)
{
	kernel_assert("permission fault at level 3", aarch64_esr_is_permission_fault(TEST_ESR_PERMISSION_FAULT));
	kernel_assert("permission fault at level 1", aarch64_esr_is_permission_fault(0x9200000Du));
	kernel_assert("a translation fault isn't a permission fault", !aarch64_esr_is_permission_fault(TEST_ESR_TRANSLATION_FAULT));
	kernel_assert("an access flag fault isn't a permission fault", !aarch64_esr_is_permission_fault(TEST_ESR_ACCESS_FLAG_FAULT));
	kernel_assert("an alignment fault isn't a permission fault", !aarch64_esr_is_permission_fault(TEST_ESR_ALIGNMENT_FAULT));
}

static void test_aarch64_syscall_registers(void)
{
	kernel_assert("the number is in x8", aarch64_syscall_param_register(0) == 8);
	kernel_assert("parameter 1 is in x0", aarch64_syscall_param_register(1) == 0);
	kernel_assert("parameter 7 is in x6", aarch64_syscall_param_register(7) == 6);
	kernel_assert("no parameter 8", aarch64_syscall_param_register(8) == AARCH64_NO_REGISTER);
	kernel_assert("no parameter 255", aarch64_syscall_param_register(255) == AARCH64_NO_REGISTER);
}

static void test_aarch64_user_pstate(void)
{
	kernel_assert("a clean state is EL0t with only FIQ masked", aarch64_pstate_for_user(0) == 0x40ull);
	kernel_assert("the condition flags are kept", aarch64_pstate_for_user(0xF0000000ull) == 0xF0000040ull);
	kernel_assert("EL1h is refused", aarch64_pstate_for_user(0x5ull) == 0x40ull);
	kernel_assert("masked IRQ and debug are refused, FIQ stays masked", aarch64_pstate_for_user(0x3C0ull) == 0x40ull);
	kernel_assert("AArch32 is refused", aarch64_pstate_for_user(0x10ull) == 0x40ull);
	kernel_assert("only the flags survive a mixed state", aarch64_pstate_for_user(0x600003C5ull) == 0x60000040ull);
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
	test_aarch64_esr_translation_fault();
	test_aarch64_esr_permission_fault();
	test_aarch64_syscall_registers();
	test_aarch64_user_pstate();
	test_aarch64_vec_index();
}
