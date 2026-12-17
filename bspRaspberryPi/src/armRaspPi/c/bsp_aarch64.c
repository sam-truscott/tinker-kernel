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
#include "aarch64_fpu.h"
#include "aarch64_mmu.h"
#include "aarch64_vec.h"
#include "bsp_aarch64.h"
#include "bsp_aarch64_el0test.h"
#include "bsp_aarch64_timertest.h"

#include "bcm2835_uart.h"
#include "kernel_assert.h"
#include "kernel_panic.h"
#include "kernel_version.h"
#include "console/print_out.h"
#include "interrupts/interrupt_manager.h"
#include "memory/mem_pool.h"
#include "memory/mem_section_private.h"
#include "shell/kshell.h"

/* shared by the Pi 3 and 4; the interrupt controller, the timers and the clock are the board's (bsp_pi3.c, bsp_pi4.c) */

/* RAM up to here is mapped and usable, as on the 32 bit ports; everything past it is unmapped */
#define BSP_AARCH64_MEMORY_END 0x02000000u

#define UART_DEVICE_NAME "/dev/char/bcm2835_uart"
/* only kernel processes (e.g. the shell) may read console input */
#define UART_INPUT_ACCESS OBJECT_ACCESS_PRIVATE

/*
 * The boot page table and the tables below it come from a pool in the image: five tables at most (the Pi 4's UART
 * needs a level 2 and 3 of its own). Each is page aligned in the allocator, which takes more than twice their size:
 * 44KB is the least that works. Running out stops the boot.
 */
#define BSP_AARCH64_BOOT_TABLES_SIZE (64 * 1024)

static uint8_t boot_tables[BSP_AARCH64_BOOT_TABLES_SIZE] __attribute__((aligned(MMU_PAGE_SIZE)));

static kernel_device_t uart;
static mem_t uart_address = 0;
static interrupt_controller_t * interrupt_controller = NULL;

/*
 * The interrupt manager runs the scheduler after every interrupt, the tick included, so there is nothing for the tick
 * to do: switching here too would be a second switch for the one tick, which for two threads of the same priority
 * switches back to the first.
 */
static void bsp_aarch64_scheduler_timeout(
		tgt_context_t * const,
		void * const)
{
}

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

/* system calls come from user code, and from the boot code in kernel_main, which runs at EL1 */
static bool_t bsp_aarch64_is_syscall(
		const aarch64_vec_t vector,
		const uint32_t exception_class)
{
	const uint32_t source = aarch64_vec_get_source(vector);
	return interrupt_controller != NULL
		&& exception_class == AARCH64_ESR_CLASS_SVC_A64
		&& aarch64_vec_get_type(vector) == AARCH64_VEC_TYPE_SYNC
		&& (source == AARCH64_VEC_SOURCE_LOWER_A64 || source == AARCH64_VEC_SOURCE_CURRENT_SPX);
}

/* interrupts are unmasked only while user code runs, so one from EL1 can't happen: the SPx case covers boot code at EL1, handled as a system call is */
static bool_t bsp_aarch64_is_irq(const aarch64_vec_t vector)
{
	const uint32_t source = aarch64_vec_get_source(vector);
	return interrupt_controller != NULL
		&& aarch64_vec_get_type(vector) == AARCH64_VEC_TYPE_IRQ
		&& (source == AARCH64_VEC_SOURCE_LOWER_A64 || source == AARCH64_VEC_SOURCE_CURRENT_SPX);
}

static void bsp_aarch64_irq(tgt_context_t * const context)
{
	const return_t handled = int_handle_external_vector(interrupt_controller, context);
	if (handled != NO_ERROR)
	{
		debug_print(TARGET, "BSP: Failed to handle external interrupt, error = %d\n", handled);
	}
}

/* everything else from user code is a fault, unlike one in the kernel */
static bool_t bsp_aarch64_is_user_sync(const aarch64_vec_t vector)
{
	return aarch64_vec_get_source(vector) == AARCH64_VEC_SOURCE_LOWER_A64
		&& aarch64_vec_get_type(vector) == AARCH64_VEC_TYPE_SYNC;
}

