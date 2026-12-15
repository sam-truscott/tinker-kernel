/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */

#include "loader/test_loader.h"

#include "config.h"
#include "kernel_assert.h"
#include "loader/loader.h"
#include "process/process_list.h"
#include "process/process_private.h"
#include "process/thread_private.h"
#include "scheduler/scheduler.h"
#include "scheduler/scheduler_private.h"
#include "utils/util_memset.h"
#include "utils/util_streq.h"

#if defined(IS_HOST_UNIT_TEST)
#include "host_stubs.h"
#endif

/* the ELF specification's values, so these don't depend on libelf */
#define TEST_ELF_CLASS_32 1u
#define TEST_ELF_CLASS_64 2u
#define TEST_ELF_BUFFER_SIZE 256u
#define TEST_ELF_SEGMENT_OFFSET 128u
#define TEST_ELF_SEGMENT_SIZE 16u
#define TEST_ELF_PAGE 4096u
#define TEST_ELF_PHDR_OFFSET 64u
#define TEST_ELF_PHDR_SIZE 56u
#define TEST_ELF_MANY_SIZE (TEST_ELF_PHDR_OFFSET + (TEST_ELF_PHDR_SIZE * (LOADER_MAX_SEGMENTS + 1u)) + 16u)
#define TEST_ELF_PRIORITY 2
#define TEST_ELF_NAME_MAX 32
#define TEST_SIZE (1024 * 128)
#define TEST_MAX_PROCESSES 8

static void test_loader_image(
		uint8_t * const image,
		const uint8_t elf_class,
		const uint16_t machine,
		const uint64_t vaddr,
		const uint64_t memsz);

static void test_loader_wrong_class(
		loader_t * const loader,
		const process_t * const creator);

static void test_loader_put(
		uint8_t * const image,
		const uint32_t offset,
		const uint64_t value,
		const uint32_t bytes)
{
	for (uint32_t byte = 0 ; byte < bytes ; byte++)
	{
		image[offset + byte] = (uint8_t)(value >> (8 * byte));
	}
}

#if defined(IS_HOST_UNIT_TEST)

#if defined(__aarch64__)
#define TEST_ELF_MACHINE 183u
#elif defined(__x86_64__)
#define TEST_ELF_MACHINE 62u
#else
#error the ELF machine of this host is not known
#endif

/* inside the 32-bit address space, above the usable memory end the test sets */
#define TEST_ELF_VADDR 0x10000000ull
#define TEST_ELF_USABLE_END 0x1000ull

static process_t * test_loader_find(
		proc_list_t * const list,
		const process_t * const kernel_process,
		const char * const image);

static void test_loader_refused(
		loader_t * const loader,
		const process_t * const creator,
		const char * const message,
		const uint64_t vaddr,
		const uint64_t memsz);

static void test_loader_64(
		proc_list_t * const list,
		loader_t * const loader,
		const process_t * const creator);

static void test_loader_many_segments(
		uint8_t * const image,
		const uint32_t size,
		const uint32_t count);

static void test_loader_segment_limit(
		proc_list_t * const list,
		loader_t * const loader,
		const process_t * const creator);

#endif

void test_loader(void)
{
	char * const pool_mem = (char*)mem_alloc(mem_get_default_pool(), TEST_SIZE);
	mem_pool_info_t * pool = NULL;
	mem_init_memory_pool((mem_t)pool_mem, TEST_SIZE, &pool);

	scheduler_t * const sch = sch_create_scheduler(pool);
	process_t kproc;
	util_memset(&kproc, 0, sizeof(kproc));
	kproc.kernel_process = true;
	kproc.process_id = 1;
	kproc.parent_pool = pool;
	kproc.private_pool = pool;
	proc_list_t * const list = proc_create(pool, sch, NULL);
	proc_set_kernel_process(list, &kproc);
	thread_t idle;
	util_memset(&idle, 0, sizeof(idle));
	idle.parent = &kproc;
	sch->curr_thread = &idle;
	/* a process frees its image from the default pool */
	loader_t * const loader = loader_create(mem_get_default_pool(), list);
	kernel_assert("the loader should be created", loader != NULL);

	test_loader_wrong_class(loader, &kproc);
#if defined(IS_HOST_UNIT_TEST)
	test_loader_64(list, loader, &kproc);
#endif

	mem_free(mem_get_default_pool(), pool_mem);
}

