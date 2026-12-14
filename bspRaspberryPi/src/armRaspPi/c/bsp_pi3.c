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

#include "bcm2835_intc.h"
#include "bcm2835_timer.h"
#include "kernel_assert.h"
#include "devices/kernel_device.h"
#include "memory/mem_pool.h"
#include "time/alarm_manager.h"
#include "time/time_manager.h"

/*
 * The BCM2837 keeps the Pi 2 peripherals: UART0 (PL011) at 0x3F201000, the system timer at 0x3F003000 and the
 * interrupt controller at 0x3F00B000. The controller's interrupt reaches core 0 as an IRQ through the ARM local
 * peripherals (0x40000000), which route the GPU's interrupts to core 0 after reset (QEMU's raspi3b does the same), so
 * nothing there is touched.
 */
#define UART_BASE 0x3F201000u
#define SYSTEM_TIMER_BASE 0x3F003000u
#define INTERRUPT_CONTROLLER_BASE 0x3F00B000u

/* timers 0 and 2 are the GPU's: the scheduler's tick is timer 1 and the alarm manager's is timer 3 */
#define SCHEDULER_TIMER 1
#define ALARM_TIMER 3

static timer_t scheduler_timer;
static timer_t alarm_timer;
static time_manager_t * time_manager = NULL;

static void * bsp_pi3_map_registers(const mem_t address)
{
	mem_t registers = 0;
	const return_t result = kernel_device_map_memory(address, MMU_PAGE_SIZE, MMU_DEVICE_MEMORY, &registers);
	kernel_assert("Device registers not mapped", result == NO_ERROR);
	return (void*)registers;
}

/*
 * The interrupt manager runs the scheduler after every interrupt, the tick included, so there is nothing for the tick
 * to do: switching here too would be a second switch for the one tick, which for two threads of the same priority
 * switches back to the first.
 */
static void bsp_pi3_scheduler_timeout(
		tgt_context_t * const,
		void * const)
{
}

void bsp_initialise(void)
{
	bsp_aarch64_initialise(UART_BASE, "Raspberry Pi 3");
}

/* the timer registers are one mapping, shared by both timers and the clock */
void bsp_aarch64_board_setup(
		interrupt_controller_t * const controller,
		time_manager_t * const clock_manager,
		alarm_manager_t * const alarm_manager,
		const kernel_device_t * const uart)
{
	time_manager = clock_manager;

	intc_t * const intc = bcm2835_intc_create(mem_get_default_pool(), bsp_pi3_map_registers(INTERRUPT_CONTROLLER_BASE));
	kernel_assert("Interrupt controller not created", intc != NULL);
	int_install_isr(controller, intc);

	void * const timer_registers = bsp_pi3_map_registers(SYSTEM_TIMER_BASE);
	const return_t scheduler_result = bcm2835_get_timer(mem_get_default_pool(), &scheduler_timer, timer_registers, SCHEDULER_TIMER);
	const return_t alarm_result = bcm2835_get_timer(mem_get_default_pool(), &alarm_timer, timer_registers, ALARM_TIMER);
	kernel_assert("Scheduler timer not created", scheduler_result == NO_ERROR);
	kernel_assert("Alarm timer not created", alarm_result == NO_ERROR);

	clock_device_t * const clock = bcm2835_get_clock(timer_registers, mem_get_default_pool());
	kernel_assert("System clock not created", clock != NULL);
	time_set_system_clock(clock_manager, clock);
	alarm_set_timer(alarm_manager, &alarm_timer);

	intc_add_timer(intc, INTERRUPT_TIMER1, &scheduler_timer);
	intc_add_timer(intc, INTERRUPT_TIMER3, &alarm_timer);
	intc_add_device(intc, INTERRUPT_VC_UART, uart);
	intc_enable(intc, INTERRUPT_TIMER1);
	intc_enable(intc, INTERRUPT_TIMER3);
	intc_enable(intc, INTERRUPT_VC_UART);
}

bool_t bsp_aarch64_has_scheduler_tick(void)
{
	return true;
}

void bsp_enable_schedule_timer(void)
{
	tinker_time_t now;
	tinker_time_t period;
	tinker_time_t next;
	time_get_system_time(time_manager, &now);
	tinker_time_milliseconds((1000 / SCHEDULER_HERTZ), &period);
	tinker_time_add(&now, &period, &next);
	scheduler_timer.timer_setup(scheduler_timer.usr_data, &next, &bsp_pi3_scheduler_timeout, NULL);
}
