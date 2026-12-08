/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */

/*
 * Two threads use the FPU at the same time. Each one checks that:
 *  - the FPU registers it first sees are zero, so nothing of the previous owner leaks into it
 *  - registers it filled with its own pattern still hold it after the other thread has used the FPU
 *  - compiler generated arithmetic, whose values live in FPU registers across the switches, is exact
 * The switches come from sleeping, then (without any sleep or yield) from the scheduler's timer tick: the
 * threads run at the same priority and the scheduler round-robins them on every tick while more than one is ready.
 * Last, threads that end while they still own the FPU must leave nothing behind for the threads after them.
 */

#include "fp_test_common.h"

/* a thread's registers hold pattern + register number in the low word and its complement in the high word */
#define PATTERN_FIRST 0x10000000u
#define PATTERN_SECOND 0x20000000u
#define PATTERN_MAIN 0x30000000u
#define PATTERN_GENERATION 0x50000000u
#define PATTERN_STEP 0x01000000u
#define HOLD_ROUNDS 40
#define ACCUMULATE_ROUNDS 20
#define ACCUMULATE_STEPS 20000u
#define SLEEP_MILLISECONDS 1
#define WAIT_ROUNDS 2000
#define THREAD_STACK 4096

#define BUSY_HOLD 0
#define BUSY_ARITHMETIC 1
#define BUSY_PHASES 2
#define BUSY_THREADS 2
#define BUSY_REQUIRED_SWITCHES 3u
#define BUSY_CHUNK_STEPS 20000u
#define BUSY_MAX_ITERATIONS 0x7FFFFFFFu
#define BUSY_TIMEOUT_US (20u * ONE_SECOND_AS_US)

#define EXIT_GENERATIONS 6u
#define EXIT_WAIT_ROUNDS 5000

typedef struct
{
	volatile uint32_t progress;
	volatile uint32_t switches;
} busy_state_t;

static const tinker_time_t pause_time = { 0, SLEEP_MILLISECONDS * ONE_MS_AS_NANOSECONDS };
static volatile uint32_t second_thread_failures = 0;
static volatile uint32_t second_thread_done = 0;
static volatile uint32_t generation_failures = 0;
static volatile uint32_t generation_number = 0;
static busy_state_t busy_states[BUSY_PHASES][BUSY_THREADS];
static uint8_t priority = 0;

static void pause_thread(void)
{
	tinker_sleep(&pause_time);
}

/* fills the registers and FPSCR, lets the other thread use the FPU, then checks nothing changed */
static uint32_t hold_registers(
		const uint32_t pattern,
		const uint32_t rounding)
{
	uint32_t wrong = 0;
	fill_all_registers(pattern);
	write_fpscr(rounding);
	for (int round = 0 ; round < HOLD_ROUNDS ; round++)
	{
		pause_thread();
		wrong += count_wrong_registers(pattern);
		wrong += ((read_fpscr() & FPSCR_ROUNDING_MASK) != rounding) ? 1u : 0u;
	}
	return wrong;
}

/*
 * Optimised so the accumulators stay in (callee saved) FPU registers across the pauses, which is what must be
 * preserved. All the values are small whole numbers, so the sums are exact.
 */
static uint32_t __attribute__((noinline, optimize("O2"))) accumulate(const uint32_t id)
{
	const double step_a = (double)(id + 1u);
	const double step_b = (double)(id + 3u);
	const double step_c = (double)(id + 5u);
	const float step_f = (float)(id + 2u);
	double sum_a = 0.0;
	double sum_b = 0.0;
	double sum_c = 0.0;
	float sum_f = 0.0f;
	for (int round = 0 ; round < ACCUMULATE_ROUNDS ; round++)
	{
		for (uint32_t step = 0 ; step < ACCUMULATE_STEPS ; step++)
		{
			sum_a += step_a;
			sum_b += step_b;
			sum_c += step_c;
			sum_f += step_f;
		}
		pause_thread();
	}
	const double total = (double)(ACCUMULATE_ROUNDS * ACCUMULATE_STEPS);
	const double expected_a = step_a * total;
	const double expected_b = step_b * total;
	const double expected_c = step_c * total;
	const float expected_f = step_f * (float)(ACCUMULATE_ROUNDS * ACCUMULATE_STEPS);
	uint32_t wrong = 0;
	wrong += (sum_a < expected_a || sum_a > expected_a) ? 1u : 0u;
	wrong += (sum_b < expected_b || sum_b > expected_b) ? 1u : 0u;
	wrong += (sum_c < expected_c || sum_c > expected_c) ? 1u : 0u;
	wrong += (sum_f < expected_f || sum_f > expected_f) ? 1u : 0u;
	return wrong;
}

static uint32_t exercise_fpu(
		const uint32_t id,
		const uint32_t pattern,
		const uint32_t rounding)
{
	uint32_t failures = 0;
	if (hold_registers(pattern, rounding) != 0)
	{
		say("fp-trap-test: FAILED, registers changed while another thread ran\n");
		failures++;
	}
	if (accumulate(id) != 0)
	{
		say("fp-trap-test: FAILED, arithmetic result is wrong\n");
		failures++;
	}
	return failures;
}

