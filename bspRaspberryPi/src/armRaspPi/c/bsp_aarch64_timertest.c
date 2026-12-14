/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */
#include "bsp_aarch64_timertest.h"

#if defined (AARCH64_EXCEPTION_SELFTEST)

#include "aarch64_fpu.h"
#include "config.h"
#include "kernel_assert.h"
#include "console/print_out.h"
#include "process/fp_block.h"
#include "process/process_list.h"
#include "tinker_api.h"

/*
 * A self-test of the scheduler tick and the alarms, for the builds that have the exception self-test, on a board with
 * a tick. Three threads of the kernel process, all below the other self-tests so that those are over by then: two
 * workers of equal priority that never block, each holding a pattern of its own in v0-v31 and checking it again and
 * again, and a monitor of higher priority that sleeps, so each of its wake-ups is an alarm that has to interrupt
 * whichever worker is running. The monitor checks that:
 *   - a sleep lasts at least as long as it was asked to, as the clock saw it
 *   - while it slept for several ticks, both workers got some of the CPU: equal priorities only share it if the tick
 *     pre-empts them
 *   - no worker found its registers changed, wherever the tick fell, so FP/SIMD is switched at any instruction
 * It reports on the console and stops the workers. The code is in the kernel's text, as every thread of the kernel process.
 */

#define TIMERTEST_MONITOR_PRIORITY 4
#define TIMERTEST_WORKER_PRIORITY 2
#define TIMERTEST_STACK 0x2000

#define TIMERTEST_WORKERS 2u
#define TIMERTEST_MAX_ITERATIONS 0xFFFFFFFFu
#define TIMERTEST_SHORT_SLEEP_MS 20u
#define TIMERTEST_TICKS 5u
#define TIMERTEST_LONG_SLEEP_MS (TIMERTEST_TICKS * (1000u / SCHEDULER_HERTZ))

/* worker n's word w is the seed plus n times the worker step plus w times the word step */
#define TIMERTEST_SEED 0xC0000000u
#define TIMERTEST_WORKER_STEP 0x10000000u
#define TIMERTEST_WORD_STEP 0x01000193u

static volatile uint32_t timertest_progress[TIMERTEST_WORKERS];
static volatile bool_t timertest_stop = false;
static volatile bool_t timertest_registers_changed = false;

static void timertest_fill(const uint32_t worker);

static bool_t timertest_holds(const uint32_t worker);

static void timertest_work(const uint32_t worker);

static uint32_t timertest_sleep(const uint32_t milliseconds);

static void timertest_monitor(void);

static uint32_t timertest_pattern(
		const uint32_t worker,
		const uint32_t word)
{
	return TIMERTEST_SEED + worker * TIMERTEST_WORKER_STEP + word * TIMERTEST_WORD_STEP;
}

static void timertest_worker_first(void)
{
	timertest_work(0);
}

static void timertest_worker_second(void)
{
	timertest_work(1);
}

static void timertest_create(
		process_t * const kernel_process,
		const char * const name,
		thread_entry_point * const entry,
		const uint8_t priority)
{
	const return_t result = proc_create_thread(kernel_process, name, entry, priority, TIMERTEST_STACK, THREAD_FLAG_NONE, NULL, NULL);
	kernel_assert("Timer self-test thread not created", result == NO_ERROR);
}

void bsp_aarch64_timertest_start(process_t * const kernel_process)
{
	timertest_create(kernel_process, "timer_worker_1", &timertest_worker_first, TIMERTEST_WORKER_PRIORITY);
	timertest_create(kernel_process, "timer_worker_2", &timertest_worker_second, TIMERTEST_WORKER_PRIORITY);
	timertest_create(kernel_process, "timer_monitor", &timertest_monitor, TIMERTEST_MONITOR_PRIORITY);
}

static void timertest_fill(const uint32_t worker)
{
	uint32_t words[FP_BLOCK_REGISTER_WORDS];
	for (uint32_t word = 0 ; word < FP_BLOCK_REGISTER_WORDS ; word++)
	{
		words[word] = timertest_pattern(worker, word);
	}
	aarch64_fpu_load_registers(words);
}

static bool_t timertest_holds(const uint32_t worker)
{
	uint32_t words[FP_BLOCK_REGISTER_WORDS];
	aarch64_fpu_store_registers(words);
	bool_t holds = true;
	for (uint32_t word = 0 ; word < FP_BLOCK_REGISTER_WORDS ; word++)
	{
		holds = holds && words[word] == timertest_pattern(worker, word);
	}
	return holds;
}

static void timertest_work(const uint32_t worker)
{
	timertest_fill(worker);
	for (uint32_t iteration = 0 ; !timertest_stop && iteration < TIMERTEST_MAX_ITERATIONS ; iteration++)
	{
		timertest_progress[worker]++;
		if (!timertest_holds(worker))
		{
			timertest_registers_changed = true;
		}
	}
}

/* how long the clock says the sleep took, in microseconds */
static uint32_t timertest_sleep(const uint32_t milliseconds)
{
	tinker_time_t wait;
	tinker_time_t before;
	tinker_time_t after;
	tinker_time_t elapsed;
	tinker_time_milliseconds(milliseconds, &wait);
	tinker_get_time(&before);
	tinker_sleep(&wait);
	tinker_get_time(&after);
	tinker_time_sub(&after, &before, &elapsed);
	return tinker_timer_get_microseconds(&elapsed);
}

static void timertest_monitor(void)
{
	const uint32_t short_us = timertest_sleep(TIMERTEST_SHORT_SLEEP_MS);
	const uint32_t first_before = timertest_progress[0];
	const uint32_t second_before = timertest_progress[1];
	const uint32_t long_us = timertest_sleep(TIMERTEST_LONG_SLEEP_MS);
	const bool_t first_ran = timertest_progress[0] != first_before;
	const bool_t second_ran = timertest_progress[1] != second_before;
	timertest_stop = true;
	if (short_us < TIMERTEST_SHORT_SLEEP_MS * 1000u || long_us < TIMERTEST_LONG_SLEEP_MS * 1000u)
	{
		error_print("Timer self-test FAILED: a sleep ended early (%d us, %d us)\n", (int)short_us, (int)long_us);
	}
	else if (!first_ran || !second_ran)
	{
		error_print("Timer self-test FAILED: a worker got no CPU time in %d ticks (first %d, second %d)\n",
				(int)TIMERTEST_TICKS, (int)first_ran, (int)second_ran);
	}
	else if (timertest_registers_changed)
	{
		error_print("Timer self-test FAILED: a tick changed a worker's FP/SIMD registers\n");
	}
	else
	{
		printp_out("Timer self-test passed (slept %d us for %d ms, %d us for %d ms)\n",
				(int)short_us, (int)TIMERTEST_SHORT_SLEEP_MS, (int)long_us, (int)TIMERTEST_LONG_SLEEP_MS);
	}
}

#endif /* AARCH64_EXCEPTION_SELFTEST */
