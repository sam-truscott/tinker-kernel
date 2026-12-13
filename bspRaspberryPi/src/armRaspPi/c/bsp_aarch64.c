/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */
#include "board_support.h"
#include "ivt.h"
#include "tgt.h"

#include "aarch64.h"
#include "aarch64_context.h"
#include "aarch64_esr.h"
#include "aarch64_mmu.h"
#include "aarch64_vec.h"
#include "bsp_aarch64.h"

#include "bcm2835_uart.h"
#include "kernel_assert.h"
#include "kernel_panic.h"
#include "kernel_version.h"
#include "console/print_out.h"
#include "memory/mem_pool.h"
#include "memory/mem_section_private.h"

/* shared by the Pi 3 and 4; what isn't written yet stops the kernel */

/* RAM up to here is mapped and usable, as on the 32 bit ports; everything past it is unmapped */
#define BSP_AARCH64_MEMORY_END 0x02000000u

/*
 * The boot page table and the tables below it come from a pool in the image: the table and a level 2 and a level 3
 * table for the kernel (the level 3 table is for the pages below the first 2MB boundary), and another pair for a
 * peripheral past the first gigabyte. That is 20KB of tables, but aligning each to a page takes the pool more
 * than twice that (44KB is the least that works), so it has room to spare. Running out stops the boot.
 */
#define BSP_AARCH64_BOOT_TABLES_SIZE (64 * 1024)

static uint8_t boot_tables[BSP_AARCH64_BOOT_TABLES_SIZE] __attribute__((aligned(MMU_PAGE_SIZE)));

static void bsp_aarch64_vec_handler(
		const aarch64_vec_t vector,
		tgt_context_t * const context);

static void bsp_aarch64_enable_mmu(const mem_t uart_base);

static void bsp_aarch64_map(
		mem_pool_info_t * const pool,
		tgt_pg_tbl_t * const table,
		const mem_t real,
		const mem_t virt,
		const mem_t size,
		const mmu_memory_t type,
		const mmu_privilege_t privilege,
		const mmu_access_t access,
		const char * const name)
{
	mem_section_t section;
	mem_sec_initialise(&section, NULL, real, virt, size, type, privilege, access, name);
	kernel_assert("Boot memory not mapped", aarch64_map_memory(pool, table, &section) == NO_ERROR);
}

#if defined (AARCH64_EXCEPTION_SELFTEST)

#define BSP_AARCH64_SELFTEST_NOTHING_EXPECTED 0xFFFFFFFFu
#define BSP_AARCH64_SELFTEST_INSTRUCTION_SIZE 4u

static volatile uint32_t selftest_expected_class = BSP_AARCH64_SELFTEST_NOTHING_EXPECTED;

static void bsp_aarch64_selftest_expect(const uint32_t exception_class)
{
	printp_out("Self-test: raising %s\n", aarch64_esr_class_name(exception_class));
	selftest_expected_class = exception_class;
}

static void bsp_aarch64_selftest_check(void)
{
	if (selftest_expected_class != BSP_AARCH64_SELFTEST_NOTHING_EXPECTED)
	{
		error_print("Self-test: %s was not raised\n", aarch64_esr_class_name(selftest_expected_class));
		kernel_panic();
	}
}

static bool_t bsp_aarch64_selftest_handled(
		const aarch64_vec_t vector,
		const uint32_t esr,
		tgt_context_t * const context);

static void bsp_aarch64_selftest(void);
#endif

void bsp_aarch64_initialise(
		const mem_t uart_base,
		const char * const board)
{
	tgt_disable_external_interrupts();
	early_uart_init((const uint8_t *)uart_base);
	printp_out("Tinker %s: %s, EL%d\n", KERNEL_VERSION, board, (int)aarch64_get_exception_level());
	ivt_initialise();
	bsp_aarch64_enable_mmu(uart_base);
	printp_out("MMU on, vectors at %P\n", (mem_t)TGT_VECTOR_PAGE_ADDRESS);
#if defined (AARCH64_EXCEPTION_SELFTEST)
	bsp_aarch64_selftest();
#endif
	tgt_initialise();
}

void bsp_setup(
		interrupt_controller_t * const,
		time_manager_t * const,
		alarm_manager_t * const,
		process_t * const)
{
	aarch64_not_implemented(__func__);
}

void bsp_enable_schedule_timer(void)
{
	aarch64_not_implemented(__func__);
}

mem_t bsp_get_usable_memory_start(void)
{
	extern uint32_t __text_end;
	return (mem_t)&__text_end;
}

mem_t bsp_get_usable_memory_end(void)
{
	return BSP_AARCH64_MEMORY_END - 1u;
}

mem_t bsp_get_kernel_image_start(void)
{
	extern uint32_t __kernel_start;
	return (mem_t)&__kernel_start;
}

void bsp_write_debug_char(const char character)
{
	early_uart_putc(character);
}

void ivt_initialise(void)
{
	aarch64_vec_install(&bsp_aarch64_vec_handler);
}

/*
 * Every exception stops the kernel: its own faults are bugs, and there are no user processes or interrupt
 * sources until later stages. FIQ is masked on entry and never wanted. The fault address is only valid for aborts.
 */
