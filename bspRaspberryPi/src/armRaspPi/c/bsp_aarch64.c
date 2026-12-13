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
#include "tgt.h"

#include "aarch64.h"
#include "bsp_aarch64.h"

#include "bcm2835_uart.h"
#include "kernel_version.h"
#include "console/print_out.h"

/* the boards run from the same boot code and linker script, so the rest of the BSP is shared; what is not written yet stops the kernel */

void bsp_aarch64_initialise(
		const mem_t uart_base,
		const char * const board)
{
	tgt_disable_external_interrupts();
	early_uart_init((const uint8_t *)uart_base);
	printp_out("Tinker %s: %s, EL%d\n", KERNEL_VERSION, board, (int)aarch64_get_exception_level());
	tgt_initialise();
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
	extern uint32_t __text_end;
	return (mem_t)&__text_end;
}

mem_t bsp_get_usable_memory_end(void)
{
	aarch64_not_implemented(__func__);
}

mem_t bsp_get_kernel_image_start(void)
{
	extern uint32_t __kernel_start;
	return (mem_t)&__kernel_start;
}

void bsp_write_debug_char(const char character)
{
	early_uart_putc(character);
}

void ivt_initialise(void)
{
	aarch64_not_implemented(__func__);
}
