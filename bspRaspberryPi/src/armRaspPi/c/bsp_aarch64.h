/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */
#ifndef BSP_AARCH64_H_
#define BSP_AARCH64_H_

#include "config.h"
#include "tgt_types.h"
#include "devices/kernel_device.h"
#include "interrupts/interrupt_manager.h"
#include "time/alarm_manager.h"
#include "time/time_manager.h"

/*
 * The self-tests run above the boot applications, so each one is over before an application can run (a self-test counts
 * the exits and faults it sees as its own) and the applications then run as they do without the self-tests.
 */
#define BSP_AARCH64_SELFTEST_PRIORITY (BOOT_APP_PRIORITY + 64)

/* starts the console on the PL011 UART at uart_base, prints the banner, then initialises the target */
void bsp_aarch64_initialise(
		const mem_t uart_base,
		const char * const board);

/*
 * What each board gives the shared BSP, plus bsp_enable_schedule_timer. The board sets up its interrupt controller,
 * timers and clock once the kernel process exists (its devices are mapped into it), and delivers the UART's interrupt.
 */
void bsp_aarch64_board_setup(
		interrupt_controller_t * const controller,
		time_manager_t * const time_manager,
		alarm_manager_t * const alarm_manager,
		const kernel_device_t * const uart);

/*
 * Maps the page of device registers at the (real) address as device memory in the kernel process (and so in the
 * processes made after it) and returns where it is. A failure to map stops the kernel.
 */
void * bsp_aarch64_map_registers(const mem_t address);

/* sets the timer to expire one scheduler period from now: what the board's bsp_enable_schedule_timer does */
void bsp_aarch64_start_scheduler_timer(
		const timer_t * const timer,
		time_manager_t * const time_manager);

#endif /* BSP_AARCH64_H_ */
