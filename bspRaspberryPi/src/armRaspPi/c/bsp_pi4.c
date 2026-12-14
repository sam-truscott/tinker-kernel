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

/* the BCM2711 peripherals are at 0xFE000000: UART0 (PL011) at 0xFE201000 */
#define UART_BASE 0xFE201000u

void bsp_initialise(void)
{
	bsp_aarch64_initialise(UART_BASE, "Raspberry Pi 4");
}

/* the GIC-400 and the timer are stage 8b of AARCH64_PLAN.md: until then there is no interrupt source and nothing pre-empts */
void bsp_aarch64_board_setup(
		interrupt_controller_t * const,
		time_manager_t * const,
		alarm_manager_t * const,
		const kernel_device_t * const)
{
}

bool_t bsp_aarch64_has_scheduler_tick(void)
{
	return false;
}

void bsp_enable_schedule_timer(void)
{
}
