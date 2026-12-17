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
#pragma GCC optimize ("-O0")
#pragma GCC diagnostic ignored "-Wanalyzer-use-of-uninitialized-value"

/*
 * http://infocenter.arm.com/help/index.jsp?topic=/com.arm.doc.dui0203j/Cacdfeci.html
 */

#define SWITCH_TO_SYSTEM_MODE \
	__asm__ volatile("mrs r0, cpsr"); \
	__asm__ volatile("mov r2, r0"); \
	__asm__ volatile("mov r1, #0xFFFFFF80"); \
	__asm__ volatile("and r0, r0, r1"); \
	__asm__ volatile("mov r1, #0xDF"); \
	__asm__ volatile("orr r0, r0, r1"); \
	__asm__ volatile("msr cpsr, r0");

#define SWITCH_BACK \
	__asm__ volatile("msr cpsr, r2");

/* the kernel is not pre-emptible: keep FIQ masked, as the first instruction of every stub */
#define EXCEPTION_MASK_FIQ \
	__asm__ volatile("cpsid f");

#define EXCEPTION_START_COMMON \
	__asm__ volatile("stmfd sp!,{r0-r12,lr}");				/* store all the registers */ \
	__asm__ volatile("mrs r0, spsr"); 						/* get the spsr */ \
	__asm__ volatile("push {r0}"); 							/* store the spsr */ \
	SWITCH_TO_SYSTEM_MODE								/* switch to system mode so we can get r13(sp), r14(lr) */ \
	__asm__ volatile("mov r3, sp"); \
	__asm__ volatile("mov r4, lr"); \
	SWITCH_BACK \
	__asm__ volatile("push {r3, r4}");						/* store sp, lr */ \
	__asm__ volatile("mov r1, sp");\
	register uint32_t context asm ("r1");


#define EXCEPTION_START_VECTOR \
	EXCEPTION_MASK_FIQ \
	__asm__ volatile("sub lr, lr, #4"); 					/* update return addr */ \
	EXCEPTION_START_COMMON

#define EXCEPTION_END \
	__asm__ volatile("nop"); \
	__asm__ volatile("pop {r3, r4}"); \
	SWITCH_TO_SYSTEM_MODE \
	__asm__ volatile("mov sp, r3");							/* get the sp and pc back */ \
	__asm__ volatile("mov lr, r4");	\
	SWITCH_BACK \
	__asm__ volatile("pop {r0}");							/* get the spsr back */ \
	__asm__ volatile("msr SPSR_cxsf, r0");					/* restore spsr */ \
	__asm__ volatile("ldm sp!, {r0-r12,pc}^");				/* return! */

static arm_vec_handler_t * vector_table[8];

static void __attribute__((naked,used)) arm_vector_reset()
{
	EXCEPTION_START_VECTOR;
	vector_table[VECTOR_RESET](VECTOR_RESET, context);
	EXCEPTION_END;
}

static void __attribute__((naked,used)) arm_vector_undefined()
{
	EXCEPTION_START_VECTOR;
	vector_table[VECTOR_UNDEFINED](VECTOR_UNDEFINED, context);
	EXCEPTION_END;
}

static void __attribute__((naked,used)) arm_vector_prefetch_abort()
{
	EXCEPTION_START_VECTOR;
	vector_table[VECTOR_PRETECH_ABORT](VECTOR_PRETECH_ABORT, context);
	EXCEPTION_END;
}

static void __attribute__((naked,used)) arm_vector_data_abort()
{
	EXCEPTION_START_VECTOR;
	vector_table[VECTOR_DATA_ABORT](VECTOR_DATA_ABORT, context);
	EXCEPTION_END;
}

static void __attribute__((naked,used)) arm_vector_reserved()
{
	EXCEPTION_START_VECTOR;
	vector_table[VECTOR_RESERVED](VECTOR_RESERVED, context);
	EXCEPTION_END;
}

static void __attribute__((naked,used)) arm_vector_irq()
{
	EXCEPTION_START_VECTOR;
	vector_table[VECTOR_IRQ](VECTOR_IRQ, context);
	EXCEPTION_END;
}

static void __attribute__((naked,used)) arm_vector_fiq()
{
	EXCEPTION_START_VECTOR;
	vector_table[VECTOR_FIQ](VECTOR_FIQ, context);
	EXCEPTION_END;
}

static void __attribute__((naked,used)) arm_vector_system_call()
{
	EXCEPTION_MASK_FIQ
	EXCEPTION_START_COMMON;
	vector_table[VECTOR_SYSTEM_CALL](VECTOR_SYSTEM_CALL, context);
	EXCEPTION_END;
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

typedef void arm_vec_stub_t(void);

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