static bool_t busy_finished(const uint32_t phase)
{
	return busy_states[phase][0].switches >= BUSY_REQUIRED_SWITCHES
			&& busy_states[phase][1].switches >= BUSY_REQUIRED_SWITCHES;
}

/*
 * Neither thread yields or sleeps while it is busy, so each time the other thread's progress has moved
 * since the last look it can only have run because the timer tick took the FPU away from this thread.
 */
static void busy_observe(
		const uint32_t phase,
		const uint32_t id,
		uint32_t * const last_seen)
{
	busy_state_t * const own = &busy_states[phase][id];
	const uint32_t other_progress = busy_states[phase][(id + 1u) % BUSY_THREADS].progress;
	own->progress = own->progress + 1u;
	if (other_progress != *last_seen)
	{
		*last_seen = other_progress;
		own->switches = own->switches + 1u;
	}
}

static bool_t busy_timed_out(const uint32_t start)
{
	return (now_microseconds() - start) > BUSY_TIMEOUT_US;
}

/* registers and FPSCR are checked over and over until both threads were preempted enough times */
static uint32_t busy_hold(
		const uint32_t id,
		const uint32_t pattern,
		const uint32_t rounding)
{
	uint32_t wrong = 0;
	uint32_t last_seen = busy_states[BUSY_HOLD][(id + 1u) % BUSY_THREADS].progress;
	const uint32_t start = now_microseconds();
	fill_all_registers(pattern);
	write_fpscr(rounding);
	for (uint32_t iteration = 0 ; iteration < BUSY_MAX_ITERATIONS && !busy_finished(BUSY_HOLD) ; iteration++)
	{
		wrong += count_wrong_registers(pattern);
		wrong += ((read_fpscr() & FPSCR_ROUNDING_MASK) != rounding) ? 1u : 0u;
		busy_observe(BUSY_HOLD, id, &last_seen);
		if (busy_timed_out(start))
		{
			return wrong + 1u;
		}
	}
	return wrong;
}

/* the sums are in FPU registers while the tick switches threads in the middle of the loop */
static uint32_t __attribute__((noinline, optimize("O2"))) busy_arithmetic(const uint32_t id)
{
	const double step_a = (double)(id + 1u);
	const double step_b = (double)(id + 3u);
	const float step_f = (float)(id + 2u);
	const float expected_f = step_f * (float)BUSY_CHUNK_STEPS;
	double sum_a = 0.0;
	double sum_b = 0.0;
	uint32_t wrong = 0;
	uint32_t chunks = 0;
	uint32_t last_seen = busy_states[BUSY_ARITHMETIC][(id + 1u) % BUSY_THREADS].progress;
	const uint32_t start = now_microseconds();
	for (uint32_t iteration = 0 ; iteration < BUSY_MAX_ITERATIONS && !busy_finished(BUSY_ARITHMETIC) ; iteration++)
	{
		float sum_f = 0.0f;
		for (uint32_t step = 0 ; step < BUSY_CHUNK_STEPS ; step++)
		{
			sum_a += step_a;
			sum_b += step_b;
			sum_f += step_f;
		}
		wrong += (sum_f < expected_f || sum_f > expected_f) ? 1u : 0u;
		chunks++;
		busy_observe(BUSY_ARITHMETIC, id, &last_seen);
		if (busy_timed_out(start))
		{
			wrong++;
			break;
		}
	}
	const double steps = (double)chunks * (double)BUSY_CHUNK_STEPS;
	const double expected_a = step_a * steps;
	const double expected_b = step_b * steps;
	wrong += (sum_a < expected_a || sum_a > expected_a) ? 1u : 0u;
	wrong += (sum_b < expected_b || sum_b > expected_b) ? 1u : 0u;
	return wrong;
}

static uint32_t busy_preemption(
		const uint32_t id,
		const uint32_t pattern,
		const uint32_t rounding)
{
	uint32_t failures = 0;
	if (busy_hold(id, pattern, rounding) != 0)
	{
		say("fp-trap-test: FAILED, registers changed while the timer tick switched threads\n");
		failures++;
	}
	if (busy_arithmetic(id) != 0)
	{
		say("fp-trap-test: FAILED, arithmetic wrong or no timer tick switch seen\n");
		failures++;
	}
	return failures;
}

/* it ends as the FPU's owner: the checks are in what the threads after it see */
static void generation_thread(void)
{
	uint32_t failures = 0;
	if (check_registers_are_zero() != 0)
	{
		say("fp-trap-test: FAILED, a thread saw the FPU state of a thread that ended while owning it\n");
		failures++;
	}
	fill_all_registers(PATTERN_GENERATION + generation_number * PATTERN_STEP);
	write_fpscr(FPSCR_ROUND_TOWARDS_PLUS);
	generation_failures = generation_failures + failures;
}

