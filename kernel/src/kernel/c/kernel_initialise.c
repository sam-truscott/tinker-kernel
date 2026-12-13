/*
 *
 * TINKER Source Code
 * 
 *
 *  [2009] - [2013] Samuel Steven Truscott
 *  All Rights Reserved.
 */
#include "kernel_initialise.h"

#include "board_support.h"
#include "kernel_assert.h"
#include "kernel_idle.h"
#include "console/print_out.h"
#include "interrupts/interrupt_manager.h"
#include "memory/memory_manager.h"
#include "process/process_list.h"
#include "time/time_manager.h"
#include "time/alarm_manager.h"
#include "utils/util_memset.h"
#include "utils/util_strcpy.h"
#include "objects/registry.h"
#include "syscall/syscall_handler.h"
#include "scheduler/scheduler.h"
#include "shell/kshell.h"
#include "tgt.h"
#include "loader/loader.h"

/*
 * utilBuilder appends an app table at the 4 byte aligned end of the kernel image. Its words
 * are 32 bits whatever the size of mem_t:
 *   word 0:      bytes from the table start to the end of the last app (0 if none)
 *   per app:     a word with the offset of the app ELF from the table start,
 *                then its name (APP_NAME_LENGTH bytes, zero terminated)
 *   last:        a word of 0
 * The apps stay below the memory pool so they survive it being zeroed.
 */
#define APP_NAME_LENGTH 32

typedef struct app_entry_t
{
	uint32_t offset;
	char name[APP_NAME_LENGTH];
} app_entry_t;

static mem_t app_table_start(void)
{
	return (bsp_get_usable_memory_start() + (sizeof(uint32_t) - 1)) & ~(mem_t)(sizeof(uint32_t) - 1);
}

static void load_processes(
		const mem_t app_table,
		loader_t * const loader,
		const process_t * const kernel_process)
{
	const uint32_t payload_size = *(const uint32_t*)app_table;
	const app_entry_t * entry = (const app_entry_t*)(app_table + sizeof(uint32_t));
	while (entry->offset)
	{
		const uint32_t app_end = entry[1].offset ? entry[1].offset : payload_size;
		kernel_assert("App outside of the payload", entry->offset < app_end && app_end <= payload_size);
		char name[APP_NAME_LENGTH];
		util_memset(name, 0, APP_NAME_LENGTH);
		util_strcpy(name, entry->name, APP_NAME_LENGTH - 1);
		debug_print(ELF_LOADER, "Loader: Loading %s at %8p\n", name, app_table + entry->offset);
		const return_t elf_error = load_elf(loader, kernel_process, (void*) (app_table + entry->offset), app_end - entry->offset, name, BOOT_APP_PRIORITY, 0);
		debug_print(ELF_LOADER, "Loader: Loading result: %d\n", elf_error);
		kernel_assert("Failed to load ELF", elf_error == NO_ERROR);
		entry++;
	}
}

