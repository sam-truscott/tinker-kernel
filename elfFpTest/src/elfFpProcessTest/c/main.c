/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */

/*
 * One FPU process of a pair that are packaged together, to check the FPU state does not leak between processes.
 * The early one starts at once, the late one (FP_PROCESS_LATE) waits first, so it is likely to start after
 * the early one has ended (both print the time, so the log shows whether it did). Each one:
 *  - checks every register and FPSCR read zero when it first uses the FPU, whatever process used it before
 *  - fills every register and FPSCR with a pattern of its own (derived from its process id)
 *  - keeps checking them, without sleeping or yielding, until the timer tick has switched it out a few times
 *    (the late one is usually alone by then, so no tick comes: it only checks for a while)
 *  - then ends while it still owns the FPU
 * FP_TEST_D32 also covers d16-d31, which only a NEON FPU has.
 */

#include "fp_test_common.h"

#define PATTERN_PROCESS 0x40000000u
#define PATTERN_PID_SHIFT 20
#define HOLD_ROUNDS 20
#define SLEEP_MILLISECONDS 1
#define PREEMPTION_GAP_US (20u * 1000u)
#define MAX_ITERATIONS 0x7FFFFFFFu
#define TIMEOUT_US (20u * ONE_SECOND_AS_US)
#define MILLISECOND_US 1000u

#if defined(FP_PROCESS_LATE)
#define PROCESS_NAME "late"
#define PROCESS_ROUNDING FPSCR_ROUND_TOWARDS_PLUS
#define START_DELAY_SECONDS 6
#define REQUIRED_PREEMPTIONS 0u
#define MINIMUM_BUSY_US (300u * 1000u)
#else
#define PROCESS_NAME "early"
#define PROCESS_ROUNDING FPSCR_ROUND_TOWARDS_ZERO
#define START_DELAY_SECONDS 0
#define REQUIRED_PREEMPTIONS 3u
#define MINIMUM_BUSY_US 0u
#endif

static const tinker_time_t pause_time = { 0, SLEEP_MILLISECONDS * ONE_MS_AS_NANOSECONDS };
/* variables, not just the macros, so the comparisons stay valid when a role asks for none (zero) */
static const uint32_t required_preemptions = REQUIRED_PREEMPTIONS;
static const uint32_t minimum_busy_us = MINIMUM_BUSY_US;
#if START_DELAY_SECONDS > 0
static const tinker_time_t start_delay = { START_DELAY_SECONDS, 0 };
#endif

static uint32_t check_registers(const uint32_t pattern)
{
	return count_wrong_registers(pattern) + (((read_fpscr() & FPSCR_ROUNDING_MASK) != PROCESS_ROUNDING) ? 1u : 0u);
}

/*
 * The time between two looks at the registers is microseconds unless this process was switched out,
 * which is what a gap of tens of milliseconds means.
 */
static uint32_t busy_check(
		const uint32_t pattern,
		uint32_t * const preemptions)
{
	uint32_t wrong = 0;
	const uint32_t start = now_microseconds();
	uint32_t previous = start;
	uint32_t elapsed = 0;
	for (uint32_t iteration = 0 ; iteration < MAX_ITERATIONS && (*preemptions < required_preemptions || elapsed < minimum_busy_us) ; iteration++)
	{
		wrong += check_registers(pattern);
		const uint32_t now = now_microseconds();
		*preemptions += ((now - previous) > PREEMPTION_GAP_US) ? 1u : 0u;
		previous = now;
		elapsed = now - start;
		if (elapsed > TIMEOUT_US)
		{
			return wrong + 1u;
		}
	}
	return wrong;
}

static uint32_t sleeping_check(const uint32_t pattern)
{
	uint32_t wrong = 0;
	for (int round = 0 ; round < HOLD_ROUNDS ; round++)
	{
		tinker_sleep(&pause_time);
		wrong += check_registers(pattern);
	}
	return wrong;
}

static void report(
		const uint32_t first_use_ms,
		const uint32_t preemptions)
{
	message_t message;
	message_start(&message);
	message_add(&message, "fp-trap-test: process " PROCESS_NAME " passed " REGISTERS_NAME " (first FPU use at ");
	message_add_number(&message, first_use_ms);
	message_add(&message, " ms, ");
	message_add_number(&message, preemptions);
	message_add(&message, " switches, ends at ");
	message_add_number(&message, now_microseconds() / MILLISECOND_US);
	message_add(&message, " ms)\n");
	message_say(&message);
}

/* returns while still the FPU's owner, so the process ends with its registers live */
void main(void)
{
#if START_DELAY_SECONDS > 0
	tinker_sleep(&start_delay);
#endif
	const uint32_t first_use_ms = now_microseconds() / MILLISECOND_US;
	const uint32_t pattern = PATTERN_PROCESS + ((uint32_t)tinker_get_pid() << PATTERN_PID_SHIFT);
	uint32_t preemptions = 0;
	if (check_registers_are_zero() != 0)
	{
		say("fp-trap-test: FAILED, process " PROCESS_NAME " saw FPU state from before it\n");
		return;
	}
	fill_all_registers(pattern);
	write_fpscr(PROCESS_ROUNDING);
	if (busy_check(pattern, &preemptions) != 0 || preemptions < required_preemptions)
	{
		say("fp-trap-test: FAILED, process " PROCESS_NAME " lost its registers or was never switched out\n");
		return;
	}
	if (sleeping_check(pattern) != 0)
	{
		say("fp-trap-test: FAILED, process " PROCESS_NAME " lost its registers while sleeping\n");
		return;
	}
	report(first_use_ms, preemptions);
	fill_all_registers(pattern);
}
