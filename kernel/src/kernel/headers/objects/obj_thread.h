/*
 *
 * TINKER Source Code
 * 
 *
 *  [2009] - [2013] Samuel Steven Truscott
 *  All Rights Reserved.
 */
#ifndef OBJ_THREAD_H_
#define OBJ_THREAD_H_

#include "tinker_api_time.h"
#include "config.h"
#include "objects/object.h"
#include "objects/object_table.h"
#include "process/thread.h"
#include "scheduler/scheduler.h"
#include "time/alarm_manager.h"

typedef struct object_thread_t object_thread_t;
typedef struct registry_t registry_t;
typedef struct thread_wait_link_t thread_wait_link_t;

typedef char registry_key_t[MAX_SHARED_OBJECT_NAME_LENGTH];

return_t obj_create_thread(
		mem_pool_info_t * const pool,
		scheduler_t * const scheduler,
		alarm_manager_t * const alarm_manager,
		object_table_t * const table,
		const uint32_t thread_id,
		thread_t * const thread,
		object_number_t * const object_no);

void obj_delete_thread(object_thread_t * const thread);

object_thread_t * obj_cast_thread(void * const o);

object_number_t obj_thread_get_oid(const object_thread_t * const o);

return_t obj_exit_thread(
		object_thread_t * const o);

return_t obj_set_thread_waiting(
		object_thread_t * const o,
		const object_t * const waiting_on);

bool_t obj_thread_is_waiting_on(
		const object_thread_t * const o,
		const object_t * const waiting_on);

return_t obj_set_thread_ready(
		object_thread_t * const o);

return_t obj_get_thread_state(
		object_thread_t * const o,
		thread_state_t * const state);

return_t obj_get_thread_priority(
		object_thread_t * const o,
		uint8_t * const priority);

priority_t obj_get_thread_priority_ex(object_thread_t * const o);

return_t obj_set_thread_priority(
		object_thread_t * const o,
		const uint8_t priority);

return_t obj_reset_thread_original_priority(
		object_thread_t * const o);

return_t obj_set_thread_original_priority(
		object_thread_t * const o);

priority_t obj_get_thread_original_priority_ex(object_thread_t * const o);

thread_t * obj_get_thread(const object_thread_t * const o);

/* records a held object, once per count; false if the thread already holds MAX_HELD_SEMAPHORES */
bool_t obj_thread_add_held(
		object_thread_t * const o,
		object_t * const held);

/* records the registry name a thread is queued on so its exit can dequeue it */
void obj_thread_set_registry_wait(
		object_thread_t * const o,
		registry_t * const reg,
		const registry_key_t * const key);

registry_t * obj_thread_get_registry_wait(const object_thread_t * const o);

const registry_key_t * obj_thread_get_registry_wait_key(const object_thread_t * const o);

void obj_thread_clear_registry_wait(object_thread_t * const o);

bool_t obj_thread_remove_held(
		object_thread_t * const o,
		object_t * const held);

uint32_t obj_thread_held_count(const object_thread_t * const o);

/**
 * The thread's place in the wait queue it is blocked on, for thread_wait_queue only
 */
thread_wait_link_t * obj_thread_get_wait_link(object_thread_t * const o);

/* removes and returns the first object the thread holds, or NULL */
object_t * obj_thread_take_held(object_thread_t * const o);

return_t obj_thread_sleep(object_thread_t * const o, const tinker_time_t * const duration);

#endif /* OBJ_THREAD_H_ */
