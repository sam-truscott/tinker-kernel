/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2013] Samuel Steven Truscott
 *  All Rights Reserved.
 */
#include "arm_fpu.h"

#include "console/print_out.h"
#include "process/fp_block.h"

/*
 * The kernel is built soft-float (no -mfpu), so the VFP system registers are reached with their
 * generic coprocessor encodings (p10). Every function that touches them is named arm_fpu_* so
 * scripts/check-kernel-soft-float.sh can tell them apart from stray FP code.
 */
/* clang warns that ARMv7 reserves cp10 and cp11 for VFP and NEON, which is what these accesses are */
#pragma clang diagnostic ignored "-Winline-asm"
#define CPACR_CP10_CP11_FULL_ACCESS 0x00F00000u
#define CPACR_D32DIS (1u << 30)
#define CPACR_ASEDIS (1u << 31)
#define FPSID_SOFTWARE_ONLY (1u << 23)
#define FPSID_SUBARCH_SHIFT 16u
#define FPSID_SUBARCH_MASK 0x7Fu
#define FPSID_SUBARCH_VFPV3 2u
#define MVFR0_A_SIMD_MASK 0xFu
#define MVFR0_A_SIMD_16_REGISTERS 1u
#define MVFR0_A_SIMD_32_REGISTERS 2u
#define FPU_DOUBLE_REGISTERS_16 16u
#define FPU_DOUBLE_REGISTERS_32 32u
#define FPEXC_EX (1u << 31)
#define FPEXC_EN (1u << 30)
#define FPEXC_FP2V (1u << 28)

static uint32_t fpu_double_registers = 0;

static void arm_instruction_barrier(void)
{
#if __ARM_ARCH >= 7
	__asm__ volatile("isb" : : : "memory");
#else
	/* ARMv6 has no ISB: flush the prefetch buffer */
	__asm__ volatile("mcr p15, 0, %[zero], c7, c5, 4" : : [zero]"r" (0) : "memory");
#endif
}

static uint32_t arm_get_cpacr(void)
{
	uint32_t value;
	__asm__ volatile("mrc p15, 0, %[val], c1, c0, 2" : [val]"=r" (value));
	return value;
}

static void arm_set_cpacr(const uint32_t value)
{
	__asm__ volatile("mcr p15, 0, %[val], c1, c0, 2" : : [val]"r" (value) : "memory");
	arm_instruction_barrier();
}

static uint32_t arm_fpu_cpacr_with_fpu_access(const uint32_t original)
{
	const uint32_t value = (original | CPACR_CP10_CP11_FULL_ACCESS) & ~CPACR_D32DIS;
#if __ARM_ARCH >= 7
	return value & ~CPACR_ASEDIS;
#else
	return value;
#endif
}

static uint32_t arm_fpu_read_fpsid(void)
{
	uint32_t value;
	__asm__ volatile("mrc p10, 7, %[val], c0, c0, 0" : [val]"=r" (value));
	return value;
}

static uint32_t arm_fpu_read_mvfr0(void)
{
	uint32_t value;
	__asm__ volatile("mrc p10, 7, %[val], c7, c0, 0" : [val]"=r" (value));
	return value;
}

static void arm_fpu_write_fpexc(const uint32_t value)
{
	__asm__ volatile("mcr p10, 7, %[val], c8, c0, 0" : : [val]"r" (value) : "memory");
}

static uint32_t arm_fpu_read_fpexc(void)
{
	uint32_t value;
	__asm__ volatile("mrc p10, 7, %[val], c8, c0, 0" : [val]"=r" (value));
	return value;
}

static uint32_t arm_fpu_read_fpscr(void)
{
	uint32_t value;
	__asm__ volatile("mrc p10, 7, %[val], c1, c0, 0" : [val]"=r" (value));
	return value;
}

static void arm_fpu_write_fpscr(const uint32_t value)
{
	__asm__ volatile("mcr p10, 7, %[val], c1, c0, 0" : : [val]"r" (value) : "memory");
}

static uint32_t arm_fpu_read_fpinst(void)
{
	uint32_t value;
	__asm__ volatile("mrc p10, 7, %[val], c9, c0, 0" : [val]"=r" (value));
	return value;
}

static uint32_t arm_fpu_read_fpinst2(void)
{
	uint32_t value;
	__asm__ volatile("mrc p10, 7, %[val], c10, c0, 0" : [val]"=r" (value));
	return value;
}

static void arm_fpu_write_fpinst(const uint32_t value)
{
	__asm__ volatile("mcr p10, 7, %[val], c9, c0, 0" : : [val]"r" (value) : "memory");
}

static void arm_fpu_write_fpinst2(const uint32_t value)
{
	__asm__ volatile("mcr p10, 7, %[val], c10, c0, 0" : : [val]"r" (value) : "memory");
}

/* FPEXC.EX (a pending exception, which bounces the next VFP instruction) and FP2V are cleared, only the enable bit is set */
static void arm_fpu_set_clean_enabled(void)
{
	arm_fpu_write_fpexc(FPEXC_EN);
	arm_instruction_barrier();
}

/* vstm/vldm of d0-d15, and of d16-d31 on a NEON FPU, as generic coprocessor transfers like the registers above */
static void arm_fpu_store_registers(uint32_t * words)
{
	__asm__ volatile("stc p11, c0, [%[ptr]], #128" : [ptr]"+r" (words) : : "memory");
	if (fpu_double_registers == FPU_DOUBLE_REGISTERS_32)
	{
		__asm__ volatile("stcl p11, c0, [%[ptr]], #128" : [ptr]"+r" (words) : : "memory");
	}
}

