/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */

#include "driver_tests.h"

#include "gic400.h"
#include "kernel_assert.h"
#include "memory/mem_pool.h"
#include "time/alarm_manager.h"

#define DISTRIBUTOR_WORDS 0x400
#define CPU_INTERFACE_WORDS 0x40
#define GICD_CTLR 0x000
#define GICD_TYPER 0x004
#define GICD_ISENABLER 0x100
#define GICD_ICENABLER 0x180
#define GICD_ICPENDR 0x280
#define GICD_IPRIORITYR 0x400
#define GICD_ITARGETSR 0x800
#define GICD_ICFGR 0xC00
#define GICC_CTLR 0x00
#define GICC_PMR 0x04
#define GICC_IAR 0x0C
#define GICC_EOIR 0x10
#define FILLED 0xFFFFFFFFu
#define TEST_LINES_CODE 5u
#define TEST_LINES 192u
#define TEST_UART 153u
#define TEST_TIMER 30u
#define SPURIOUS 1023u

static uint32_t distributor[DISTRIBUTOR_WORDS];
static uint32_t cpu_interface[CPU_INTERFACE_WORDS];
static uint32_t handled_cause;
static uint32_t handled_count;

static uint32_t * test_gic400_distributor_word(const uint32_t offset)
{
	return &distributor[offset / sizeof(uint32_t)];
}

static uint32_t * test_gic400_cpu_word(const uint32_t offset)
{
	return &cpu_interface[offset / sizeof(uint32_t)];
}

static uint8_t test_gic400_distributor_byte(const uint32_t offset)
{
	return ((const uint8_t*)distributor)[offset];
}

static return_t test_gic400_isr(
		tgt_context_t * const context,
		timer_param_t param)
{
	(void)context;
	handled_cause = *((uint32_t*)param);
	handled_count++;
	return NO_ERROR;
}

static void test_gic400_clear(void)
{
	for (uint32_t word = 0 ; word < DISTRIBUTOR_WORDS ; word++)
	{
		distributor[word] = 0;
	}
	for (uint32_t word = 0 ; word < CPU_INTERFACE_WORDS ; word++)
	{
		cpu_interface[word] = 0;
	}
	*test_gic400_distributor_word(GICD_TYPER) = TEST_LINES_CODE;
	handled_cause = FILLED;
	handled_count = 0;
}

static intc_t * test_gic400_create(void)
{
	test_gic400_clear();
	intc_t * const intc = gic400_intc_create(mem_get_default_pool(), distributor, cpu_interface);
	kernel_assert("the interrupt controller should be created", intc != NULL);
	return intc;
}

/* a timer with an isr stands in for whatever is hanging off the cause, so the dispatch can be seen */
static void test_gic400_add_handler(
		intc_t * const intc,
		const uint32_t cause,
		uint32_t * const param,
		timer_t * const device)
{
	*param = cause;
	device->timer_isr = &test_gic400_isr;
	device->usr_data = param;
	intc_add_timer(intc, cause, device);
}

static void test_gic400_create_guards(void)
{
	kernel_assert("no distributor, no controller", gic400_intc_create(mem_get_default_pool(), NULL, cpu_interface) == NULL);
	kernel_assert("no CPU interface, no controller", gic400_intc_create(mem_get_default_pool(), distributor, NULL) == NULL);
	kernel_assert("no pool, no controller", gic400_intc_create(NULL, distributor, cpu_interface) == NULL);
}

static void test_gic400_initialise(void)
{
	test_gic400_clear();
	*test_gic400_distributor_word(GICD_CTLR) = FILLED;
	*test_gic400_cpu_word(GICC_CTLR) = 0;
	kernel_assert("the interrupt controller should be created", gic400_intc_create(mem_get_default_pool(), distributor, cpu_interface) != NULL);
	kernel_assert("the distributor should be on", *test_gic400_distributor_word(GICD_CTLR) == 1u);
	kernel_assert("the CPU interface should be on", *test_gic400_cpu_word(GICC_CTLR) == 1u);
	kernel_assert("the priority mask should let the default priority through", *test_gic400_cpu_word(GICC_PMR) == 0xF0u);
	for (uint32_t word = 0 ; word < (TEST_LINES / 32u) ; word++)
	{
		kernel_assert("every interrupt should be disabled", *test_gic400_distributor_word(GICD_ICENABLER + (word * 4u)) == FILLED);
		kernel_assert("every interrupt should be cleared", *test_gic400_distributor_word(GICD_ICPENDR + (word * 4u)) == FILLED);
	}
	kernel_assert("a private interrupt should have the default priority", test_gic400_distributor_byte(GICD_IPRIORITYR + TEST_TIMER) == 0xA0u);
	kernel_assert("the last interrupt should have the default priority", test_gic400_distributor_byte(GICD_IPRIORITYR + TEST_LINES - 1u) == 0xA0u);
	kernel_assert("a shared interrupt should go to core 0", test_gic400_distributor_byte(GICD_ITARGETSR + TEST_UART) == 0x01u);
	kernel_assert("a private interrupt's target is its own", test_gic400_distributor_byte(GICD_ITARGETSR + TEST_TIMER) == 0u);
	kernel_assert("past the last interrupt is not written", test_gic400_distributor_byte(GICD_IPRIORITYR + TEST_LINES) == 0u);
}

