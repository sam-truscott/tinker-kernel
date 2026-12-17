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
#include "aarch64_fpu.h"
#include "bsp_aarch64.h"
#include "kernel_assert.h"
#include "kernel_panic.h"
#include "console/print_out.h"
#include "process/process_list.h"
#include "tinker_api.h"

/*
 * A self-test of user mode for debug builds (and release builds given -PexceptionSelfTest). The kernel process gets a
 * thread that starts six processes, one per test, which the scheduler then runs one at a time as each one ends:
 * the first makes a system call with all seven parameters, and the others each do something a user process may not,
 * which the kernel must treat as a fatal program error of that thread and carry on:
 *   - read kernel memory, write to a read-only page (its own code), execute a page that is not executable (its stack),
 *     read the vector page (each must be a permission fault at the address, so it is the AP, UXN and PXN bits and
 *     not a missing mapping)
 *   - execute an undefined instruction
 * The bsp checks each one as it happens (bsp_aarch64_el0test_fault), and prints that the test passed after the last.
 * The test code is in .api, which every process can execute.
 *
 * The last test is of FP/SIMD switching, which needs threads that share memory: three threads of the kernel process,
 * below the test processes in priority so that they start once those have ended. They hand over to each other by
 * messages down pipes (a thread that waits for one lets the others run, so a tick can't change the order), and each checks
 * v0-v31, FPCR and FPSR. The first fills them and waits. The second must find them zero (the first thread's values
 * are still live until the kernel takes them) and fills them with its own. The first must find its own again, and
 * ends as the owner of the registers. The second finds its own again and ends as the owner. The third has never used
 * FP/SIMD and must find them zero, not the last owner's values. A thread that finds anything else records which
 * check failed (el0test_fp_failure), which the bsp acts on when the third reports (with the system call that the
 * first test makes). A fault in these threads fails the test too.
 */

#define EL0TEST_API __attribute__((section(".api")))

#define EL0TEST_DRIVER_PRIORITY (BSP_AARCH64_SELFTEST_PRIORITY + 20)
/* each test process is one priority below the one before, so a timer tick can't change their order */
#define EL0TEST_PRIORITY (BSP_AARCH64_SELFTEST_PRIORITY + 15)
#define EL0TEST_FP_PRIORITY (BSP_AARCH64_SELFTEST_PRIORITY + 5)
#define EL0TEST_DRIVER_STACK 0x2000
#define EL0TEST_STACK 0x1000
#define EL0TEST_FP_STACK 0x1000
#define EL0TEST_HEAP 0x1000

#define EL0TEST_STEP_SYSCALL 0u
#define EL0TEST_STEP_READ_KERNEL 1u
#define EL0TEST_STEP_WRITE_READ_ONLY 2u
#define EL0TEST_STEP_EXECUTE_DATA 3u
#define EL0TEST_STEP_READ_VECTORS 4u
#define EL0TEST_STEP_UNDEFINED 5u
#define EL0TEST_STEP_FP 6u
#define EL0TEST_STEPS 7u

#define EL0TEST_PSTATE_MODE_MASK 0x1Fu

/* what the FP/SIMD threads put in v0-v31 (word n is the seed plus n steps), FPCR and FPSR, and what a thread that hasn't used them must find */
typedef struct
{
	uint32_t seed;
	uint32_t step;
	uint32_t fpcr;
	uint32_t fpsr;
} el0test_fp_pattern_t;

static const el0test_fp_pattern_t el0test_fp_zero = { 0, 0, 0, 0 };
static const el0test_fp_pattern_t el0test_fp_first_pattern = { 0xA0000000u, 0x01000193u, 0x00C00000u, 0x08000010u };
static const el0test_fp_pattern_t el0test_fp_second_pattern = { 0xB0000000u, 0x01000193u, 0x00400000u, 0x00000003u };

/* each FP/SIMD thread waits for a message in its own pipe; one message of one word is all it takes */
#define EL0TEST_FP_PIPE_FIRST "el0_fp_pipe_1"
#define EL0TEST_FP_PIPE_SECOND "el0_fp_pipe_2"
#define EL0TEST_FP_PIPE_THIRD "el0_fp_pipe_3"
#define EL0TEST_FP_MESSAGE_BYTES 4u
#define EL0TEST_FP_MESSAGES 1u

