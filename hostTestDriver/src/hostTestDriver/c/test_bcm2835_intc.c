/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */

#include "driver_tests.h"

#include "bcm2835_intc.h"
#include "kernel_assert.h"
#include "memory/mem_pool.h"
#include "time/alarm_manager.h"

#define REGISTER_WORDS 0x400
#define IRQ_PENDING_BASIC 0x200
#define IRQ_PENDING_1 0x204
#define IRQ_PENDING_2 0x208
#define ENABLE_IRQ_1 0x210
#define ENABLE_IRQ_2 0x214
#define ENABLE_IRQ_BASIC 0x218
#define DISABLE_IRQ_1 0x21c
#define DISABLE_IRQ_2 0x220
#define DISABLE_IRQ_BASIC 0x224
#define BASIC_PENDING_1 (1u << 8)
#define BASIC_PENDING_2 (1u << 9)
#define FILLED 0xFFFFFFFFu

static uint32_t registers[REGISTER_WORDS];
static uint32_t handled_cause;
static uint32_t handled_count;

static uint32_t * test_bcm2835_intc_register(const uint32_t offset)
{
	return &registers[offset / sizeof(uint32_t)];
}

static return_t test_bcm2835_intc_isr(
		tgt_context_t * const context,
		timer_param_t param)
{
	(void)context;
	handled_cause = *((uint32_t*)param);
	handled_count++;
	return NO_ERROR;
}

static void test_bcm2835_intc_clear(void)
{
	for (uint32_t word = 0 ; word < REGISTER_WORDS ; word++)
	{
		registers[word] = 0;
	}
	handled_cause = FILLED;
	handled_count = 0;
}

/* a timer with an isr stands in for whatever is hanging off the cause, so the dispatch can be seen */
static intc_t * test_bcm2835_intc_create(
		const uint32_t cause,
		uint32_t * const param,
		timer_t * const device)
{
	intc_t * const intc = bcm2835_intc_create(mem_get_default_pool(), registers);
	kernel_assert("the interrupt controller should be created", intc != NULL);
	*param = cause;
	device->timer_isr = &test_bcm2835_intc_isr;
	device->usr_data = param;
	intc_add_timer(intc, cause, device);
	return intc;
}

static void test_bcm2835_intc_create_guards(void)
{
	kernel_assert("no registers, no controller", bcm2835_intc_create(mem_get_default_pool(), NULL) == NULL);
	kernel_assert("no pool, no controller", bcm2835_intc_create(NULL, registers) == NULL);
}

static void test_bcm2835_intc_dispatch_irq1(void)
{
	test_bcm2835_intc_clear();
	timer_t device;
	uint32_t param;
	const intc_t * const intc = test_bcm2835_intc_create(INTERRUPT_TIMER1, &param, &device);
	*test_bcm2835_intc_register(IRQ_PENDING_BASIC) = BASIC_PENDING_1;
	*test_bcm2835_intc_register(IRQ_PENDING_1) = 1u << 1;
	kernel_assert("timer 1 should be handled", intc_handle(intc, NULL) == NO_ERROR);
	kernel_assert("timer 1 should be the cause", handled_cause == INTERRUPT_TIMER1 && handled_count == 1);
}

/* the last source in each register is bit 31 */
static void test_bcm2835_intc_dispatch_bit_31(void)
{
	test_bcm2835_intc_clear();
	timer_t device;
	uint32_t param;
	const intc_t * const intc_1 = test_bcm2835_intc_create(INTERRUPT_VPUDMA, &param, &device);
	*test_bcm2835_intc_register(IRQ_PENDING_BASIC) = BASIC_PENDING_1;
	*test_bcm2835_intc_register(IRQ_PENDING_1) = 1u << 31;
	kernel_assert("IRQ 1 bit 31 should be handled", intc_handle(intc_1, NULL) == NO_ERROR);
	kernel_assert("IRQ 1 bit 31 should be the cause", handled_cause == INTERRUPT_VPUDMA && handled_count == 1);

	test_bcm2835_intc_clear();
	const intc_t * const intc_2 = test_bcm2835_intc_create(INTERRUPT_AVSPMON, &param, &device);
	*test_bcm2835_intc_register(IRQ_PENDING_BASIC) = BASIC_PENDING_2;
	*test_bcm2835_intc_register(IRQ_PENDING_2) = 1u << 31;
	kernel_assert("IRQ 2 bit 31 should be handled", intc_handle(intc_2, NULL) == NO_ERROR);
	kernel_assert("IRQ 2 bit 31 should be the cause", handled_cause == INTERRUPT_AVSPMON && handled_count == 1);
}

/* bit 27 is a different source, so the bit 31 entries mustn't answer to it */
static void test_bcm2835_intc_bit_27_is_not_bit_31(void)
{
	test_bcm2835_intc_clear();
	timer_t device;
	uint32_t param;
	const intc_t * const intc = test_bcm2835_intc_create(INTERRUPT_DMA11, &param, &device);
	*test_bcm2835_intc_register(IRQ_PENDING_BASIC) = BASIC_PENDING_1;
	*test_bcm2835_intc_register(IRQ_PENDING_1) = 1u << 27;
	kernel_assert("IRQ 1 bit 27 should be handled", intc_handle(intc, NULL) == NO_ERROR);
	kernel_assert("IRQ 1 bit 27 should be DMA 11", handled_cause == INTERRUPT_DMA11 && handled_count == 1);
}

