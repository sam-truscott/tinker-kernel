/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2015] Samuel Steven Truscott
 *  All Rights Reserved.
 */

#include <stdlib.h>
#include <stdio.h>
#include <signal.h>

#include "tinker_api_errors.h"
#include "memory/mem_pool.h"
#include "process/fp_block.h"
#include "host_stubs.h"

/* process.h clashes with the host's headers, so only what the context stubs use */
typedef struct thread_t thread_t;
typedef struct process_t process_t;
typedef struct mem_section_t mem_section_t;
process_t * thread_get_parent(const thread_t * const thread);
mem_pool_info_t * process_get_mem_pool(const process_t * const process);

#define HOST_MEMORY_SIZE 4 * 1024 * 1024
/* about the size of the ARM context, so allocation failures unwind as they would on target */
#define HOST_CONTEXT_SIZE 68

/* laid out as the ARM thread context is: the frame, then the FP block */
typedef struct host_thread_context_t
{
	unsigned char frame[HOST_CONTEXT_SIZE];
	fp_block_t fp;
} host_thread_context_t;

static mem_t memory = 0;

unsigned int __text = 0;
unsigned int __text_end = 0;
unsigned int __data_end = 0;
unsigned int __api = 0;
unsigned int __api_end = 0;

void TINKER_API_CALL_7()
{

}

void bsp_initialise()
{
	memory = (mem_t)malloc(HOST_MEMORY_SIZE);
}

void bsp_setup() {}

mem_t bsp_get_usable_memory_start()
{
	return (mem_t)memory;
}

mem_t host_usable_memory_end = 0;

mem_t bsp_get_usable_memory_end(void)
{
	return host_usable_memory_end ? host_usable_memory_end : ((mem_t)memory) + HOST_MEMORY_SIZE;
}

mem_t bsp_get_kernel_image_start()
{
	return 0;
}

mem_t tgt_get_vector_page()
{
	return 0;
}

void bsp_enable_schedule_timer() {}

/* a host syscall context is the syscall number then its 7 parameters; the return replaces the number */
#define HOST_SYSCALL_WORDS 8

mem_t tgt_get_syscall_param(
		const mem_t * const context,
		const uint8_t param)
{
	return (context && param < HOST_SYSCALL_WORDS) ? context[param] : 0;
}

void tgt_set_syscall_return(
		mem_t * const context,
		const mem_t ret)
{
	if (context)
	{
		context[0] = ret;
	}
}
tgt_pg_tbl_t* tgt_initialise_page_table(mem_pool_info_t * const pool) { return mem_alloc(pool, 4); }
return_t host_map_memory_result = NO_ERROR;
uint32_t host_map_memory_successes = 0;
return_t tgt_map_memory(
		const process_t * const process,
		const mem_section_t * const section)
{
	(void)process;
	(void)section;
	if (host_map_memory_successes > 0)
	{
		host_map_memory_successes--;
		return NO_ERROR;
	}
	return host_map_memory_result;
}
void tgt_unmap_memory() {}
return_t tgt_initialise_process() { return NO_ERROR; }
void tgt_load_context() {}
void tgt_save_context() {}
return_t tgt_initialise_context(
		const thread_t * const thread,
		tgt_context_t ** const context,
		const mem_t exit_function)
{
	(void)exit_function;
	host_thread_context_t * const thread_context = mem_alloc(
			process_get_mem_pool(thread_get_parent(thread)),
			sizeof(host_thread_context_t));
	*context = (tgt_context_t*)thread_context;
	if (!thread_context)
	{
		return OUT_OF_MEMORY;
	}
	fp_block_initialise(&thread_context->fp);
	return NO_ERROR;
}
fp_block_t * tgt_get_fp_block(tgt_context_t * const context)
{
	return context ? &((host_thread_context_t*)context)->fp : NULL;
}
/* records the FPU hook calls so the lazy switching policy can be checked on the host */
char host_fpu_calls[HOST_FPU_CALLS_MAX + 1];
uint32_t host_fpu_call_count = 0;
bool_t host_fpu_access_trap = false;
const fp_block_t * host_fpu_saved = NULL;
const fp_block_t * host_fpu_loaded = NULL;
void host_fpu_reset(void)
{
	host_fpu_call_count = 0;
	host_fpu_calls[0] = 0;
	host_fpu_saved = NULL;
	host_fpu_loaded = NULL;
}
static void host_fpu_call(const char call)
{
	if (host_fpu_call_count < HOST_FPU_CALLS_MAX)
	{
		host_fpu_calls[host_fpu_call_count++] = call;
		host_fpu_calls[host_fpu_call_count] = 0;
	}
}
bool_t tgt_fpu_is_access_trap(const tgt_context_t * const context)
{
	return context != NULL && host_fpu_access_trap;
}
void tgt_fpu_enable(void) { host_fpu_call('E'); }
void tgt_fpu_disable(void) { host_fpu_call('D'); }
void tgt_fpu_save(fp_block_t * const block) { host_fpu_call('S'); host_fpu_saved = block; }
void tgt_fpu_zero(void) { host_fpu_call('Z'); }
void tgt_fpu_load(const fp_block_t * const block) { host_fpu_call('L'); host_fpu_loaded = block; }
void tgt_set_context_param() {}
void tgt_disable_external_interrupts() {}
void tgt_enter_usermode() {}
void tgt_wait_for_interrupt() {raise(SIGABRT);}
void tgt_prepare_context() {}
const void * host_code_loaded_start = NULL;
mem_t host_code_loaded_size = 0;
uint32_t host_code_loaded_count = 0;
void tgt_code_loaded(
		const void * const start,
		const mem_t size)
{
	host_code_loaded_start = start;
	host_code_loaded_size = size;
	host_code_loaded_count++;
}
void tgt_leave_page_table() {}
void tgt_destroy_context(
		mem_pool_info_t * const pool,
		tgt_context_t * const context)
{
	if (context)
	{
		mem_free(pool, context);
	}
}
void tgt_get_context_stack_pointer() {}
mem_t tgt_get_stack_pointer(void) { return 0; }
mem_t tgt_get_pc(const tgt_context_t * const context)
{
	(void)context;
	return 0;
}
void bsp_write_debug_char(char c)
{
	printf("%c", c);
}

void lock_init() {}
void lock() {}
void unlock() {}