/* which check of the FP/SIMD test failed first */
#define EL0TEST_FP_CHECK_NONE 0u
#define EL0TEST_FP_CHECK_FIRST_START 1u
#define EL0TEST_FP_CHECK_SECOND_START 2u
#define EL0TEST_FP_CHECK_FIRST_AGAIN 3u
#define EL0TEST_FP_CHECK_SECOND_AGAIN 4u
#define EL0TEST_FP_CHECK_THIRD_START 5u

static volatile uint32_t current_step = EL0TEST_STEP_SYSCALL;

/* threads that may still end by themselves: the one that creates the test processes, and the system call test */
static volatile uint32_t exits_expected = 1;

/* kernel memory: in RAM, which the test processes map for the kernel only */
static volatile mem_t el0test_kernel_data = 0x5555;

/* where the FP/SIMD threads (which are in the kernel process) leave the first check that failed */
static volatile uint32_t el0test_fp_failure = EL0TEST_FP_CHECK_NONE;

static uint32_t el0test_expected_class(const uint32_t step);

/* for the aborts: the address that has to be reported */
static mem_t el0test_expected_address(
		const uint32_t step,
		const tgt_context_t * const context);

static void el0test_create(
		const char * const name,
		thread_entry_point * const entry,
		const uint8_t priority);

static void el0test_syscall(void) EL0TEST_API;

static void el0test_read_kernel(void) EL0TEST_API;

static void el0test_write_read_only(void) EL0TEST_API;

static void el0test_execute_data(void) EL0TEST_API;

static void el0test_read_vectors(void) EL0TEST_API;

static void el0test_undefined(void) EL0TEST_API;

static void el0test_fp_create(void);

static void el0test_fp_first(void);

static void el0test_fp_second(void);

static void el0test_fp_fill(const el0test_fp_pattern_t * const pattern);

static bool_t el0test_fp_holds(const el0test_fp_pattern_t * const pattern);

static void el0test_fp_thread(
		const char * const name,
		thread_entry_point * const entry);

static tinker_pipe_t el0test_fp_inbox(const char * const name);

static tinker_pipe_t el0test_fp_outbox(const char * const name);

static void el0test_fp_wait(const tinker_pipe_t inbox);

static void el0test_fp_wake(const tinker_pipe_t outbox);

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
	__asm__ volatile("str wzr, [%[address]]" : : [address]"r" ((mem_t)&el0test_write_read_only) : "memory");
}

/* the stack is user memory the process can write, so only UXN stops it being executed */
static void el0test_execute_data(void)
{
	mem_t stack_pointer;
	__asm__ volatile("mov %[sp], sp" : [sp]"=r" (stack_pointer));
	((void (*)(void))stack_pointer)();
}

static void el0test_read_vectors(void)
{
	(void)*(volatile mem_t *)TGT_VECTOR_PAGE_ADDRESS;
}

static void el0test_undefined(void)
{
	__asm__ volatile("udf #0");
}

/* only the first failure is kept, as the later ones follow from it */
static void el0test_fp_expect(
		const uint32_t check,
		const el0test_fp_pattern_t * const pattern)
{
	if (el0test_fp_failure == EL0TEST_FP_CHECK_NONE && !el0test_fp_holds(pattern))
	{
		el0test_fp_failure = check;
	}
}

/* the kernel process never exits, so a pipe the test leaves open would stay registered for the whole boot */
static void el0test_fp_release(const tinker_pipe_t pipe)
{
	const return_t result = tinker_close_pipe(pipe);
	if (result != NO_ERROR)
	{
		error_print("EL0 self-test: pipe not closed, error %d\n", (int)result);
	}
}

