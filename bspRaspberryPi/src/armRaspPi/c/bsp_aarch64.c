/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */
#include "board_support.h"
#include "ivt.h"
#include "tgt.h"

#include "aarch64.h"
#include "aarch64_context.h"
#include "aarch64_esr.h"
#include "aarch64_vec.h"
#include "bsp_aarch64.h"

#include "bcm2835_uart.h"
#include "kernel_assert.h"
#include "kernel_panic.h"
#include "kernel_version.h"
#include "console/print_out.h"

/* shared by the Pi 3 and 4; what isn't written yet stops the kernel */

static void bsp_aarch64_vec_handler(
		const aarch64_vec_t vector,
		tgt_context_t * const context);

#if defined (AARCH64_EXCEPTION_SELFTEST)

#define BSP_AARCH64_SELFTEST_NOTHING_EXPECTED 0xFFFFFFFFu
#define BSP_AARCH64_SELFTEST_INSTRUCTION_SIZE 4u

static volatile uint32_t selftest_expected_class = BSP_AARCH64_SELFTEST_NOTHING_EXPECTED;

static void bsp_aarch64_selftest_expect(const uint32_t exception_class)
{
	printp_out("Self-test: raising %s\n", aarch64_esr_class_name(exception_class));
	selftest_expected_class = exception_class;
}

static void bsp_aarch64_selftest_check(void)
{
	if (selftest_expected_class != BSP_AARCH64_SELFTEST_NOTHING_EXPECTED)
	{
		error_print("Self-test: %s was not raised\n", aarch64_esr_class_name(selftest_expected_class));
		kernel_panic();
	}
}

static bool_t bsp_aarch64_selftest_handled(
		const aarch64_vec_t vector,
		const uint32_t exception_class,
		tgt_context_t * const context);

static void bsp_aarch64_selftest(void);
#endif

void bsp_aarch64_initialise(
		const mem_t uart_base,
		const char * const board)
{
	tgt_disable_external_interrupts();
	early_uart_init((const uint8_t *)uart_base);
	printp_out("Tinker %s: %s, EL%d\n", KERNEL_VERSION, board, (int)aarch64_get_exception_level());
	ivt_initialise();
#if defined (AARCH64_EXCEPTION_SELFTEST)
	bsp_aarch64_selftest();
#endif
	tgt_initialise();
}

void bsp_setup(
		interrupt_controller_t * const,
		time_manager_t * const,
		alarm_manager_t * const,
		process_t * const)
{
	aarch64_not_implemented(__func__);
}

void bsp_enable_schedule_timer(void)
{
	aarch64_not_implemented(__func__);
}

mem_t bsp_get_usable_memory_start(void)
{
	extern uint32_t __text_end;
	return (mem_t)&__text_end;
}

mem_t bsp_get_usable_memory_end(void)
{
	aarch64_not_implemented(__func__);
}

mem_t bsp_get_kernel_image_start(void)
{
	extern uint32_t __kernel_start;
	return (mem_t)&__kernel_start;
}

void bsp_write_debug_char(const char character)
{
	early_uart_putc(character);
}

void ivt_initialise(void)
{
	aarch64_vec_install(&bsp_aarch64_vec_handler);
}

/*
 * Every exception stops the kernel: its own faults are bugs, and there are no user processes or interrupt
 * sources until later stages. FIQ is masked on entry and never wanted. The fault address is only valid for aborts.
 */
static void bsp_aarch64_vec_handler(
		const aarch64_vec_t vector,
		tgt_context_t * const context)
{
	const uint32_t esr = aarch64_get_esr();
	kernel_assert("FIQ not masked on vector entry", (aarch64_get_daif() & AARCH64_DAIF_F) != 0);
	const uint32_t exception_class = aarch64_esr_get_class(esr);
	const mem_t fault_address = aarch64_esr_is_abort(exception_class) ? aarch64_get_far() : 0;
	error_print("Exception: %s, %s %s (esr %x, far %P, pc %P, lr %P, pstate %P, frame %P)\n",
			aarch64_esr_class_name(exception_class),
			aarch64_vec_source_name(vector),
			aarch64_vec_type_name(vector),
			esr,
			fault_address,
			(mem_t)context->pc,
			(mem_t)context->gpr[30],
			(mem_t)context->pstate,
			(mem_t)context);
#if defined (AARCH64_EXCEPTION_SELFTEST)
	if (bsp_aarch64_selftest_handled(vector, exception_class, context))
	{
		return;
	}
#endif
	kernel_panic();
}

#if defined (AARCH64_EXCEPTION_SELFTEST)

/*
 * A self-test of the exception code for debug builds (and release builds given -PexceptionSelfTest): the kernel
 * raises an SVC, an undefined instruction and a data abort in turn, and the handler lets it carry on after each.
 * They come from the kernel itself, so they are taken on the current level's SPx vector.
 */

static bool_t bsp_aarch64_selftest_handled(
		const aarch64_vec_t vector,
		const uint32_t exception_class,
		tgt_context_t * const context)
{
	if (exception_class != selftest_expected_class
		|| aarch64_vec_get_source(vector) != AARCH64_VEC_SOURCE_CURRENT_SPX
		|| aarch64_vec_get_type(vector) != AARCH64_VEC_TYPE_SYNC)
	{
		return false;
	}
	selftest_expected_class = BSP_AARCH64_SELFTEST_NOTHING_EXPECTED;
	/* an SVC returns to the instruction after it, the others to the one that faulted */
	if (exception_class != AARCH64_ESR_CLASS_SVC_A64)
	{
		context->pc += BSP_AARCH64_SELFTEST_INSTRUCTION_SIZE;
	}
	return true;
}

static void bsp_aarch64_selftest(void)
{
	bsp_aarch64_selftest_expect(AARCH64_ESR_CLASS_SVC_A64);
	asm volatile("svc #0" : : : "memory");
	bsp_aarch64_selftest_check();

	bsp_aarch64_selftest_expect(AARCH64_ESR_CLASS_UNKNOWN);
	asm volatile("udf #0" : : : "memory");
	bsp_aarch64_selftest_check();

	/* the MMU is off, so memory is device memory and a load that isn't aligned faults */
	bsp_aarch64_selftest_expect(AARCH64_ESR_CLASS_DATA_ABORT_SAME);
	asm volatile("ldr x0, [%[address]]" : : [address]"r" (bsp_get_kernel_image_start() + 1u) : "x0", "memory");
	bsp_aarch64_selftest_check();

	printp_out("Exception self-test passed\n");
}

#endif