static void test_bcm2835_intc_nothing_pending(void)
{
	test_bcm2835_intc_clear();
	timer_t device;
	uint32_t param;
	const intc_t * const intc = test_bcm2835_intc_create(INTERRUPT_TIMER1, &param, &device);
	kernel_assert("nothing pending should not be handled", intc_handle(intc, NULL) == UNKNOWN_INTERRUPT_CAUSE);
	kernel_assert("nothing should have run", handled_count == 0);
}

/* the enable registers only enable the bits written as 1, so the write must be just the bit */
static void test_bcm2835_intc_enable(void)
{
	test_bcm2835_intc_clear();
	intc_t * const intc = bcm2835_intc_create(mem_get_default_pool(), registers);
	*test_bcm2835_intc_register(ENABLE_IRQ_1) = FILLED;
	*test_bcm2835_intc_register(ENABLE_IRQ_2) = FILLED;
	*test_bcm2835_intc_register(ENABLE_IRQ_BASIC) = FILLED;
	kernel_assert("enable IRQ 1 should work", intc_enable(intc, INTERRUPT_TIMER3) == NO_ERROR);
	kernel_assert("enable IRQ 2 should work", intc_enable(intc, INTERRUPT_VC_UART) == NO_ERROR);
	kernel_assert("enable basic should work", intc_enable(intc, INTERRUPT_UART) == NO_ERROR);
	kernel_assert("only timer 3 should be written", *test_bcm2835_intc_register(ENABLE_IRQ_1) == (1u << 3));
	kernel_assert("only the UART should be written", *test_bcm2835_intc_register(ENABLE_IRQ_2) == (1u << 25));
	kernel_assert("only the basic UART should be written", *test_bcm2835_intc_register(ENABLE_IRQ_BASIC) == (1u << 19));
}

/*
 * reading a disable register gives what is enabled, so writing that back, with the bit added, would disable
 * every interrupt that is on; here the register holds "enabled" bits that mustn't be written back
 */
static void test_bcm2835_intc_mask(void)
{
	test_bcm2835_intc_clear();
	intc_t * const intc = bcm2835_intc_create(mem_get_default_pool(), registers);
	*test_bcm2835_intc_register(DISABLE_IRQ_1) = (1u << 1) | (1u << 3);
	*test_bcm2835_intc_register(DISABLE_IRQ_2) = (1u << 25);
	*test_bcm2835_intc_register(DISABLE_IRQ_BASIC) = (1u << 19);
	kernel_assert("mask IRQ 1 should work", intc_mask(intc, INTERRUPT_TIMER1) == NO_ERROR);
	kernel_assert("mask IRQ 2 should work", intc_mask(intc, INTERRUPT_VC_UART) == NO_ERROR);
	kernel_assert("mask basic should work", intc_mask(intc, INTERRUPT_UART) == NO_ERROR);
	kernel_assert("only timer 1 should be written", *test_bcm2835_intc_register(DISABLE_IRQ_1) == (1u << 1));
	kernel_assert("only the UART should be written", *test_bcm2835_intc_register(DISABLE_IRQ_2) == (1u << 25));
	kernel_assert("only the basic UART should be written", *test_bcm2835_intc_register(DISABLE_IRQ_BASIC) == (1u << 19));
}

static void test_bcm2835_intc_bit_31_registers(void)
{
	test_bcm2835_intc_clear();
	intc_t * const intc = bcm2835_intc_create(mem_get_default_pool(), registers);
	intc_enable(intc, INTERRUPT_VPUDMA);
	kernel_assert("enabling IRQ 1 bit 31 should write bit 31", *test_bcm2835_intc_register(ENABLE_IRQ_1) == (1u << 31));
	intc_mask(intc, INTERRUPT_AVSPMON);
	kernel_assert("masking IRQ 2 bit 31 should write bit 31", *test_bcm2835_intc_register(DISABLE_IRQ_2) == (1u << 31));
}

/* cause 0 is the first source in IRQ 1, so it isn't skipped */
static void test_bcm2835_intc_cause_zero(void)
{
	test_bcm2835_intc_clear();
	intc_t * const intc = bcm2835_intc_create(mem_get_default_pool(), registers);
	intc_enable(intc, INTERRUPT_TIMER0);
	kernel_assert("enabling cause 0 should write bit 0", *test_bcm2835_intc_register(ENABLE_IRQ_1) == 1u);
}

void test_bcm2835_intc(void)
{
	test_bcm2835_intc_create_guards();
	test_bcm2835_intc_dispatch_irq1();
	test_bcm2835_intc_dispatch_bit_31();
	test_bcm2835_intc_bit_27_is_not_bit_31();
	test_bcm2835_intc_nothing_pending();
	test_bcm2835_intc_enable();
	test_bcm2835_intc_mask();
	test_bcm2835_intc_bit_31_registers();
	test_bcm2835_intc_cause_zero();
}