/* acknowledging gives the ID and the end of interrupt, after the handler, gives the same ID back */
static void test_gic400_dispatch(void)
{
	intc_t * const intc = test_gic400_create();
	timer_t device;
	uint32_t param;
	test_gic400_add_handler(intc, TEST_UART, &param, &device);
	*test_gic400_cpu_word(GICC_IAR) = TEST_UART;
	kernel_assert("the UART should be handled", intc_handle(intc, NULL) == NO_ERROR);
	kernel_assert("the UART should be the cause", handled_cause == TEST_UART && handled_count == 1);
	kernel_assert("the end of interrupt should name the UART", *test_gic400_cpu_word(GICC_EOIR) == TEST_UART);
}

/* the source CPU of a software generated interrupt is in the upper bits of what is read, and isn't part of the ID */
static void test_gic400_source_bits(void)
{
	intc_t * const intc = test_gic400_create();
	timer_t device;
	uint32_t param;
	test_gic400_add_handler(intc, 3u, &param, &device);
	*test_gic400_cpu_word(GICC_IAR) = (2u << 10) | 3u;
	kernel_assert("the interrupt should be handled", intc_handle(intc, NULL) == NO_ERROR);
	kernel_assert("the ID should be without the source", handled_cause == 3u && handled_count == 1);
}

static void test_gic400_spurious(void)
{
	intc_t * const intc = test_gic400_create();
	timer_t device;
	uint32_t param;
	test_gic400_add_handler(intc, TEST_TIMER, &param, &device);
	*test_gic400_cpu_word(GICC_IAR) = SPURIOUS;
	kernel_assert("a spurious interrupt should not be handled", intc_handle(intc, NULL) == UNKNOWN_INTERRUPT_CAUSE);
	kernel_assert("nothing should have run", handled_count == 0);
	kernel_assert("a spurious interrupt is not ended", *test_gic400_cpu_word(GICC_EOIR) == 0u);
}

/* the set and clear enable registers only change the bits written as 1, so the write must be just the bit */
static void test_gic400_enable_and_mask(void)
{
	intc_t * const intc = test_gic400_create();
	kernel_assert("enabling a private interrupt should work", intc_enable(intc, TEST_TIMER) == NO_ERROR);
	kernel_assert("enabling a shared interrupt should work", intc_enable(intc, TEST_UART) == NO_ERROR);
	kernel_assert("only the timer should be written", *test_gic400_distributor_word(GICD_ISENABLER) == (1u << TEST_TIMER));
	kernel_assert("only the UART should be written", *test_gic400_distributor_word(GICD_ISENABLER + 16u) == (1u << (TEST_UART % 32u)));
	*test_gic400_distributor_word(GICD_ICENABLER) = 0;
	kernel_assert("masking should work", intc_mask(intc, TEST_TIMER) == NO_ERROR);
	kernel_assert("only the timer should be cleared", *test_gic400_distributor_word(GICD_ICENABLER) == (1u << TEST_TIMER));
}

static void test_gic400_setup(void)
{
	intc_t * const intc = test_gic400_create();
	*test_gic400_distributor_word(GICD_ICFGR + 4u * (TEST_UART / 16u)) = 0x55555555u;
	kernel_assert("the setup should work",
			intc_setup(intc, TEST_UART, 0x40u, INTC_EDGE, INTC_ACTIVE_HIGH) == NO_ERROR);
	kernel_assert("the priority should be set", test_gic400_distributor_byte(GICD_IPRIORITYR + TEST_UART) == 0x40u);
	kernel_assert("a neighbour's priority should be as it was", test_gic400_distributor_byte(GICD_IPRIORITYR + TEST_UART + 1u) == 0xA0u);
	const uint32_t shift = (TEST_UART % 16u) * 2u;
	const uint32_t config = *test_gic400_distributor_word(GICD_ICFGR + 4u * (TEST_UART / 16u));
	kernel_assert("the interrupt should be edge triggered", ((config >> shift) & 0x3u) == 0x2u);
	kernel_assert("the other interrupts' configuration should be as it was", (config & ~(0x3u << shift)) == (0x55555555u & ~(0x3u << shift)));
	intc_setup(intc, TEST_UART, 0x40u, INTC_LEVEL, INTC_ACTIVE_HIGH);
	kernel_assert("the interrupt should be level triggered",
			((*test_gic400_distributor_word(GICD_ICFGR + 4u * (TEST_UART / 16u)) >> shift) & 0x3u) == 0u);
}

/* the private interrupts' configuration is fixed, so only their priority is written */
static void test_gic400_setup_private(void)
{
	intc_t * const intc = test_gic400_create();
	*test_gic400_distributor_word(GICD_ICFGR + 4u) = 0x55555555u;
	intc_setup(intc, TEST_TIMER, 0x20u, INTC_EDGE, INTC_ACTIVE_HIGH);
	kernel_assert("the priority should be set", test_gic400_distributor_byte(GICD_IPRIORITYR + TEST_TIMER) == 0x20u);
	kernel_assert("the configuration should be as it was", *test_gic400_distributor_word(GICD_ICFGR + 4u) == 0x55555555u);
}

void test_gic400(void)
{
	test_gic400_create_guards();
	test_gic400_initialise();
	test_gic400_dispatch();
	test_gic400_source_bits();
	test_gic400_spurious();
	test_gic400_enable_and_mask();
	test_gic400_setup();
	test_gic400_setup_private();
}
