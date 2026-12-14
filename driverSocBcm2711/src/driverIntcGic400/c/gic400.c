/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */

#include "gic400.h"

#include "tgt_io.h"
#include "kernel_assert.h"
#include "console/print_out.h"

#define GICD_CTLR 0x000u
#define GICD_TYPER 0x004u
#define GICD_ISENABLER 0x100u
#define GICD_ICENABLER 0x180u
#define GICD_ICPENDR 0x280u
#define GICD_IPRIORITYR 0x400u
#define GICD_ITARGETSR 0x800u
#define GICD_ICFGR 0xC00u

#define GICC_CTLR 0x00u
#define GICC_PMR 0x04u
#define GICC_IAR 0x0Cu
#define GICC_EOIR 0x10u

#define GICD_TYPER_LINES_MASK 0x1Fu
#define GIC400_INTERRUPTS_PER_WORD 32u
#define GIC400_INTERRUPTS_PER_CONFIG_WORD 16u
/* IDs 1020 to 1023 are special: 1023 is returned when nothing is pending */
#define GIC400_FIRST_SPECIAL_ID 1020u
#define GIC400_ID_MASK 0x3FFu
#define GIC400_ENABLE 1u
#define GIC400_ALL_BITS 0xFFFFFFFFu
/* the interrupts are signalled to the core if their priority is lower (more urgent) than the mask */
#define GIC400_PRIORITY_MASK 0xF0u
#define GIC400_DEFAULT_PRIORITY 0xA0u
#define GIC400_TARGET_CORE_0 0x01u
/* two bits of configuration per interrupt, of which the upper one is set for an edge */
#define GIC400_CONFIG_EDGE 0x2u
#define GIC400_CONFIG_BITS 2u
#define GIC400_CONFIG_MASK 0x3u

typedef struct
{
	kernel_intc_t intc_device;
	uint32_t * distributor;
	uint32_t * cpu_interface;
	uint32_t lines;
} gic400_t;

static bool_t gic400_get(
		uint32_t * const cause,
		const void * const user_data);

static void gic400_set_bit(
		const void * const user_data,
		const uint32_t cause,
		const uint32_t offset,
		const char * const failure);

static void gic400_setup(
		const uint32_t cause,
		const intc_priority_t priority,
		const intc_detection_type detection,
		const intc_active_type,
		const void * const user_data);

static void gic400_initialise(const gic400_t * const gic);

static uint32_t * gic400_word(
		uint32_t * const base,
		const uint32_t offset)
{
	return base + (offset / sizeof(uint32_t));
}

static uint8_t * gic400_byte(
		uint32_t * const base,
		const uint32_t offset)
{
	return ((uint8_t*)base) + offset;
}

static bool_t gic400_valid(
		const gic400_t * const gic,
		const uint32_t cause)
{
	return gic != NULL && cause < gic->lines && cause < GIC400_FIRST_SPECIAL_ID;
}

/* nothing sends the software generated interrupts that need the source core in the end of interrupt, so the ID is enough */
static void gic400_ack(
		const uint32_t cause,
		const void * const user_data)
{
	const gic400_t * const gic = (const gic400_t*)user_data;
	kernel_assert("GIC-400 end of interrupt for invalid cause", gic400_valid(gic, cause));
	out_u32(gic400_word(gic->cpu_interface, GICC_EOIR), cause);
}

static void gic400_mask(
		const uint32_t cause,
		const void * const user_data)
{
	gic400_set_bit(user_data, cause, GICD_ICENABLER, "GIC-400 mask interrupt for invalid cause");
}

static void gic400_enable(
		const uint32_t cause,
		const void * const user_data)
{
	gic400_set_bit(user_data, cause, GICD_ISENABLER, "GIC-400 enable interrupt for invalid cause");
}

intc_t * gic400_intc_create(
		mem_pool_info_t * const pool,
		void * const distributor,
		void * const cpu_interface)
{
	if (!pool || !distributor || !cpu_interface)
	{
		return NULL;
	}
	gic400_t * const gic = (gic400_t*)mem_alloc(pool, sizeof(gic400_t));
	if (!gic)
	{
		return NULL;
	}
	gic->distributor = distributor;
	gic->cpu_interface = cpu_interface;
	/* the type register gives the number of 32 interrupt groups less one: up to 1024 lines, of which the last four IDs are special */
	const uint32_t groups = (in_u32(gic400_word(gic->distributor, GICD_TYPER)) & GICD_TYPER_LINES_MASK) + 1u;
	gic->lines = groups * GIC400_INTERRUPTS_PER_WORD;
	gic400_initialise(gic);
	gic->intc_device.get_cause = gic400_get;
	gic->intc_device.ack_cause = gic400_ack;
	gic->intc_device.enable_cause = gic400_enable;
	gic->intc_device.mask_cause = gic400_mask;
	gic->intc_device.setup_cause = gic400_setup;
	gic->intc_device.user_data = gic;
	return intc_create(pool, &gic->intc_device);
}