static void second_thread(void)
{
	uint32_t failures = 0;
	if (check_registers_are_zero() != 0)
	{
		say("fp-trap-test: FAILED, second thread saw the first thread's FPU state\n");
		failures++;
	}
	failures += exercise_fpu(1, PATTERN_SECOND, FPSCR_ROUND_TOWARDS_PLUS);
	failures += busy_preemption(1, PATTERN_SECOND, FPSCR_ROUND_TOWARDS_PLUS);
	second_thread_failures = failures;
	second_thread_done = 1;
}

static uint32_t start_thread(
		const char * const name,
		thread_entry_point * const entry,
		tinker_thread_t * const thread)
{
	tinker_thread_t self = 0;
	if (tinker_get_thread_object(&self) != NO_ERROR || tinker_get_thread_priority(self, &priority) != NO_ERROR)
	{
		say("fp-trap-test: FAILED, could not get this thread's priority\n");
		return 1;
	}
	if (tinker_create_thread(name, entry, priority, THREAD_STACK, 0, thread) != NO_ERROR)
	{
		say("fp-trap-test: FAILED, could not create a thread\n");
		return 1;
	}
	return 0;
}

static uint32_t wait_for_second_thread(void)
{
	for (int round = 0 ; round < WAIT_ROUNDS && !second_thread_done ; round++)
	{
		pause_thread();
	}
	if (!second_thread_done)
	{
		say("fp-trap-test: FAILED, second thread did not finish\n");
		return 1;
	}
	return second_thread_failures;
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

static uint32_t check_own_registers(const uint32_t pattern)
{
	if (count_wrong_registers(pattern) != 0 || (read_fpscr() & FPSCR_ROUNDING_MASK) != FPSCR_ROUND_TOWARDS_ZERO)
	{
		say("fp-trap-test: FAILED, registers changed after a thread ended while owning the FPU\n");
		return 1;
	}
	return 0;
}

/*
 * Each thread fills every register and ends, still the FPU's owner, and is then freed. The next thread is made
 * straight away, so it is likely to get the freed thread's memory: an owner pointer left behind would match it, and
 * it would be given the dead thread's registers instead of zeros. This thread keeps its own values the whole time and
 * checks them after the first and the last thread only, so the threads between are the next FPU user after each ending
 * (a dead owner left behind is then saved into, and matched by a new thread, unlike when this thread uses the FPU between).
 */
static uint32_t exit_while_owner(void)
{
	uint32_t failures = 0;
	fill_all_registers(PATTERN_MAIN);
	write_fpscr(FPSCR_ROUND_TOWARDS_ZERO);
	for (uint32_t generation = 0 ; generation < EXIT_GENERATIONS ; generation++)
	{
		tinker_thread_t thread = 0;
		generation_number = generation;
		failures += start_thread("fp generation", &generation_thread, &thread);
		failures += wait_for_thread_end(thread);
		if (generation == 0 || generation == EXIT_GENERATIONS - 1u)
		{
			failures += check_own_registers(PATTERN_MAIN);
		}
	}
	failures += generation_failures;
	if (failures == 0)
	{
		message_t message;
		message_start(&message);
		message_add(&message, "fp-trap-test: thread exit while owner passed " REGISTERS_NAME " (");
		message_add_number(&message, EXIT_GENERATIONS);
		message_add(&message, " threads)\n");
		message_say(&message);
	}
	return failures;
}

static void report_preemption(void)
{
	message_t message;
	message_start(&message);
	message_add(&message, "fp-trap-test: timer preemption passed " REGISTERS_NAME " (switches seen: ");
	message_add_number(&message, busy_states[BUSY_HOLD][0].switches + busy_states[BUSY_ARITHMETIC][0].switches);
	message_add(&message, " and ");
	message_add_number(&message, busy_states[BUSY_HOLD][1].switches + busy_states[BUSY_ARITHMETIC][1].switches);
	message_add(&message, ")\n");
	message_say(&message);
}

void main(void)
{
	say("fp-trap-test: start " REGISTERS_NAME "\n");
	uint32_t failures = 0;
	tinker_thread_t other = 0;
	if (check_registers_are_zero() != 0)
	{
		say("fp-trap-test: FAILED, first thread saw FPU state from before it\n");
		failures++;
	}
	/* the registers hold this thread's pattern before the second thread starts, so it can only see them as a leak */
	fill_all_registers(PATTERN_FIRST);
	write_fpscr(FPSCR_ROUND_TOWARDS_ZERO);
	failures += start_thread("fp second", &second_thread, &other);
	failures += exercise_fpu(0, PATTERN_FIRST, FPSCR_ROUND_TOWARDS_ZERO);
	failures += busy_preemption(0, PATTERN_FIRST, FPSCR_ROUND_TOWARDS_ZERO);
	failures += wait_for_second_thread();
	if (failures == 0)
	{
		report_preemption();
	}
	failures += exit_while_owner();
	say(failures == 0 ? "fp-trap-test: passed " REGISTERS_NAME "\n" : "fp-trap-test: FAILED\n");
}
