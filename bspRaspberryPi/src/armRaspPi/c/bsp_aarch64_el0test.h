/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */
#ifndef BSP_AARCH64_EL0TEST_H_
#define BSP_AARCH64_EL0TEST_H_

#include "tgt.h"
#include "interrupts/interrupt_manager.h"

#if defined (AARCH64_EXCEPTION_SELFTEST)

/* makes the thread that creates the test processes, in the kernel process; they start once the first thread is loaded */
void bsp_aarch64_el0test_start(process_t * const kernel_process);

/* a system call has been handled and its result is in the context. On a board with no scheduler tick it stands in for the first one. */
void bsp_aarch64_el0test_syscall(
		interrupt_controller_t * const controller,
		tgt_context_t * const context,
		const mem_t number);

/* a fault from user code, before the kernel handles it: stops the kernel unless it is the one the running test expects */
void bsp_aarch64_el0test_fault(
		const uint32_t esr,
		const mem_t fault_address,
		const tgt_context_t * const context);

#endif /* AARCH64_EXCEPTION_SELFTEST */

#endif /* BSP_AARCH64_EL0TEST_H_ */
