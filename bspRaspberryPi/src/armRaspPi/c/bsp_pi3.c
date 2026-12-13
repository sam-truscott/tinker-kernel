/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */
#include "board_support.h"
#include "ivt.h"

#include "aarch64.h"

/* Placeholder until there is a boot stub and console (stage 3): nothing runs yet, and a panic here is silent. */

void bsp_initialise(void)
{
	aarch64_not_implemented(__func__);
}

void bsp_setup(
		interrupt_controller_t * const,
		time_manager_t * const,
		alarm_manager_t * const,
		process_t * const)
{
	aarch64_not_implemented(__func__);
}

void bsp_enable_schedule_timer(void)
{
	aarch64_not_implemented(__func__);
}

mem_t bsp_get_usable_memory_start(void)
{
	aarch64_not_implemented(__func__);
}

mem_t bsp_get_usable_memory_end(void)
{
	aarch64_not_implemented(__func__);
}

mem_t bsp_get_kernel_image_start(void)
{
	aarch64_not_implemented(__func__);
}

/* no UART yet; this has to return, as it is how aarch64_not_implemented reports */
void bsp_write_debug_char(const char)
{
}

void ivt_initialise(void)
{
	aarch64_not_implemented(__func__);
}
