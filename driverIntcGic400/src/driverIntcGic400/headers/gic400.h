/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */

#ifndef GIC400_H_
#define GIC400_H_

#include "interrupts/intc.h"

/* GIC interrupt IDs: 0-15 are software generated, 16-31 private to each core (PPIs) and 32 up shared (SPIs) */
#define GIC400_PPI_BASE 16u
#define GIC400_SPI_BASE 32u

/*
 * The causes are the GIC's interrupt IDs. The distributor and CPU interface registers are the already mapped
 * (virtual) bases. Single core: every interrupt gets the same priority until setup says otherwise, the shared ones
 * target core 0, and the interrupt groups are left as the firmware set them.
 */
intc_t * gic400_intc_create(
		mem_pool_info_t * const pool,
		void * const distributor,
		void * const cpu_interface);

#endif /* GIC400_H_ */