static void bsp_aarch64_vec_handler(
		const aarch64_vec_t vector,
		tgt_context_t * const context)
{
	const uint32_t esr = aarch64_get_esr();
	kernel_assert("FIQ not masked on vector entry", (aarch64_get_daif() & AARCH64_DAIF_F) != 0);
	const uint32_t exception_class = aarch64_esr_get_class(esr);
	const mem_t fault_address = aarch64_esr_is_abort(exception_class) ? aarch64_get_far() : 0;
	error_print("Exception: %s, %s %s (esr %x, far %P, pc %P, lr %P, pstate %P, frame %P)\n",
			aarch64_esr_class_name(exception_class),
			aarch64_vec_source_name(vector),
			aarch64_vec_type_name(vector),
			esr,
			fault_address,
			(mem_t)context->pc,
			(mem_t)context->gpr[30],
			(mem_t)context->pstate,
			(mem_t)context);
#if defined (AARCH64_EXCEPTION_SELFTEST)
	if (bsp_aarch64_selftest_handled(vector, esr, context))
	{
		return;
	}
#endif
	kernel_panic();
}

/*
 * Maps the kernel's RAM, the vector page and the UART (the one peripheral used so far) in the boot page table and
 * turns the MMU on, with the caches off. The kernel runs where it was loaded, so RAM is mapped at its own addresses,
 * kernel-only, and nothing below the kernel is mapped. The vectors move to their kernel-only page once it is mapped.
 */
static void bsp_aarch64_enable_mmu(const mem_t uart_base)
{
	mem_pool_info_t * pool = NULL;
	kernel_assert("Boot pool not initialised", mem_init_memory_pool((mem_t)boot_tables, sizeof(boot_tables), &pool));
	tgt_pg_tbl_t * const table = tgt_initialise_page_table(pool);
	kernel_assert("Boot page table not created", table != NULL);
	const mem_t ram_start = bsp_get_kernel_image_start();
	bsp_aarch64_map(pool, table, ram_start, ram_start, BSP_AARCH64_MEMORY_END - ram_start,
			MMU_RANDOM_ACCESS_MEMORY, MMU_KERNEL_ACCESS, MMU_READ_WRITE_EXECUTE, "RAM");
	bsp_aarch64_map(pool, table, tgt_get_vector_page(), TGT_VECTOR_PAGE_ADDRESS, MMU_PAGE_SIZE,
			MMU_RANDOM_ACCESS_MEMORY, MMU_KERNEL_ACCESS, MMU_READ_EXECUTE, "VECTORS");
	const mem_t uart_page = uart_base & ~(mem_t)(MMU_PAGE_SIZE - 1);
	bsp_aarch64_map(pool, table, uart_page, uart_page, MMU_PAGE_SIZE,
			MMU_DEVICE_MEMORY, MMU_KERNEL_ACCESS, MMU_READ_WRITE, "UART");
	aarch64_enable_mmu(table);
	aarch64_vec_use_high_vectors();
}

#if defined (AARCH64_EXCEPTION_SELFTEST)

/*
 * A self-test of the exception code for debug builds (and release builds given -PexceptionSelfTest): the kernel
 * raises an SVC, an undefined instruction and a data abort in turn, and the handler lets it carry on after each.
 * The data abort is a load from an unmapped address, which has to be a translation fault.
 * They come from the kernel itself, so they are taken on the current level's SPx vector, now at its high page.
 */

static bool_t bsp_aarch64_selftest_handled(
		const aarch64_vec_t vector,
		const uint32_t esr,
		tgt_context_t * const context)
{
	const uint32_t exception_class = aarch64_esr_get_class(esr);
	if (exception_class != selftest_expected_class
		|| aarch64_vec_get_source(vector) != AARCH64_VEC_SOURCE_CURRENT_SPX
		|| aarch64_vec_get_type(vector) != AARCH64_VEC_TYPE_SYNC
		|| (exception_class == AARCH64_ESR_CLASS_DATA_ABORT_SAME && !aarch64_esr_is_translation_fault(esr)))
	{
		return false;
	}
	selftest_expected_class = BSP_AARCH64_SELFTEST_NOTHING_EXPECTED;
	/* an SVC returns to the instruction after it, the others to the one that faulted */
	if (exception_class != AARCH64_ESR_CLASS_SVC_A64)
	{
		context->pc += BSP_AARCH64_SELFTEST_INSTRUCTION_SIZE;
	}
	return true;
}

static void bsp_aarch64_selftest(void)
{
	bsp_aarch64_selftest_expect(AARCH64_ESR_CLASS_SVC_A64);
	asm volatile("svc #0" : : : "memory");
	bsp_aarch64_selftest_check();

	bsp_aarch64_selftest_expect(AARCH64_ESR_CLASS_UNKNOWN);
	asm volatile("udf #0" : : : "memory");
	bsp_aarch64_selftest_check();

	/* nothing is mapped below the kernel, so a null pointer is a translation fault */
	bsp_aarch64_selftest_expect(AARCH64_ESR_CLASS_DATA_ABORT_SAME);
	asm volatile("ldr x0, [%[address]]" : : [address]"r" (0ull) : "x0", "memory");
	bsp_aarch64_selftest_check();

	printp_out("Exception self-test passed\n");
}

#endif
