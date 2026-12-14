/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */
#ifndef BSP_AARCH64_TIMERTEST_H_
#define BSP_AARCH64_TIMERTEST_H_

#include "tgt.h"

#if defined (AARCH64_EXCEPTION_SELFTEST)

/* makes the threads of the scheduler tick and alarm test, in the kernel process, for a board that has a scheduler tick */
void bsp_aarch64_timertest_start(process_t * const kernel_process);

#endif /* AARCH64_EXCEPTION_SELFTEST */

#endif /* BSP_AARCH64_TIMERTEST_H_ */