static void arm_fpu_load_registers(const uint32_t * words)
{
	__asm__ volatile("ldc p11, c0, [%[ptr]], #128" : [ptr]"+r" (words) : : "memory");
	if (fpu_double_registers == FPU_DOUBLE_REGISTERS_32)
	{
		__asm__ volatile("ldcl p11, c0, [%[ptr]], #128" : [ptr]"+r" (words) : : "memory");
	}
}

static void arm_fpu_print(void)
{
	if (fpu_double_registers == 0)
	{
		debug_prints(TARGET, "FPU: none\n");
		return;
	}
	debug_print(TARGET, "FPU: vfp, %d double registers\n", fpu_double_registers);
}

static uint32_t arm_fpu_detect_double_registers(void);

void arm_fpu_initialise(void)
{
	fpu_double_registers = 0;
	const uint32_t original = arm_get_cpacr();
	arm_set_cpacr(arm_fpu_cpacr_with_fpu_access(original));
	/* the bits don't stick if there is no VFP (or the secure side doesn't allow access to it) */
	if ((arm_get_cpacr() & CPACR_CP10_CP11_FULL_ACCESS) == CPACR_CP10_CP11_FULL_ACCESS)
	{
		arm_fpu_write_fpexc(0);
		fpu_double_registers = arm_fpu_detect_double_registers();
	}
	if (fpu_double_registers == 0)
	{
		arm_set_cpacr(original);
	}
	arm_fpu_print();
}

bool_t arm_fpu_is_present(void)
{
	return fpu_double_registers != 0;
}

uint32_t arm_fpu_get_double_register_count(void)
{
	return fpu_double_registers;
}

bool_t arm_fpu_is_enabled(void)
{
	return fpu_double_registers != 0 && (arm_fpu_read_fpexc() & FPEXC_EN) != 0;
}

/*
 * only the enable bit: FPEXC.EX can hold the state of the thread whose registers are still live. If that
 * thread's next VFP instruction bounces, it is undefined with EN set and so ends that thread, not the kernel.
 */
void arm_fpu_enable(void)
{
	if (fpu_double_registers != 0)
	{
		arm_fpu_write_fpexc(arm_fpu_read_fpexc() | FPEXC_EN);
		arm_instruction_barrier();
	}
}

void arm_fpu_disable(void)
{
	if (fpu_double_registers != 0)
	{
		arm_fpu_write_fpexc(arm_fpu_read_fpexc() & ~FPEXC_EN);
		arm_instruction_barrier();
	}
}

/*
 * The FPU must be enabled. FPEXC, FPINST and FPINST2 are read first, while a pending exception (EX) is still
 * set: the VFP11 bounces any other VFP instruction, including the register stores, until EX is cleared.
 */
void arm_fpu_save(fp_block_t * const block)
{
	if (!block || fpu_double_registers == 0)
	{
		return;
	}
	const uint32_t fpexc = arm_fpu_read_fpexc();
	const bool_t has_instruction = (fpexc & FPEXC_EX) != 0;
	block->fpexc = fpexc;
	block->fpinst = has_instruction ? arm_fpu_read_fpinst() : 0;
	block->fpinst2 = (has_instruction && (fpexc & FPEXC_FP2V)) ? arm_fpu_read_fpinst2() : 0;
	arm_fpu_set_clean_enabled();
	arm_fpu_store_registers(block->registers);
	block->fpscr = arm_fpu_read_fpscr();
}

/*
 * The FPU must be enabled, and stays enabled. EX is cleared before the register loads (the previous
 * owner's can still be set), and the block's own FPEXC, FPINST and FPINST2 are the last thing written.
 */
void arm_fpu_load(const fp_block_t * const block)
{
	if (!block || fpu_double_registers == 0)
	{
		return;
	}
	arm_fpu_set_clean_enabled();
	arm_fpu_load_registers(block->registers);
	arm_fpu_write_fpscr(block->fpscr);
	if (block->fpexc & FPEXC_EX)
	{
		arm_fpu_write_fpinst(block->fpinst);
		if (block->fpexc & FPEXC_FP2V)
		{
			arm_fpu_write_fpinst2(block->fpinst2);
		}
	}
	arm_fpu_write_fpexc(block->fpexc | FPEXC_EN);
	arm_instruction_barrier();
}

/* a block that is all zero, which is also the state that loading it leaves the FPU in */
static const fp_block_t arm_fpu_zero_block;

void arm_fpu_zero(void)
{
	arm_fpu_load(&arm_fpu_zero_block);
}

static uint32_t arm_fpu_detect_double_registers(void)
{
	const uint32_t fpsid = arm_fpu_read_fpsid();
	if (fpsid & FPSID_SOFTWARE_ONLY)
	{
		return 0;
	}
	const uint32_t subarchitecture = (fpsid >> FPSID_SUBARCH_SHIFT) & FPSID_SUBARCH_MASK;
	if (subarchitecture < FPSID_SUBARCH_VFPV3)
	{
		/* VFPv2 has no MVFR registers and always d0-d15 */
		return FPU_DOUBLE_REGISTERS_16;
	}
	switch (arm_fpu_read_mvfr0() & MVFR0_A_SIMD_MASK)
	{
	case MVFR0_A_SIMD_16_REGISTERS:
		return FPU_DOUBLE_REGISTERS_16;
	case MVFR0_A_SIMD_32_REGISTERS:
		return (arm_get_cpacr() & CPACR_D32DIS) ? FPU_DOUBLE_REGISTERS_16 : FPU_DOUBLE_REGISTERS_32;
	default:
		return 0;
	}
}