/* user code using FP/SIMD when it doesn't own the registers: the kernel gives them to the thread */
static bool_t bsp_aarch64_is_fp_trap(
		const aarch64_vec_t vector,
		const uint32_t exception_class)
{
	return interrupt_controller != NULL
		&& exception_class == AARCH64_ESR_CLASS_FP_ACCESS
		&& bsp_aarch64_is_user_sync(vector);
}

static void bsp_aarch64_syscall(tgt_context_t * const context)
{
	kernel_assert("system call before the interrupt controller", interrupt_controller != NULL);
#if defined (AARCH64_EXCEPTION_SELFTEST)
	const mem_t number = tgt_get_syscall_param(context, 0);
#endif
	int_syscall_request_interrupt(interrupt_controller, context);
#if defined (AARCH64_EXCEPTION_SELFTEST)
	bsp_aarch64_el0test_syscall(context, number);
#endif
}

/* A fault in user code ends the thread (and its process, with the last one), as on the 32 bit ports. */
static void bsp_aarch64_user_fault(
		const uint32_t esr,
		const mem_t fault_address,
		tgt_context_t * const context)
{
	kernel_assert("user fault before the interrupt controller", interrupt_controller != NULL);
#if defined (AARCH64_EXCEPTION_SELFTEST)
	bsp_aarch64_el0test_fault(esr, fault_address, context);
#else
	(void)esr;
	(void)fault_address;
#endif
	int_fatal_program_error_interrupt(interrupt_controller, context);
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

static void bsp_aarch64_print_counter(void)
{
	const mem_t frequency = aarch64_get_counter_frequency();
	if (frequency == 0u)
	{
		printp_out("Counter: no frequency set\n");
		return;
	}
	const mem_t count = aarch64_get_counter();
	printp_out("Counter at entry: %P ticks at %P Hz, %d ms since it was reset\n", count, frequency, (int)((count * 1000u) / frequency));
}

void bsp_aarch64_initialise(
		const mem_t uart_base,
		const char * const board)
{
	tgt_disable_external_interrupts();
	early_uart_init((const uint8_t *)uart_base);
	uart_address = uart_base;
	printp_out("Tinker %s: %s, EL%d\n", KERNEL_VERSION, board, (int)aarch64_get_exception_level());
	bsp_aarch64_print_counter();
	ivt_initialise();
	bsp_aarch64_enable_mmu(uart_base);
	printp_out("MMU and caches on, vectors at %P\n", (mem_t)TGT_VECTOR_PAGE_ADDRESS);
#if defined (AARCH64_EXCEPTION_SELFTEST)
	bsp_aarch64_selftest();
#endif
	tgt_initialise();
}

/*
 * The kernel process's page table has the kernel's RAM, which the boot table maps too, and the UART (mapped by its
 * device, at an address of its own, where the other processes also get it for the kernel only), so the boot table can
 * go. Nothing may print between the device taking over the console and the switch.
 */
void bsp_setup(
		interrupt_controller_t * const controller,
		time_manager_t * const time_manager,
		alarm_manager_t * const alarm_manager,
		process_t * const kernel_process)
{
	interrupt_controller = controller;
	bcm2835_uart_get_device((const uint8_t *)uart_address, &uart, UART_DEVICE_NAME, UART_INPUT_ACCESS);
	aarch64_set_translation_table_base(process_get_page_table(kernel_process));
#if defined(KERNEL_SHELL)
	kshell_set_input_device(UART_DEVICE_NAME);
#endif
	bsp_aarch64_board_setup(controller, time_manager, alarm_manager, &uart);
#if defined (AARCH64_EXCEPTION_SELFTEST)
	bsp_aarch64_el0test_start(kernel_process);
	bsp_aarch64_timertest_start(kernel_process);
#endif
}

void * bsp_aarch64_map_registers(const mem_t address)
{
	mem_t registers = 0;
	const return_t result = kernel_device_map_memory(address, MMU_PAGE_SIZE, MMU_DEVICE_MEMORY, &registers);
	kernel_assert("Device registers not mapped", result == NO_ERROR);
	return (void*)registers;
}

void bsp_aarch64_start_scheduler_timer(
		const timer_t * const timer,
		time_manager_t * const time_manager)
{
	tinker_time_t now;
	tinker_time_t period;
	tinker_time_t next;
	time_get_system_time(time_manager, &now);
	tinker_time_milliseconds((1000 / SCHEDULER_HERTZ), &period);
	tinker_time_add(&now, &period, &next);
	timer->timer_setup(timer->usr_data, &next, &bsp_aarch64_scheduler_timeout, NULL);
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
	if (uart.user_data)
	{
		uart.write_register(uart.user_data, 0, character);
	}
	else
	{
		early_uart_putc(character);
	}
}

void ivt_initialise(void)
{
	aarch64_vec_install(&bsp_aarch64_vec_handler);
}

/*
 * System calls (from EL0, and from the boot code at EL1) go to the kernel, and so do the faults of user code, which end
 * the thread, except for the first use of FP/SIMD, which gives the thread the registers. An IRQ goes to the interrupt
 * controller's handlers, which may switch threads. Every other exception stops the kernel: its own faults are bugs.
 * FIQ is masked on entry and never wanted. The fault address is only valid for aborts. ESR_EL1 and FAR_EL1 are read
 * first: everything stays masked while the kernel handles an exception, so nothing can overwrite them.
 */
static void bsp_aarch64_vec_handler(
		const aarch64_vec_t vector,
		tgt_context_t * const context)
{
	const uint32_t esr = aarch64_get_esr();
	const mem_t far = aarch64_get_far();
	kernel_assert("FIQ not masked on vector entry", (aarch64_get_daif() & AARCH64_DAIF_F) != 0);
	const uint32_t exception_class = aarch64_esr_get_class(esr);
	if (bsp_aarch64_is_syscall(vector, exception_class))
	{
		bsp_aarch64_syscall(context);
		return;
	}
	if (bsp_aarch64_is_irq(vector))
	{
		bsp_aarch64_irq(context);
		return;
	}
	if (bsp_aarch64_is_fp_trap(vector, exception_class) && int_fpu_trap_interrupt(interrupt_controller, context))
	{
		return;
	}
	const mem_t fault_address = aarch64_esr_is_abort(exception_class) ? far : 0;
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
	if (bsp_aarch64_is_user_sync(vector))
	{
		bsp_aarch64_user_fault(esr, fault_address, context);
		return;
	}
	kernel_panic();
}

/*
 * Maps the kernel's RAM, the vector page and the UART (the one peripheral used so far) in the boot page table and
 * turns the MMU and the caches on (RAM is cached, the UART is device memory). The kernel runs where it was loaded, so
 * RAM is mapped at its own addresses, kernel-only, and nothing below the kernel is mapped. The vectors move to their
 * kernel-only page once it is mapped.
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
 * raises an SVC, an undefined instruction, a data abort and an FP/SIMD access in turn, and the handler lets it carry
 * on after each. The data abort is a load from an unmapped address, which has to be a translation fault.
 * They come from the kernel itself, so they are taken on the current level's SPx vector, now at its high page.
 * The self-test of user mode is bsp_aarch64_el0test.c.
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
	__asm__ volatile("svc #0" : : : "memory");
	bsp_aarch64_selftest_check();

	bsp_aarch64_selftest_expect(AARCH64_ESR_CLASS_UNKNOWN);
	__asm__ volatile("udf #0" : : : "memory");
	bsp_aarch64_selftest_check();

	/* nothing is mapped below the kernel, so a null pointer is a translation fault */
	bsp_aarch64_selftest_expect(AARCH64_ESR_CLASS_DATA_ABORT_SAME);
	__asm__ volatile("ldr x0, [%[address]]" : : [address]"r" (0ull) : "x0", "memory");
	bsp_aarch64_selftest_check();

	/* the kernel never uses FP/SIMD, so it is trapped at EL1 too whenever no thread has been given the registers */
	tgt_fpu_disable();
	bsp_aarch64_selftest_expect(AARCH64_ESR_CLASS_FP_ACCESS);
	(void)aarch64_fpu_get_fpcr();
	bsp_aarch64_selftest_check();

	printp_out("Exception self-test passed\n");
}

#endif