static void el0test_fp_third(void)
{
	const tinker_pipe_t inbox = el0test_fp_inbox(EL0TEST_FP_PIPE_THIRD);
	el0test_fp_wait(inbox);
	el0test_fp_expect(EL0TEST_FP_CHECK_THIRD_START, &el0test_fp_zero);
	el0test_fp_release(inbox);
	el0test_syscall();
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

/* the third FP/SIMD thread has made its system call, when the other two have ended */
static void el0test_fp_finished(void)
{
	if (el0test_fp_failure != EL0TEST_FP_CHECK_NONE)
	{
		error_print("EL0 self-test: FP/SIMD check %d failed\n", (int)el0test_fp_failure);
		kernel_panic();
	}
	el0test_next_step();
}

/* runs in the kernel process, at EL0, so it makes the processes through the system call a user thread would */
static void el0test_driver(void)
{
	el0test_create("el0_syscall", &el0test_syscall, EL0TEST_PRIORITY);
	el0test_create("el0_read_kernel", &el0test_read_kernel, EL0TEST_PRIORITY - 1);
	el0test_create("el0_write_read_only", &el0test_write_read_only, EL0TEST_PRIORITY - 2);
	el0test_create("el0_execute_data", &el0test_execute_data, EL0TEST_PRIORITY - 3);
	el0test_create("el0_read_vectors", &el0test_read_vectors, EL0TEST_PRIORITY - 4);
	el0test_create("el0_undefined", &el0test_undefined, EL0TEST_PRIORITY - 5);
	el0test_fp_create();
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
		tgt_context_t * const context,
		const mem_t number)
{
	const bool_t from_user = (context->pstate & EL0TEST_PSTATE_MODE_MASK) == AARCH64_PSTATE_EL0T;
	if (number == SYSCALL_TEST && from_user && current_step == EL0TEST_STEP_SYSCALL)
	{
		if (context->gpr[AARCH64_SYSCALL_RESULT_REGISTER] != NO_ERROR)
		{
			el0test_failed("the system call with 7 parameters failed", current_step);
		}
		exits_expected++;
		el0test_next_step();
	}
	else if (number == SYSCALL_TEST && from_user && current_step == EL0TEST_STEP_FP)
	{
		el0test_fp_finished();
	}
	else if (number == SYSCALL_EXIT_THREAD && from_user && current_step < EL0TEST_STEP_FP)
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
	if (step == EL0TEST_STEPS)
	{
		return;
	}
	const uint32_t exception_class = aarch64_esr_get_class(esr);
	if (step == EL0TEST_STEP_SYSCALL || step >= EL0TEST_STEP_FP)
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
	case EL0TEST_STEP_UNDEFINED:
	default:
		return 0;
	}
}

static void el0test_create(
		const char * const name,
		thread_entry_point * const entry,
		const uint8_t priority)
{
	tinker_meminfo_t meminfo =
	{
		.heap_size = EL0TEST_HEAP,
		.stack_size = EL0TEST_STACK,
		.first_part = NULL
	};
	tinker_process_t process = 0;
	const return_t result = tinker_create_process(name, entry, priority, &meminfo, THREAD_FLAG_NONE, &process);
	if (result != NO_ERROR)
	{
		error_print("EL0 self-test: process %s not created, error %d\n", name, (int)result);
	}
}

static void el0test_fp_fill(const el0test_fp_pattern_t * const pattern)
{
	uint32_t words[FP_BLOCK_REGISTER_WORDS];
	for (uint32_t word = 0 ; word < FP_BLOCK_REGISTER_WORDS ; word++)
	{
		words[word] = pattern->seed + word * pattern->step;
	}
	aarch64_fpu_load_registers(words);
	aarch64_fpu_set_fpcr(pattern->fpcr);
	aarch64_fpu_set_fpsr(pattern->fpsr);
}

static bool_t el0test_fp_holds(const el0test_fp_pattern_t * const pattern)
{
	uint32_t words[FP_BLOCK_REGISTER_WORDS];
	aarch64_fpu_store_registers(words);
	bool_t holds = aarch64_fpu_get_fpcr() == pattern->fpcr && aarch64_fpu_get_fpsr() == pattern->fpsr;
	for (uint32_t word = 0 ; word < FP_BLOCK_REGISTER_WORDS ; word++)
	{
		holds = holds && words[word] == pattern->seed + word * pattern->step;
	}
	return holds;
}

/* a pipe that the thread receives its messages from */
static tinker_pipe_t el0test_fp_inbox(const char * const name)
{
	tinker_pipe_t pipe = INVALID_OBJECT_ID;
	const return_t result = tinker_create_pipe(
			&pipe,
			name,
			PIPE_RECEIVE,
			EL0TEST_FP_MESSAGE_BYTES,
			EL0TEST_FP_MESSAGES,
			OBJECT_ACCESS_PRIVATE);
	if (result != NO_ERROR)
	{
		error_print("EL0 self-test: pipe %s not created, error %d\n", name, (int)result);
	}
	return pipe;
}