void kernel_initialise(void)
{
	const mem_t app_table = app_table_start();
	const mem_t memory_start = app_table + *(const uint32_t*)app_table;
	const mem_t memory_end = bsp_get_usable_memory_end() - (MMU_PAGE_SIZE);

	debug_print(INITIALISATION, "Loader: Apps start at %p, mem at %p. Size of %p\n", app_table, memory_start, memory_start - app_table);

	kernel_assert("App payload past the end of memory", memory_start >= app_table && memory_start < memory_end);

	mem_t aligned_start = memory_start;
	while ((aligned_start % MMU_PAGE_SIZE) != 0)
	{
		aligned_start++;
	}

	debug_print(INITIALISATION, "Memory: Initialising Pool, start %P (%p), end %p\n", memory_start, aligned_start, memory_end);

	kernel_assert("Memory End > 0", memory_end > 0);
	kernel_assert("Memory Size > 0", memory_end > aligned_start);

	debug_print(INITIALISATION, "Memory: Zeroing %p bytes\n", (memory_end - aligned_start));
	util_memset((void*)aligned_start, 0, memory_end - aligned_start);

	const bool_t mem_init_ok = mem_initialise(aligned_start, memory_end);
	kernel_assert("Failed to Initialise Memory Manager", mem_init_ok);

	mem_pool_info_t * const pool = mem_get_default_pool();

	debug_prints(INITIALISATION, "Time: Initialising services...\n");
	time_manager_t * const time_manager = time_initialise(pool);
	alarm_manager_t * const alarm_manager = alarm_initialse(pool, time_manager);
	debug_print(INITIALISATION, "Time: Time Manager at %p, Alarm Manager at %p\n", time_manager, alarm_manager);

	debug_prints(INITIALISATION, "Registry: Initialising the Registry...\n");
	registry_t * const registry = registry_create(pool);
	debug_print(INITIALISATION, "Registry: Registry at %p\n", registry);

	debug_prints(INITIALISATION, "Scheduler: Initialising Scheduler...\n");
	scheduler_t * const scheduler = sch_create_scheduler(pool);
	debug_print(INITIALISATION, "Scheduler: Scheduler at %p\n", scheduler);

	debug_prints(INITIALISATION, "Process: Initialising Management...\n");
	proc_list_t * const proc_list = proc_create(pool, scheduler, alarm_manager);
	debug_print(INITIALISATION, "Process: Process list at %p\n", proc_list);

	debug_prints(INITIALISATION, "Loader: Initialising Loader...\n");
	loader_t * const loader = loader_create(pool, proc_list);

	debug_prints(INITIALISATION, "Syscall: Initialising...\n");
	syscall_handler_t * const syscall_handler = create_handler(
			pool,
			proc_list,
			registry,
			scheduler,
			time_manager,
			alarm_manager,
			loader);
	debug_print(INITIALISATION, "Syscall: Syscall Handler at %p\n", syscall_handler);

	debug_prints(INITIALISATION, "Intc: Initialising Interrupt Controller...\n");
	interrupt_controller_t * const interrupt_controller = int_create(pool, syscall_handler, scheduler);
	debug_print(INITIALISATION, "Intc: Initialising Interrupt Controller at %p\n", interrupt_controller);

	debug_prints(INITIALISATION, "Kernel: Initialising Kernel Process...\n");

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wanalyzer-undefined-behavior-ptrdiff"

	extern char * __text;
	extern char * __text_end;
	extern char * __data_end;
	char * text_pos = (char*)&__text;
	char * text_epos = (char*)&__text_end;
	char * data_pos = (char*)bsp_get_kernel_image_start();
	char * data_end = (char*)&__data_end;
	tinker_mempart_t data =
	{
		/* data */
		.real = (mem_t)data_pos,
		.virt = (mem_t)data_pos,
		.size = data_end - data_pos,
		.mem_type = MEM_RANDOM_ACCESS_MEMORY,
		.priv = MEM_ALL_ACCESS,
		.access = MEM_READ_WRITE,
		.next = NULL
	};

	util_strcpy(data.name, "KERNEL (DATA)", 32);
	tinker_mempart_t code =
	{
		/* code */
		.real = (mem_t)text_pos,
		.virt = (mem_t)text_pos,
		.size = text_epos - text_pos,
		.mem_type = MEM_RANDOM_ACCESS_MEMORY,
		.priv = MEM_ALL_ACCESS,
		.access = MEM_READ_ONLY,
		.next = &data
	};

#pragma GCC diagnostic pop

	util_strcpy(code.name, "KERNEL (CODE)", 32);
	tinker_meminfo_t meminfo =
	{
		/* wrapper */
		.heap_size = KERNEL_HEAP,
		.stack_size = KERNEL_IDLE_STACK,
		.first_part = &code
	};

	debug_print(INITIALISATION, "Kernel: Process list %p\n", proc_list);
	process_t * kernel_process = NULL;
	proc_create_process(
			proc_list,
			"kernel",
			"kernel_idle",
			kernel_idle,
			KERNEL_IDLE_PRIORITY,
			&meminfo,
			THREAD_FLAG_NONE,
			NULL,
			0,
			&kernel_process);

	kernel_device_init(kernel_process, registry, proc_list);

	proc_set_kernel_process(proc_list, kernel_process);
	thread_t * const kernel_idle_thread = process_get_main_thread(kernel_process);
	sch_set_kernel_idle_thread(scheduler, kernel_idle_thread);

	kernel_assert("Kernel Process not created",kernel_process != NULL);
	kernel_assert("Kernel Idle Thread not created", kernel_idle_thread != NULL);

	thread_set_state(kernel_idle_thread, THREAD_SYSTEM);

#if defined(KERNEL_SHELL)
	kshell_setup(pool, proc_list);
#endif

	// Map the RAM into Kernel space
	const mem_t ram_start = bsp_get_kernel_image_start();
	mem_section_t * const kernel_ram_sec = mem_sec_create(
			mem_get_default_pool(),
			ram_start,
			ram_start,
			(32 * (1024 * 1024)) - ram_start,
			MMU_RANDOM_ACCESS_MEMORY,
			(mmu_privilege_t)MEM_ALL_ACCESS,
			MMU_READ_WRITE_EXECUTE,
			"RAM (Kernel)");
	/* process_create mapped RAM kernel only, the kernel process's threads need user access too, and mapping can't replace a mapping */
	tgt_unmap_memory(kernel_process, kernel_ram_sec);
	kernel_assert("Kernel RAM not mapped", tgt_map_memory(kernel_process, kernel_ram_sec) == NO_ERROR);

	kernel_assert("Kernel couldn't start Idle Thread", kernel_idle_thread != NULL);
	sch_set_current_thread(scheduler, kernel_idle_thread);

	/* Get the BSP to configure itself */
	debug_prints(INITIALISATION, "BSP: Setting up the Board...\n");
	bsp_setup(
			interrupt_controller,
			time_manager,
			alarm_manager,
			kernel_process);
	debug_prints(INITIALISATION, "BSP: Setup Complete\n");

	const mem_section_t * b = process_get_first_section(kernel_process);
	while (b)
	{
		if (mem_sec_get_virt_addr(b) == VIRTUAL_ADDRESS_SPACE(true) + PRIVATE_POOL_SIZE)
		{
			tgt_map_memory(kernel_process, b);
		}
		b = mem_sec_get_next(b);
	}

#if defined (KERNEL_SHELL)
	/* the shell is the lowest priority so only the pipe, not the thread, can catch keys typed while apps run */
	kernel_assert("kshell input not opened", kshell_open_input(registry, kernel_process) == NO_ERROR);
	debug_prints(INITIALISATION, "System: Creating kshell\n");
	proc_create_thread(
			kernel_process,
			"kernel_shell",
			kshell_start,
			1,
			0x400,
			0,
			NULL,
			NULL);
#endif /* KERNEL_SHELL */

	load_processes(app_table, loader, kernel_process);
}