/* a little endian executable with one read/execute segment, laid out as the 64-bit class */
static void test_loader_image(
		uint8_t * const image,
		const uint8_t elf_class,
		const uint16_t machine,
		const uint64_t vaddr,
		const uint64_t memsz)
{
	util_memset(image, 0, TEST_ELF_BUFFER_SIZE);
	image[0] = 0x7F;
	image[1] = 'E';
	image[2] = 'L';
	image[3] = 'F';
	image[4] = elf_class;
	image[5] = 1;
	image[6] = 1;
	test_loader_put(image, 16, 2, 2);
	test_loader_put(image, 18, machine, 2);
	test_loader_put(image, 20, 1, 4);
	test_loader_put(image, 24, vaddr, 8);
	test_loader_put(image, 32, 64, 8);
	test_loader_put(image, 52, 64, 2);
	test_loader_put(image, 54, 56, 2);
	test_loader_put(image, 56, 1, 2);
	/* the program header */
	test_loader_put(image, 64, 1, 4);
	test_loader_put(image, 68, 5, 4);
	test_loader_put(image, 72, TEST_ELF_SEGMENT_OFFSET, 8);
	test_loader_put(image, 80, vaddr, 8);
	test_loader_put(image, 88, vaddr, 8);
	test_loader_put(image, 96, TEST_ELF_SEGMENT_SIZE, 8);
	test_loader_put(image, 104, memsz, 8);
	test_loader_put(image, 112, TEST_ELF_PAGE, 8);
	for (uint32_t byte = 0 ; byte < TEST_ELF_SEGMENT_SIZE ; byte++)
	{
		image[TEST_ELF_SEGMENT_OFFSET + byte] = (uint8_t)(0xA0 + byte);
	}
}

static void test_loader_wrong_class(
		loader_t * const loader,
		const process_t * const creator)
{
	uint8_t image[TEST_ELF_BUFFER_SIZE];
	const uint8_t native_class = (sizeof(void*) == 8) ? TEST_ELF_CLASS_64 : TEST_ELF_CLASS_32;
	const uint8_t other_class = (native_class == TEST_ELF_CLASS_64) ? TEST_ELF_CLASS_32 : TEST_ELF_CLASS_64;
	test_loader_image(image, other_class, 0, 0, 0);
	kernel_assert("an executable of the other word size should be refused",
			load_elf(loader, creator, image, sizeof(image), "wrong", TEST_ELF_PRIORITY, 0) == INVALID_ELF);
}

#if defined(IS_HOST_UNIT_TEST)

static process_t * test_loader_find(
		proc_list_t * const list,
		const process_t * const kernel_process,
		const char * const image)
{
	process_t * found = NULL;
	process_t * process = NULL;
	list_it_t * const it = proc_list_procs(list);
	bool_t more = list_it_get(it, &process);
	for (uint32_t index = 0 ; more && !found && index < TEST_MAX_PROCESSES ; index++)
	{
		if (process != kernel_process && util_streq(process_get_image(process), image, TEST_ELF_NAME_MAX))
		{
			found = process;
		}
		more = list_it_next(it, &process);
	}
	list_it_delete(it);
	return found;
}

static void test_loader_refused(
		loader_t * const loader,
		const process_t * const creator,
		const char * const message,
		const uint64_t vaddr,
		const uint64_t memsz)
{
	uint8_t image[TEST_ELF_BUFFER_SIZE];
	test_loader_image(image, TEST_ELF_CLASS_64, TEST_ELF_MACHINE, vaddr, memsz);
	kernel_assert(message,
			load_elf(loader, creator, image, sizeof(image), "refused", TEST_ELF_PRIORITY, 0) == INVALID_ELF);
}

