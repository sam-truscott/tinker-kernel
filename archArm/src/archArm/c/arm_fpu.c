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

/*
 * The kernel is built soft-float (no -mfpu), so the VFP system registers are reached with their
 * generic coprocessor encodings (p10). Every function that touches them is named arm_fpu_* so
 * scripts/check-kernel-soft-float.sh can tell them apart from stray FP code.
 */
#define CPACR_CP10_CP11_FULL_ACCESS 0x00F00000u
#define CPACR_D32DIS (1u << 30)
#define FPSID_SOFTWARE_ONLY (1u << 23)
#define FPSID_SUBARCH_SHIFT 16u
#define FPSID_SUBARCH_MASK 0x7Fu
#define FPSID_SUBARCH_VFPV3 2u
#define MVFR0_A_SIMD_MASK 0xFu
#define MVFR0_A_SIMD_16_REGISTERS 1u
#define MVFR0_A_SIMD_32_REGISTERS 2u
#define FPU_DOUBLE_REGISTERS_16 16u
#define FPU_DOUBLE_REGISTERS_32 32u

static uint32_t fpu_double_registers = 0;

static void arm_instruction_barrier(void)
{
#if __ARM_ARCH >= 7
	asm volatile("isb" : : : "memory");
#else
	/* ARMv6 has no ISB: flush the prefetch buffer */
	asm volatile("mcr p15, 0, %[zero], c7, c5, 4" : : [zero]"r" (0) : "memory");
#endif
}

static uint32_t arm_get_cpacr(void)
{
	uint32_t value;
	asm volatile("mrc p15, 0, %[val], c1, c0, 2" : [val]"=r" (value));
	return value;
}

static void arm_set_cpacr(const uint32_t value)
{
	asm volatile("mcr p15, 0, %[val], c1, c0, 2" : : [val]"r" (value) : "memory");
	arm_instruction_barrier();
}

static uint32_t arm_fpu_read_fpsid(void)
{
	uint32_t value;
	asm volatile("mrc p10, 7, %[val], c0, c0, 0" : [val]"=r" (value));
	return value;
}

static uint32_t arm_fpu_read_mvfr0(void)
{
	uint32_t value;
	asm volatile("mrc p10, 7, %[val], c7, c0, 0" : [val]"=r" (value));
	return value;
}

static void arm_fpu_write_fpexc(const uint32_t value)
{
	asm volatile("mcr p10, 7, %[val], c8, c0, 0" : : [val]"r" (value) : "memory");
}

static void arm_fpu_print(void)
{
	if (fpu_double_registers == 0)
	{
		print_out("FPU: none\n");
		return;
	}
	printp_out("FPU: vfp, %d double registers\n", fpu_double_registers);
}

static uint32_t arm_fpu_detect_double_registers(void);

void arm_fpu_initialise(void)
{
	fpu_double_registers = 0;
	const uint32_t original = arm_get_cpacr();
	arm_set_cpacr((original | CPACR_CP10_CP11_FULL_ACCESS) & ~CPACR_D32DIS);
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
