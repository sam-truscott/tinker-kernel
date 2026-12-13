/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */

#include "driver_tests.h"

#include "kernel_assert.h"
/* a pure helper, so it is included by path rather than putting the ARM headers on the host's include path */
#include "../../../../archArm/src/archArm/headers/mmu/arm_mmu_memory.h"

static void test_arm_mmu_memory_ram(void)
{
	arm_mmu_memory_attr_t attr;
	arm_mmu_memory_attr(MMU_RANDOM_ACCESS_MEMORY, &attr);
	kernel_assert("RAM should be normal memory", attr.tex == ARM_MMU_TEX_NORMAL);
	kernel_assert("RAM should be cached", attr.cached);
	kernel_assert("RAM should be buffered", attr.buffered);
}

/* TEX 0, C 0, B 1 is shared device memory: never cached, and accesses are neither merged nor reordered */
static void test_arm_mmu_memory_device(void)
{
	arm_mmu_memory_attr_t attr;
	arm_mmu_memory_attr(MMU_DEVICE_MEMORY, &attr);
	kernel_assert("device memory must not be normal memory", attr.tex == ARM_MMU_TEX_STRONGLY_ORDERED);
	kernel_assert("device memory must not be cached", !attr.cached);
	kernel_assert("device memory should be shared device (B set)", attr.buffered);
}

static void test_arm_mmu_memory_unknown(void)
{
	arm_mmu_memory_attr_t attr;
	arm_mmu_memory_attr((mmu_memory_t)0x7f, &attr);
	kernel_assert("unknown memory should be strongly ordered", attr.tex == ARM_MMU_TEX_STRONGLY_ORDERED);
	kernel_assert("unknown memory must not be cached", !attr.cached);
	kernel_assert("unknown memory must not be buffered", !attr.buffered);
}

void test_arm_mmu_memory(void)
{
	test_arm_mmu_memory_ram();
	test_arm_mmu_memory_device();
	test_arm_mmu_memory_unknown();
}
