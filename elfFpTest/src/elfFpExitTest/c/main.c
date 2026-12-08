/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */

/*
 * Threads that end while they still own the FPU must leave nothing behind for the threads after them. If the kernel
 * forgot the dead owner, the next trap would save into its freed memory, and a thread made in that memory would be
 * taken for the owner: it would not be zeroed and would run with the dead thread's registers.
 *
 * This only shows when nothing else uses the FPU between a thread ending and the next thread's first use of it
 * (any other FPU user takes the ownership off the dead thread's block and hides the bug), so this app must be the
 * only one in its boot. Then the sequence is fixed: the thread ends, nothing else runs but this app's main thread
 * (sleeping does not allocate), which makes the next thread, which gets the memory just freed (the same sizes are
 * asked of the allocator in the same order each time). See the boot test in scripts/local-verify.sh.
 */

#include "fp_test_common.h"

/* a thread's registers hold pattern + register number in the low word and its complement in the high word */
#define PATTERN_MAIN 0x30000000u
#define PATTERN_GENERATION 0x50000000u
#define PATTERN_STEP 0x01000000u
#define SLEEP_MILLISECONDS 1
#define THREAD_STACK 4096
#define EXIT_GENERATIONS 8u
#define EXIT_WAIT_ROUNDS 5000

static const tinker_time_t pause_time = { 0, SLEEP_MILLISECONDS * ONE_MS_AS_NANOSECONDS };
static volatile uint32_t generation_failures = 0;
static volatile uint32_t generations_checked = 0;
static volatile uint32_t generation_number = 0;

static void pause_thread(void)
{
	tinker_sleep(&pause_time);
}

/* it ends as the FPU's owner: the checks are in what the threads after it see */
static void generation_thread(void)
{
	if (check_registers_are_zero() != 0)
	{
		say("fp-trap-test: FAILED, a thread saw the FPU state of a thread that ended while owning it\n");
		generation_failures = generation_failures + 1u;
	}
	fill_all_registers(PATTERN_GENERATION + generation_number * PATTERN_STEP);
	write_fpscr(FPSCR_ROUND_TOWARDS_PLUS);
	generations_checked = generations_checked + 1u;
}

static uint32_t start_generation(
		const uint8_t priority,
		tinker_thread_t * const thread)
{
	if (tinker_create_thread("fp generation", &generation_thread, priority, THREAD_STACK, 0, thread) != NO_ERROR)
	{
		say("fp-trap-test: FAILED, could not create a thread\n");
		return 1;
	}
	return 0;
}

/* the exit system call removes a thread's object, so asking about it failing means the thread has ended */
static bool_t thread_has_ended(const tinker_thread_t thread)
{
	uint8_t thread_priority = 0;
	return tinker_get_thread_priority(thread, &thread_priority) != NO_ERROR;
}

static uint32_t wait_for_thread_end(const tinker_thread_t thread)
{
	for (int round = 0 ; round < EXIT_WAIT_ROUNDS ; round++)
	{
		if (thread_has_ended(thread))
		{
			return 0;
		}
		pause_thread();
	}
	say("fp-trap-test: FAILED, a thread did not end\n");
	return 1;
}

static uint32_t check_own_registers(void)
{
	if (count_wrong_registers(PATTERN_MAIN) != 0 || (read_fpscr() & FPSCR_ROUNDING_MASK) != FPSCR_ROUND_TOWARDS_ZERO)
	{
		say("fp-trap-test: FAILED, registers changed after a thread ended while owning the FPU\n");
		return 1;
	}
	return 0;
}

static void report_passed(void)
{
	message_t message;
	message_start(&message);
	message_add(&message, "fp-trap-test: thread exit while owner passed " REGISTERS_NAME " (");
	message_add_number(&message, EXIT_GENERATIONS);
	message_add(&message, " threads)\n");
	message_say(&message);
}

/*
 * Each thread fills every register and ends, still the FPU's owner, and is then freed. This thread does not use the
 * FPU while it makes them (so each ending is directly followed by the next thread's first use) and gets its own values
 * back at the end: after a dead owner it has to reload them, not save the dead thread's registers anywhere.
 */
void main(void)
{
	uint32_t failures = 0;
	tinker_thread_t self = 0;
	uint8_t priority = 0;
	if (tinker_get_thread_object(&self) != NO_ERROR || tinker_get_thread_priority(self, &priority) != NO_ERROR)
	{
		say("fp-trap-test: FAILED, could not get this thread's priority\n");
		return;
	}
	fill_all_registers(PATTERN_MAIN);
	write_fpscr(FPSCR_ROUND_TOWARDS_ZERO);
	for (uint32_t generation = 0 ; generation < EXIT_GENERATIONS ; generation++)
	{
		tinker_thread_t thread = 0;
		generation_number = generation;
		failures += start_generation(priority, &thread);
		failures += wait_for_thread_end(thread);
	}
	failures += check_own_registers();
	failures += generation_failures;
	if (generations_checked != EXIT_GENERATIONS)
	{
		say("fp-trap-test: FAILED, not every thread ran\n");
		failures++;
	}
	if (failures == 0)
	{
		report_passed();
	}
	else
	{
		say("fp-trap-test: FAILED\n");
	}
}