static void test_loader_64(
		proc_list_t * const list,
		loader_t * const loader,
		const process_t * const creator)
{
	uint8_t image[TEST_ELF_BUFFER_SIZE];
	test_loader_image(image, TEST_ELF_CLASS_64, TEST_ELF_MACHINE, TEST_ELF_VADDR, TEST_ELF_SEGMENT_SIZE);
	host_usable_memory_end = TEST_ELF_USABLE_END;

	kernel_assert("a 64-bit executable should load",
			load_elf(loader, creator, image, sizeof(image), "elf64", TEST_ELF_PRIORITY, 0) == NO_ERROR);
	process_t * const process = test_loader_find(list, creator, "elf64");
	kernel_assert("the process should be listed", process != NULL);
	kernel_assert("the entry point should keep its upper half",
			(mem_t)thread_get_entry_point(process_get_main_thread(process)) == TEST_ELF_VADDR);
	const uint8_t * const real = (const uint8_t*)process_user_range(process, TEST_ELF_VADDR, TEST_ELF_SEGMENT_SIZE, false);
	kernel_assert("the segment should be mapped", real != NULL);
	kernel_assert("the segment should be copied", real[0] == 0xA0 && real[TEST_ELF_SEGMENT_SIZE - 1] == 0xAF);
	process_thread_exit(process, process_get_main_thread(process));
	process_exit(process);
	proc_delete_proc(list, process);

	/* only the low half of this address is below the kernel address space */
	test_loader_refused(loader, creator, "a segment above 4GB should be refused",
			0x100000000ull + TEST_ELF_VADDR, TEST_ELF_SEGMENT_SIZE);
	test_loader_refused(loader, creator, "a segment that wraps the address space should be refused",
			0x7FFFF000ull, 0xFFFFFFFFFFFFF000ull);
	uint8_t aligned[TEST_ELF_BUFFER_SIZE];
	test_loader_image(aligned, TEST_ELF_CLASS_64, TEST_ELF_MACHINE, TEST_ELF_VADDR, TEST_ELF_SEGMENT_SIZE);
	test_loader_put(aligned, 112, 0x8000000000000001ull, 8);
	kernel_assert("a huge alignment should be refused",
			load_elf(loader, creator, aligned, sizeof(aligned), "aligned", TEST_ELF_PRIORITY, 0) == INVALID_ELF);
	test_loader_segment_limit(list, loader, creator);
	host_usable_memory_end = 0;
}

/* the 64-bit image with count PT_LOAD headers, one page apart, none with file data */
static void test_loader_many_segments(
		uint8_t * const image,
		const uint32_t size,
		const uint32_t count)
{
	util_memset(image, 0, size);
	test_loader_image(image, TEST_ELF_CLASS_64, TEST_ELF_MACHINE, TEST_ELF_VADDR, TEST_ELF_SEGMENT_SIZE);
	test_loader_put(image, 56, count, 2);
	for (uint32_t segment = 0 ; segment < count ; segment++)
	{
		const uint32_t header = TEST_ELF_PHDR_OFFSET + (segment * TEST_ELF_PHDR_SIZE);
		const uint64_t vaddr = TEST_ELF_VADDR + ((uint64_t)segment * TEST_ELF_PAGE);
		test_loader_put(image, header, 1, 4);
		test_loader_put(image, header + 4, 5, 4);
		test_loader_put(image, header + 8, size, 8);
		test_loader_put(image, header + 16, vaddr, 8);
		test_loader_put(image, header + 24, vaddr, 8);
		test_loader_put(image, header + 32, 0, 8);
		test_loader_put(image, header + 40, TEST_ELF_SEGMENT_SIZE, 8);
		test_loader_put(image, header + 48, TEST_ELF_PAGE, 8);
	}
}

static void test_loader_segment_limit(
		proc_list_t * const list,
		loader_t * const loader,
		const process_t * const creator)
{
	uint8_t image[TEST_ELF_MANY_SIZE];
	test_loader_many_segments(image, sizeof(image), LOADER_MAX_SEGMENTS);
	kernel_assert("an executable with the most segments should load",
			load_elf(loader, creator, image, sizeof(image), "elfmax", TEST_ELF_PRIORITY, 0) == NO_ERROR);
	process_t * const process = test_loader_find(list, creator, "elfmax");
	kernel_assert("the process with the most segments should be listed", process != NULL);
	process_thread_exit(process, process_get_main_thread(process));
	process_exit(process);
	proc_delete_proc(list, process);

	test_loader_many_segments(image, sizeof(image), LOADER_MAX_SEGMENTS + 1);
	kernel_assert("an executable with too many segments should be refused",
			load_elf(loader, creator, image, sizeof(image), "elftoo", TEST_ELF_PRIORITY, 0) == INVALID_ELF);
	kernel_assert("a refused executable should not be listed", test_loader_find(list, creator, "elftoo") == NULL);
}

#endif
