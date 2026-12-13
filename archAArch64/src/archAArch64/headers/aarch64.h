/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */
#ifndef AARCH64_H_
#define AARCH64_H_

#include "tgt_types.h"

/* the body of every tgt_* function that a later stage implements: stops the kernel rather than return a made-up result */
[[noreturn]] void aarch64_not_implemented(const char * const function);

/* the exception level (1 once the boot code has dropped from EL2) */
uint8_t aarch64_get_exception_level(void);

#endif /* AARCH64_H_ */
