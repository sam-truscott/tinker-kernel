/*
 *
 * TINKER Source Code
 * 
 *
 *  [2009] - [2013] Samuel Steven Truscott
 *  All Rights Reserved.
 */
#ifndef OBJ_SEMAPHORE_H_
#define OBJ_SEMAPHORE_H_

#include "registry.h"
#include "process/process.h"
#include "objects/object.h"
#include "objects/obj_thread.h"

typedef struct object_sema_t object_sema_t;

object_sema_t * obj_cast_semaphore(void * o);

object_number_t obj_semaphore_get_oid
	(const object_sema_t * const o);

return_t obj_create_semaphore(
		registry_t * const reg,
		process_t * const process,
		object_number_t * objectno,
		const char * name,
		const uint32_t initial_count,
		const tinker_object_access_t access);

return_t obj_open_semaphore(
		registry_t * const reg,
		process_t * const process,
		object_number_t * objectno,
		const char * name);

return_t object_delete_semaphore(
		object_sema_t * const semaphore);

return_t obj_get_semaphore(
		object_thread_t * const thread,
		object_sema_t * const semaphore);

return_t obj_release_semaphore(
		object_thread_t * const thread,
		object_sema_t * const semaphore);

/* gives back what an exiting thread holds and takes it out of any queue it's waiting in */
void obj_semaphore_thread_exit(object_thread_t * const thread);

uint32_t obj_get_sema_count(const object_sema_t * const sema);

uint32_t obj_get_sema_alloc(const object_sema_t * const sema);

/* used by the kernel tests */
uint32_t obj_get_sema_holder_count(const object_sema_t * const sema);

priority_t obj_get_sema_highest_priority(const object_sema_t * const sema);

#endif /* OBJ_SEMAPHORE_H_ */
