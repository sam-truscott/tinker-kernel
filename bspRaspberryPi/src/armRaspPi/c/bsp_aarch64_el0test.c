/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */
#include "bsp_aarch64_el0test.h"

#if defined (AARCH64_EXCEPTION_SELFTEST)

#include "aarch64_abi.h"
#include "aarch64_context.h"
#include "aarch64_esr.h"
#include "kernel_assert.h"
#include "kernel_panic.h"
#include "console/print_out.h"
#include "process/process_list.h"
#include "tinker_api.h"

/*
 * A self-test of user mode for debug builds (and release builds given -PexceptionSelfTest). The kernel process gets a
 * thread that starts seven processes, one per test, which the scheduler then runs one at a time as each one ends:
 * the first makes a system call with all seven parameters, and the others each do something a user process may not,
 * which the kernel must treat as a fatal program error of that thread and carry on:
 *   - read kernel memory, write to a read-only page, execute a page that is not executable, read the vector page
 *     (each must be a permission fault at the address, so it is the AP, UXN and PXN bits and not a missing mapping)
 *   - use FP/SIMD (it traps until stage 7) and execute an undefined instruction
 * The bsp checks each one as it happens (bsp_aarch64_el0test_fault), and prints that the test passed after the last.
 * The test code is in .api, which every process can execute.
 */

#define EL0TEST_API __attribute__((section(".api")))

#define EL0TEST_DRIVER_PRIORITY 20
#define EL0TEST_PRIORITY 10
#define EL0TEST_DRIVER_STACK 0x2000
#define EL0TEST_STACK 0x1000
#define EL0TEST_HEAP 0x1000

#define EL0TEST_STEP_SYSCALL 0u
#define EL0TEST_STEP_READ_KERNEL 1u
#define EL0TEST_STEP_WRITE_READ_ONLY 2u
#define EL0TEST_STEP_EXECUTE_DATA 3u
#define EL0TEST_STEP_READ_VECTORS 4u
#define EL0TEST_STEP_FP 5u
#define EL0TEST_STEP_UNDEFINED 6u
#define EL0TEST_STEPS 7u

#define EL0TEST_PSTATE_MODE_MASK 0x1Fu

static volatile uint32_t current_step = EL0TEST_STEP_SYSCALL;

/* threads that may still end by themselves: the one that creates the test processes, and the system call test */
static volatile uint32_t exits_expected = 1;

/* kernel memory: in RAM, which the test processes map for the kernel only */
static volatile mem_t el0test_kernel_data = 0x5555;

static uint32_t el0test_expected_class(const uint32_t step);

/* for the aborts: the address that has to be reported */
static mem_t el0test_expected_address(
		const uint32_t step,
		const tgt_context_t * const context);

static void el0test_create(
		const char * const name,
		thread_entry_point * const entry);

static void el0test_syscall(void) EL0TEST_API;

static void el0test_read_kernel(void) EL0TEST_API;

static void el0test_write_read_only(void) EL0TEST_API;

static void el0test_execute_data(void) EL0TEST_API;

static void el0test_read_vectors(void) EL0TEST_API;

static void el0test_fp(void) EL0TEST_API;

static void el0test_undefined(void) EL0TEST_API;

static void el0test_syscall(void)
{
	TINKER_API_CALL_7(
			SYSCALL_TEST,
			SYSCALL_TEST_1,
			SYSCALL_TEST_2,
			SYSCALL_TEST_3,
			SYSCALL_TEST_4,
			SYSCALL_TEST_5,
			SYSCALL_TEST_6,
			SYSCALL_TEST_7);
}

static void el0test_read_kernel(void)
{
	(void)el0test_kernel_data;
}

/* the code of the test itself is read-only to user mode */
static void el0test_write_read_only(void)
{
	asm volatile("str wzr, [%[address]]" : : [address]"r" ((mem_t)&el0test_write_read_only) : "memory");
}

/* the stack is user memory the process can write, so only UXN stops it being executed */
static void el0test_execute_data(void)
{
	mem_t stack_pointer;
	asm volatile("mov %[sp], sp" : [sp]"=r" (stack_pointer));
	((void (*)(void))stack_pointer)();
}

static void el0test_read_vectors(void)
{
	(void)*(volatile mem_t *)TGT_VECTOR_PAGE_ADDRESS;
}

static void el0test_fp(void)
{
	asm volatile("fmov d0, xzr");
}

static void el0test_undefined(void)
{
	asm volatile("udf #0");
}

static void el0test_failed(
		const char * const reason,
		const uint32_t step)
{
	error_print("EL0 self-test: step %d failed: %s\n", (int)step, reason);
	kernel_panic();
}

static void el0test_next_step(void)
{
	current_step = current_step + 1u;
	if (current_step == EL0TEST_STEPS)
	{
		printp_out("EL0 self-test passed\n");
	}
}