/* the end of another thread's pipe that sends to it, which waits until that thread has made the pipe */
static tinker_pipe_t el0test_fp_outbox(const char * const name)
{
	tinker_pipe_t pipe = INVALID_OBJECT_ID;
	const return_t result = tinker_open_pipe(
			&pipe,
			name,
			PIPE_SEND,
			EL0TEST_FP_MESSAGE_BYTES,
			EL0TEST_FP_MESSAGES);
	if (result != NO_ERROR)
	{
		error_print("EL0 self-test: pipe %s not opened, error %d\n", name, (int)result);
	}
	return pipe;
}

/* blocks until a message arrives, which lets the other threads run */
static void el0test_fp_wait(const tinker_pipe_t inbox)
{
	uint32_t message = 0;
	uint32_t received = 0;
	const return_t result = tinker_receive_message(inbox, &message, &received, sizeof(message), true);
	if (result != NO_ERROR)
	{
		error_print("EL0 self-test: no message, error %d\n", (int)result);
	}
}

static void el0test_fp_wake(const tinker_pipe_t outbox)
{
	uint32_t message = 1;
	const return_t result = tinker_send_message(outbox, PIPE_TX_SEND_ALL, &message, sizeof(message), true);
	if (result != NO_ERROR)
	{
		error_print("EL0 self-test: message not sent, error %d\n", (int)result);
	}
}

static void el0test_fp_thread(
		const char * const name,
		thread_entry_point * const entry)
{
	tinker_thread_t thread = 0;
	const return_t result = tinker_create_thread(name, entry, EL0TEST_FP_PRIORITY, EL0TEST_FP_STACK, THREAD_FLAG_NONE, &thread);
	if (result != NO_ERROR)
	{
		error_print("EL0 self-test: thread %s not created, error %d\n", name, (int)result);
	}
}

static void el0test_fp_first(void)
{
	const tinker_pipe_t inbox = el0test_fp_inbox(EL0TEST_FP_PIPE_FIRST);
	const tinker_pipe_t outbox = el0test_fp_outbox(EL0TEST_FP_PIPE_SECOND);
	el0test_fp_expect(EL0TEST_FP_CHECK_FIRST_START, &el0test_fp_zero);
	el0test_fp_fill(&el0test_fp_first_pattern);
	el0test_fp_wake(outbox);
	el0test_fp_wait(inbox);
	el0test_fp_expect(EL0TEST_FP_CHECK_FIRST_AGAIN, &el0test_fp_first_pattern);
	el0test_fp_wake(outbox);
	el0test_fp_release(outbox);
	el0test_fp_release(inbox);
}

static void el0test_fp_second(void)
{
	const tinker_pipe_t inbox = el0test_fp_inbox(EL0TEST_FP_PIPE_SECOND);
	const tinker_pipe_t outbox = el0test_fp_outbox(EL0TEST_FP_PIPE_FIRST);
	el0test_fp_wait(inbox);
	el0test_fp_expect(EL0TEST_FP_CHECK_SECOND_START, &el0test_fp_zero);
	el0test_fp_fill(&el0test_fp_second_pattern);
	el0test_fp_wake(outbox);
	el0test_fp_wait(inbox);
	el0test_fp_expect(EL0TEST_FP_CHECK_SECOND_AGAIN, &el0test_fp_second_pattern);
	const tinker_pipe_t third_outbox = el0test_fp_outbox(EL0TEST_FP_PIPE_THIRD);
	el0test_fp_wake(third_outbox);
	el0test_fp_release(third_outbox);
	el0test_fp_release(outbox);
	el0test_fp_release(inbox);
}

static void el0test_fp_create(void)
{
	el0test_fp_thread("el0_fp_first", &el0test_fp_first);
	el0test_fp_thread("el0_fp_second", &el0test_fp_second);
	el0test_fp_thread("el0_fp_third", &el0test_fp_third);
}

#endif /* AARCH64_EXCEPTION_SELFTEST */
