/*
 *
 * TINKER Source Code
 * 
 *
 *  [2009] - [2013] Samuel Steven Truscott
 *  All Rights Reserved.
 */
#ifndef TGT_H_
#define TGT_H_

#include "tgt_types.h"
#include "process/process.h"

void tgt_initialise(void);

/*
 * Interrupts
 */

void tgt_enter_usermode(void);

void tgt_disable_external_interrupts(void);

return_t tgt_initialise_process(process_t * const process);

tgt_pg_tbl_t * tgt_initialise_page_table(mem_pool_info_t * const pool);

/* real address of the page to map at TGT_VECTOR_PAGE_ADDRESS, 0 if there isn't one */
mem_t tgt_get_vector_page(void);

return_t tgt_map_memory(
		const process_t * const process,
		const mem_section_t * const section);

void tgt_unmap_memory(
		const process_t * const process,
		const mem_section_t * const section);

return_t tgt_initialise_context(
		const thread_t * thread,
		tgt_context_t ** const context,
		const mem_t exit_function);

void tgt_destroy_context(
		mem_pool_info_t * const pool,
		tgt_context_t * const context);

/* the FP state that goes with a thread's context, NULL if there is no context */
fp_block_t * tgt_get_fp_block(tgt_context_t * const context);

/*
 * The FPU hooks used by the lazy switching in fp_block.h. All do nothing without an FPU, and
 * save/zero/load need it enabled.
 */

/* true if this undefined instruction exception may just be a user thread's first use of a disabled FPU */
bool_t tgt_fpu_is_access_trap(const tgt_context_t * const context);

void tgt_fpu_enable(void);

void tgt_fpu_disable(void);

void tgt_fpu_save(fp_block_t * const block);

void tgt_fpu_zero(void);

void tgt_fpu_load(const fp_block_t * const block);

/* if process's page table is the active one, switch to fallback's so it can be freed */
void tgt_leave_page_table(
		const process_t * const process,
		const process_t * const fallback);

void tgt_prepare_context(
		tgt_context_t * const context,
		const thread_t * const thread,
        const process_t * const current_process);

mem_t tgt_get_frame_pointer(void);

mem_t tgt_get_stack_pointer(void);

mem_t tgt_get_context_stack_pointer(const tgt_context_t * const context);

mem_t tgt_get_pc(const tgt_context_t * const context);

void tgt_load_context(
		const tgt_context_t * const thread,
		tgt_context_t * const context);

void tgt_save_context(
		tgt_context_t * const thread,
		const tgt_context_t * const context);

mem_t tgt_get_syscall_param(
		tgt_context_t * const context,
		const uint8_t param);

void tgt_set_context_param(
		tgt_context_t * const context,
		const uint8_t index,
		const mem_t parameter);

void tgt_set_syscall_return(
        tgt_context_t * const context,
		const mem_t value);

void tgt_wait_for_interrupt(void);

/*
 * Code has been written to [start, start + size) (an app's, by the loader, or a process's own, by the code written system
 * call): make the CPU fetch the new instructions, not what was there before
 * (nothing to do where there is no data cache or the caches are coherent with instruction fetches).
 */
void tgt_code_loaded(
		const void * const start,
		const mem_t size);

#endif /* TGT_H_ */