/* runs in the kernel process, at EL0, so it makes the processes through the system call a user thread would */
static void el0test_driver(void)
{
	el0test_create("el0_syscall", &el0test_syscall);
	el0test_create("el0_read_kernel", &el0test_read_kernel);
	el0test_create("el0_write_read_only", &el0test_write_read_only);
	el0test_create("el0_execute_data", &el0test_execute_data);
	el0test_create("el0_read_vectors", &el0test_read_vectors);
	el0test_create("el0_fp", &el0test_fp);
	el0test_create("el0_undefined", &el0test_undefined);
}

void bsp_aarch64_el0test_start(process_t * const kernel_process)
{
	const return_t result = proc_create_thread(
			kernel_process,
			"el0_selftest",
			&el0test_driver,
			EL0TEST_DRIVER_PRIORITY,
			EL0TEST_DRIVER_STACK,
			THREAD_FLAG_NONE,
			NULL,
			NULL);
	kernel_assert("EL0 self-test thread not created", result == NO_ERROR);
}

void bsp_aarch64_el0test_syscall(
		interrupt_controller_t * const controller,
		tgt_context_t * const context,
		const mem_t number)
{
	const bool_t from_user = (context->pstate & EL0TEST_PSTATE_MODE_MASK) == AARCH64_PSTATE_EL0T;
	if (number == SYSCALL_LOAD_THREAD)
	{
		int_context_switch_interrupt(controller, context);
	}
	else if (number == SYSCALL_TEST && from_user && current_step == EL0TEST_STEP_SYSCALL)
	{
		if (context->gpr[AARCH64_SYSCALL_RESULT_REGISTER] != NO_ERROR)
		{
			el0test_failed("the system call with 7 parameters failed", current_step);
		}
		exits_expected++;
		el0test_next_step();
	}
	else if (number == SYSCALL_EXIT_THREAD && from_user && current_step < EL0TEST_STEPS)
	{
		if (exits_expected == 0)
		{
			el0test_failed("the test ended without its fault", current_step);
		}
		exits_expected--;
	}
}

void bsp_aarch64_el0test_fault(
		const uint32_t esr,
		const mem_t fault_address,
		const tgt_context_t * const context)
{
	const uint32_t step = current_step;
	const uint32_t exception_class = aarch64_esr_get_class(esr);
	if (step == EL0TEST_STEP_SYSCALL || step >= EL0TEST_STEPS)
	{
		el0test_failed("a fault with no test expecting one", step);
	}
	if (exception_class != el0test_expected_class(step))
	{
		el0test_failed("the exception is not the one expected", step);
	}
	if (aarch64_esr_is_abort(exception_class)
		&& (!aarch64_esr_is_permission_fault(esr) || fault_address != el0test_expected_address(step, context)))
	{
		el0test_failed("not a permission fault at the expected address", step);
	}
	el0test_next_step();
}

static uint32_t el0test_expected_class(const uint32_t step)
{
	switch (step)
	{
	case EL0TEST_STEP_READ_KERNEL:
	case EL0TEST_STEP_WRITE_READ_ONLY:
	case EL0TEST_STEP_READ_VECTORS:
		return AARCH64_ESR_CLASS_DATA_ABORT_LOWER;
	case EL0TEST_STEP_EXECUTE_DATA:
		return AARCH64_ESR_CLASS_INSTRUCTION_ABORT_LOWER;
	case EL0TEST_STEP_FP:
		return AARCH64_ESR_CLASS_FP_ACCESS;
	case EL0TEST_STEP_UNDEFINED:
		return AARCH64_ESR_CLASS_UNKNOWN;
	case EL0TEST_STEP_SYSCALL:
	default:
		return AARCH64_ESR_CLASS_SVC_A64;
	}
}

static mem_t el0test_expected_address(
		const uint32_t step,
		const tgt_context_t * const context)
{
	switch (step)
	{
	case EL0TEST_STEP_READ_KERNEL:
		return (mem_t)&el0test_kernel_data;
	case EL0TEST_STEP_WRITE_READ_ONLY:
		return (mem_t)&el0test_write_read_only;
	case EL0TEST_STEP_EXECUTE_DATA:
		return context->sp;
	case EL0TEST_STEP_READ_VECTORS:
		return TGT_VECTOR_PAGE_ADDRESS;
	case EL0TEST_STEP_SYSCALL:
	case EL0TEST_STEP_FP:
	case EL0TEST_STEP_UNDEFINED:
	default:
		return 0;
	}
}

static void el0test_create(
		const char * const name,
		thread_entry_point * const entry)
{
	tinker_meminfo_t meminfo =
	{
		.heap_size = EL0TEST_HEAP,
		.stack_size = EL0TEST_STACK,
		.first_part = NULL
	};
	tinker_process_t process = 0;
	const return_t result = tinker_create_process(name, entry, EL0TEST_PRIORITY, &meminfo, THREAD_FLAG_NONE, &process);
	if (result != NO_ERROR)
	{
		error_print("EL0 self-test: process %s not created, error %d\n", name, (int)result);
	}
}

#endif /* AARCH64_EXCEPTION_SELFTEST */
