/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */

#ifndef TESTS_DRIVER_DRIVER_TESTS_H_
#define TESTS_DRIVER_DRIVER_TESTS_H_

/* the arch and driver code the kernel's own unit tests can't reach, run on the host against fake registers */

void test_arm_mmu_memory(void);

void test_aarch64_exceptions(void);

void test_aarch64_mmu_memory(void);

void test_arm_generic_timer(void);

void test_gic400(void);

void test_bcm2835_intc(void);

void test_bcm2835_timer(void);

#endif /* TESTS_DRIVER_DRIVER_TESTS_H_ */
