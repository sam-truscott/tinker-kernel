/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2014] Samuel Steven Truscott
 *  All Rights Reserved.
 */

#include "arm_vec.h"
#include "tgt.h"
#include "tgt_mem.h"
#include "console/print_out.h"

/* the exception stubs (arm_vec.S) */
typedef void arm_vec_stub_t(void);
extern arm_vec_stub_t arm_vector_reset;
extern arm_vec_stub_t arm_vector_undefined;
extern arm_vec_stub_t arm_vector_prefetch_abort;
extern arm_vec_stub_t arm_vector_data_abort;
extern arm_vec_stub_t arm_vector_reserved;
extern arm_vec_stub_t arm_vector_irq;
extern arm_vec_stub_t arm_vector_fiq;
extern arm_vec_stub_t arm_vector_system_call;

void arm_vec_dispatch(
		const arm_vec_t vector,
		const uint32_t context);

static arm_vec_handler_t * vector_table[8];

void arm_vec_dispatch(
		const arm_vec_t vector,
		const uint32_t context)
{
	vector_table[vector](vector, context);
}

/*
 * The kernel is too far from 0xFFFF0000 for a relative branch, so each vector loads
 * the pc from a table of handler addresses straight after the vectors:
 * ldr pc, [pc, #24] at vector n reads (n * 4) + 8 + 24, i.e. entry n + 8
 */
#define ARM_VECTOR_COUNT 8
#define ARM_LDR_PC_FROM_TABLE 0xE59FF018u
#define ARM_SCTLR_HIGH_VECTORS (1u << 13)

/* its own page: it's mapped read-only into every process at TGT_VECTOR_PAGE_ADDRESS */
static uint32_t arm_vector_page[MMU_PAGE_SIZE / sizeof(uint32_t)]
		__attribute__((section(".vector_page"), aligned(MMU_PAGE_SIZE)));

static void arm_vec_set(const arm_vec_t vector, arm_vec_stub_t * const stub)
{
	volatile uint32_t * const page = arm_vector_page;
	page[ARM_VECTOR_COUNT + vector] = (uint32_t)stub;
	page[vector] = ARM_LDR_PC_FROM_TABLE;
}

void arm_vec_install(arm_vec_t vector, arm_vec_handler_t * const handler)
{
	vector_table[vector] = handler;
	switch(vector)
	{
	case VECTOR_RESET:
		arm_vec_set(vector, &arm_vector_reset);
		break;
	case VECTOR_UNDEFINED:
		arm_vec_set(vector, &arm_vector_undefined);
		break;
	case VECTOR_PRETECH_ABORT:
		arm_vec_set(vector, &arm_vector_prefetch_abort);
		break;
	case VECTOR_DATA_ABORT:
		arm_vec_set(vector, &arm_vector_data_abort);
		break;
	case VECTOR_RESERVED:
		arm_vec_set(vector, &arm_vector_reserved);
		break;
	case VECTOR_IRQ:
		arm_vec_set(vector, &arm_vector_irq);
		break;
	case VECTOR_FIQ:
		arm_vec_set(vector, &arm_vector_fiq);
		break;
	case VECTOR_SYSTEM_CALL:
		arm_vec_set(vector, &arm_vector_system_call);
		break;
	default:
		return;
	}
}

mem_t tgt_get_vector_page(void)
{
	return (mem_t)arm_vector_page;
}

/* the vector page must already be mapped at TGT_VECTOR_PAGE_ADDRESS */
void arm_vec_use_high_vectors(void)
{
	uint32_t sctlr;
	__asm__ volatile("mrc p15, 0, %[r], c1, c0, 0" : [r]"=r" (sctlr));
	sctlr |= ARM_SCTLR_HIGH_VECTORS;
	__asm__ volatile("mcr p15, 0, %[r], c1, c0, 0" :: [r]"r" (sctlr) : "memory");
}
