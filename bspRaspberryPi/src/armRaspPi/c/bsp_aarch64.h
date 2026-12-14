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

#include "tgt_types.h"
#include "devices/kernel_device.h"
#include "interrupts/interrupt_manager.h"
#include "time/alarm_manager.h"
#include "time/time_manager.h"

/* starts the console on the PL011 UART at uart_base, prints the banner, then initialises the target */
void bsp_aarch64_initialise(
		const mem_t uart_base,
		const char * const board);

/*
 * What each board gives the shared BSP, with bsp_enable_schedule_timer. The board sets up its interrupt controller,
 * timers and clock once the kernel process exists (its devices are mapped into it), and delivers the UART's interrupt.
 */
void bsp_aarch64_board_setup(
		interrupt_controller_t * const controller,
		time_manager_t * const time_manager,
		alarm_manager_t * const alarm_manager,
		const kernel_device_t * const uart);

/* whether the board's scheduler tick starts the first thread and pre-empts; the self-tests stand in for it if not */
bool_t bsp_aarch64_has_scheduler_tick(void);

#endif /* BSP_AARCH64_H_ */
