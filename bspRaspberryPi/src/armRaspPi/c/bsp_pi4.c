/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */
#include "board_support.h"

#include "bsp_aarch64.h"

#include "arm_generic_timer.h"
#include "gic400.h"
#include "kernel_assert.h"
#include "memory/mem_pool.h"
#include "time/alarm_manager.h"
#include "time/time_manager.h"

/*
 * The BCM2711 peripherals are at 0xFE000000: UART0 (PL011) at 0xFE201000. Its interrupts go to a GIC-400, whose
 * distributor and CPU interface are at 0xFF841000 and 0xFF842000. The UART's is shared peripheral interrupt 121.
 *
 * The timers are the core's ARM generic timers, not the BCM2835 system timer (decision 7 of AARCH64_PLAN.md was
 * revisited with the user): QEMU 10.0's raspi4b has that timer's registers but never raises its interrupts at the GIC.
 * The scheduler's tick is the physical timer (private peripheral interrupt 14, ID 30), the alarm manager's the virtual
 * one (11, ID 27), and the clock is the physical counter.
 */
#define UART_BASE 0xFE201000u
#define GIC_DISTRIBUTOR_BASE 0xFF841000u
#define GIC_CPU_INTERFACE_BASE 0xFF842000u

#define INTERRUPT_UART0 (GIC400_SPI_BASE + 121u)
#define INTERRUPT_PHYSICAL_TIMER (GIC400_PPI_BASE + 14u)
#define INTERRUPT_VIRTUAL_TIMER (GIC400_PPI_BASE + 11u)

static timer_t scheduler_timer;
static timer_t alarm_timer;
static time_manager_t * time_manager = NULL;

void bsp_initialise(void)
{
	bsp_aarch64_initialise(UART_BASE, "Raspberry Pi 4");
}

void bsp_aarch64_board_setup(
		interrupt_controller_t * const controller,
		time_manager_t * const clock_manager,
		alarm_manager_t * const alarm_manager,
		const kernel_device_t * const uart)
{
	time_manager = clock_manager;

	intc_t * const intc = gic400_intc_create(
			mem_get_default_pool(),
			bsp_aarch64_map_registers(GIC_DISTRIBUTOR_BASE),
			bsp_aarch64_map_registers(GIC_CPU_INTERFACE_BASE));
	kernel_assert("Interrupt controller not created", intc != NULL);
	int_install_isr(controller, intc);

	const return_t scheduler_result = arm_generic_get_timer(mem_get_default_pool(), &scheduler_timer, ARM_GENERIC_TIMER_PHYSICAL);
	const return_t alarm_result = arm_generic_get_timer(mem_get_default_pool(), &alarm_timer, ARM_GENERIC_TIMER_VIRTUAL);
	kernel_assert("Scheduler timer not created", scheduler_result == NO_ERROR);
	kernel_assert("Alarm timer not created", alarm_result == NO_ERROR);

	clock_device_t * const clock = arm_generic_get_clock(mem_get_default_pool());
	kernel_assert("System clock not created", clock != NULL);
	time_set_system_clock(clock_manager, clock);
	alarm_set_timer(alarm_manager, &alarm_timer);

	intc_add_timer(intc, INTERRUPT_PHYSICAL_TIMER, &scheduler_timer);
	intc_add_timer(intc, INTERRUPT_VIRTUAL_TIMER, &alarm_timer);
	intc_add_device(intc, INTERRUPT_UART0, uart);
	intc_enable(intc, INTERRUPT_PHYSICAL_TIMER);
	intc_enable(intc, INTERRUPT_VIRTUAL_TIMER);
	intc_enable(intc, INTERRUPT_UART0);
}

void bsp_enable_schedule_timer(void)
{
	bsp_aarch64_arm_scheduler_timer(&scheduler_timer, time_manager);
}
