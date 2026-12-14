/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2015] Samuel Steven Truscott
 *  All Rights Reserved.
 */

#include "unit_tests.h"
#include "driver_tests.h"
#include "board_support.h"
#include <stdio.h>

int main(int argc, char * argv[])
{
	bsp_initialise();
	mem_initialise(bsp_get_usable_memory_start(), bsp_get_usable_memory_end());

	(void)argc; // UNUSED
	(void)argv; // UNUSED
	printf("starting\n");
	run_unit_tests();
	test_arm_mmu_memory();
	test_aarch64_exceptions();
	test_aarch64_mmu_memory();
	test_arm_generic_timer();
	test_gic400();
	test_bcm2835_intc();
	test_bcm2835_timer();
	printf("done\n");
	return 0;
}
