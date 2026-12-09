/*
 *
 * TINKER Source Code
 * 
 *
 *  [2009] - [2013] Samuel Steven Truscott
 *  All Rights Reserved.
 */
#ifndef REGISTRY_H_
#define REGISTRY_H_

#include "tinker_api_types.h"
#include "tinker_api_errors.h"
#include "config.h"
#include "process/process.h"
#include "objects/obj_thread.h"

typedef struct registry_t registry_t;

registry_t * registry_create(mem_pool_info_t * const pool);

bool_t registry_access_is_valid(const tinker_object_access_t access);

return_t regsitery_add(
		registry_t * const reg,
		const char * const name,
		process_t * const process,
		const object_number_t number,
		const tinker_object_access_t access);

/*
 * Kernel requesters may open anything. Otherwise the entry's access decides:
 * PUBLIC any process, FAMILY the owner and the processes it (indirectly) started,
 * PRIVATE the owner only. Anything else returns PERMISSION_DENIED.
 */
return_t registry_get(
		registry_t * const reg,
		const char * const name,
		const process_t * const requester,
		process_t ** process,
		object_number_t * objno);

return_t registry_wait_for(
		registry_t * const reg,
		object_thread_t * const thread,
		const char * const name);

/* takes the thread out of any wait queue so a name being added never wakes a freed thread */
void registry_thread_exit(object_thread_t * const thread);

return_t registry_remove(
		registry_t * const reg,
		const char * const name,
		const process_t * const process,
		const object_number_t number);

#endif /* REGISTRY_H_ */