static bool_t gic400_get(
		uint32_t * const cause,
		const void * const user_data)
{
	if (!cause || !user_data)
	{
		return false;
	}
	const gic400_t * const gic = (const gic400_t*)user_data;
	const uint32_t id = in_u32(gic400_word(gic->cpu_interface, GICC_IAR)) & GIC400_ID_MASK;
	if (id >= GIC400_FIRST_SPECIAL_ID)
	{
		return false;
	}
	debug_print(INTC, "GIC-400: interrupt %d\n", id);
	*cause = id;
	return true;
}

static void gic400_set_bit(
		const void * const user_data,
		const uint32_t cause,
		const uint32_t offset,
		const char * const failure)
{
	const gic400_t * const gic = (const gic400_t*)user_data;
	if (!gic400_valid(gic, cause))
	{
		kernel_assert(failure, false);
		return;
	}
	/* only the bits written as 1 are changed, so the others stay as they are */
	const uint32_t word = offset + ((cause / GIC400_INTERRUPTS_PER_WORD) * sizeof(uint32_t));
	out_u32(gic400_word(gic->distributor, word), 1u << (cause % GIC400_INTERRUPTS_PER_WORD));
}

/* the configuration of the private interrupts is fixed; for the shared ones the detection is the only choice */
static void gic400_set_detection(
		const gic400_t * const gic,
		const uint32_t cause,
		const intc_detection_type detection)
{
	if (cause < GIC400_SPI_BASE || detection == INTC_UNKNOWN_DETECT)
	{
		return;
	}
	uint32_t * const config = gic400_word(gic->distributor, GICD_ICFGR + ((cause / GIC400_INTERRUPTS_PER_CONFIG_WORD) * sizeof(uint32_t)));
	const uint32_t shift = (cause % GIC400_INTERRUPTS_PER_CONFIG_WORD) * GIC400_CONFIG_BITS;
	const uint32_t type = (detection == INTC_EDGE) ? GIC400_CONFIG_EDGE : 0u;
	out_u32(config, (in_u32(config) & ~(GIC400_CONFIG_MASK << shift)) | (type << shift));
}

/* the active level can't be chosen on a GIC */
static void gic400_setup(
		const uint32_t cause,
		const intc_priority_t priority,
		const intc_detection_type detection,
		const intc_active_type,
		const void * const user_data)
{
	const gic400_t * const gic = (const gic400_t*)user_data;
	if (!gic400_valid(gic, cause))
	{
		kernel_assert("GIC-400 setup for invalid cause", false);
		return;
	}
	out_u8(gic400_byte(gic->distributor, GICD_IPRIORITYR + cause), (uint8_t)priority);
	gic400_set_detection(gic, cause, detection);
}

/* every interrupt off and not pending, one priority and the shared ones to core 0; then the distributor and the core's interface on */
static void gic400_initialise(const gic400_t * const gic)
{
	out_u32(gic400_word(gic->distributor, GICD_CTLR), 0);
	for (uint32_t word = 0 ; word < (gic->lines / GIC400_INTERRUPTS_PER_WORD) ; word++)
	{
		out_u32(gic400_word(gic->distributor, GICD_ICENABLER + (word * sizeof(uint32_t))), GIC400_ALL_BITS);
		out_u32(gic400_word(gic->distributor, GICD_ICPENDR + (word * sizeof(uint32_t))), GIC400_ALL_BITS);
	}
	for (uint32_t cause = 0 ; cause < gic->lines ; cause++)
	{
		out_u8(gic400_byte(gic->distributor, GICD_IPRIORITYR + cause), GIC400_DEFAULT_PRIORITY);
		if (cause >= GIC400_SPI_BASE)
		{
			out_u8(gic400_byte(gic->distributor, GICD_ITARGETSR + cause), GIC400_TARGET_CORE_0);
		}
	}
	out_u32(gic400_word(gic->distributor, GICD_CTLR), GIC400_ENABLE);
	out_u32(gic400_word(gic->cpu_interface, GICC_PMR), GIC400_PRIORITY_MASK);
	out_u32(gic400_word(gic->cpu_interface, GICC_CTLR), GIC400_ENABLE);
}
