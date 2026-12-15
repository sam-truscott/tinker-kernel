/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2016] Samuel Steven Truscott
 *  All Rights Reserved.
 */

#include "loader/loader.h"
#include "loader/loader_access.h"
#include "elfload.h"
#include "utils/util_memcpy.h"
#include "utils/util_memset.h"
#include "utils/util_strcpy.h"
#include "utils/util_strcat.h"
#include "process/process.h"
#include "memory/mem_pool.h"
#include "console/print_out.h"
#include "config.h"
#include "board_support.h"
#include "tgt.h"

/* no PT_LOAD segment found: every segment the loader accepts is below the kernel address space */
#define LOADER_NO_ADDRESS (~(mem_t)0)

/* the alignment goes to the allocator, which loops for ever on some huge values */
#define LOADER_MAX_ALIGN (1024 * 1024)

#pragma GCC diagnostic ignored "-Wunused-variable"
#pragma GCC diagnostic ignored "-Wunused-parameter"

typedef struct loader_t
{
	mem_pool_info_t * pool;
	proc_list_t * list;
	const void * current_data;
	mem_t current_length;
} loader_internal_t;

/**
 * Copy memory from the offset into the data to some virtual location
 */
static bool fpread(el_ctx *ctx, void *dest, size_t nb, size_t offset)
{
	const loader_t * const loader = (const loader_t*)ctx->user_param;
	debug_print(ELF_LOADER, "Loader: Reading %p bytes to %p with offset %p\n", nb, dest, offset);
	if (offset > loader->current_length || nb > loader->current_length - offset)
	{
		return false;
	}
	util_memcpy(dest, (const uint8_t*)loader->current_data + offset, nb);
	return true;
}

static bool_t loader_add_parts(
		el_ctx * const ctx,
		const Elf_Phdr * const segment,
		const mem_t real_offset,
		mem_pool_info_t * const pool,
		const char * const name,
		tinker_mempart_t ** const first_part,
		tinker_mempart_t ** const last_part);

static void loader_free_parts(
		mem_pool_info_t * const pool,
		tinker_mempart_t * const first_part);

static uint32_t loader_page_flags(
		el_ctx * const ctx,
		const Elf_Phdr * const segment,
		const mem_t page);

static bool_t loader_segment_overlaps(
		el_ctx * const ctx,
		const Elf_Phdr * const segment,
		const unsigned segment_index);

static bool_t loader_segment_count_allowed(el_ctx * const ctx);

static bool_t loader_segment_allowed(const mem_t vaddr, const mem_t size)
{
	return vaddr > bsp_get_usable_memory_end()
			&& vaddr < KERNEL_ADDRESS_SPACE
			&& size <= (KERNEL_ADDRESS_SPACE - vaddr);
}

static mem_t loader_page_round_up(const mem_t size)
{
	return (size + (MMU_PAGE_SIZE - 1)) & ~(mem_t)(MMU_PAGE_SIZE - 1);
}

static void *alloccb(
    el_ctx *ctx,
    Elf_Addr phys,
    Elf_Addr virt,
    Elf_Addr size)
{
	debug_print(ELF_LOADER, "Loader: alloccb p=%p, v=%p, size=%p\n", phys, virt, size);
	(void) ctx;
    return (void*) virt;
}

loader_t * loader_create(
		mem_pool_info_t * const pool,
		proc_list_t * const list)
{
	loader_t * load = (loader_t*)mem_alloc(pool, sizeof(loader_t));
	if (load)
	{
		util_memset(load, 0, sizeof(loader_t));
		load->pool = pool;
		load->list = list;
	}
	return load;
}

return_t load_elf(
		loader_t * const loader,
		const process_t * const creator,
		const void * const data,
		const mem_t length,
		const char * const image,
		const priority_t priority,
		const uint32_t flags)
{
	const return_t allowed = process_check_priority(creator, priority);
	if (allowed != NO_ERROR)
	{
		return allowed;
	}
	el_ctx ctx;
	el_status status;
	ctx.user_param = (void*)loader;
	loader->current_data = data;
	loader->current_length = length;
	ctx.pread = fpread;

	status = el_init(&ctx);
	if (EL_OK != status)
	{
		debug_print(ELF_LOADER, "Loader: Failed to init ELF context: %d\n", status);
		return INVALID_ELF;
	}

	if (!loader_segment_count_allowed(&ctx))
	{
		debug_print(ELF_LOADER, "Loader: Rejecting ELF with more than %d segments\n", LOADER_MAX_SEGMENTS);
		return INVALID_ELF;
	}

	/* segments must sit between the kernel's identity mapped RAM and the kernel address space */
	mem_t min_vaddr = LOADER_NO_ADDRESS;
	{
		Elf_Phdr ph;
		unsigned i = 0;
		while (el_findphdr(&ctx, &ph, PT_LOAD, &i) == EL_OK && i != (unsigned)-1)
		{
			if (!loader_segment_allowed(ph.p_vaddr, ph.p_memsz)
					|| ph.p_filesz > ph.p_memsz
					|| loader_segment_overlaps(&ctx, &ph, i))
			{
				debug_print(ELF_LOADER, "Loader: Rejecting segment at %p size %p\n", ph.p_vaddr, ph.p_memsz);
				return INVALID_ELF;
			}
			if (ph.p_vaddr < min_vaddr)
			{
				min_vaddr = ph.p_vaddr;
			}
			i++;
		}
	}
	if (min_vaddr == LOADER_NO_ADDRESS
			|| ctx.ehdr.e_entry < min_vaddr
			|| ctx.ehdr.e_entry >= ctx.memsz
			|| ctx.align > LOADER_MAX_ALIGN)
	{
		return INVALID_ELF;
	}
	/* keep each segment's offset within its page the same in the buffer as in its virtual address */
	min_vaddr &= ~(MMU_PAGE_SIZE - 1);

	/* the pages are mapped whole, so the buffer must end on a page boundary or the process reaches what follows it */
	const mem_t load_size = loader_page_round_up(ctx.memsz - min_vaddr);
	const mem_t load_align = (ctx.align < MMU_PAGE_SIZE) ? MMU_PAGE_SIZE : ctx.align;
	void * buffer = mem_alloc_aligned(loader->pool, load_size, load_align);
	if (!buffer)
	{
		return OUT_OF_MEMORY;
	}
	/* libelf only writes the segments, the gaps and the end of the last page would be left as the pool had them */
	util_memset(buffer, 0, load_size);
	/* libelf loads each segment at base + p_vaddr */
	ctx.base_load_vaddr = ctx.base_load_paddr = (uintptr_t) buffer - min_vaddr;
	debug_print(ELF_LOADER, "Loader: Allocating %p bytes with %p alignment: %p\n", ctx.memsz, ctx.align, buffer);
	status = el_load(&ctx, alloccb);
	if (EL_OK != status)
	{
		debug_print(ELF_LOADER, "Loader: Failed to load ELF: %d\n", status);
		mem_free(loader->pool, buffer);
		return INVALID_ELF;
	}

	Elf_Phdr addr;
	unsigned ctr = 0;
	tinker_mempart_t * first_part = NULL;
	tinker_mempart_t * current_part = first_part;
	while (EL_OK == status)
	{
		util_memset(&addr, 0, sizeof(Elf_Phdr));
		status = el_findphdr(&ctx, &addr, PT_LOAD, &ctr);
		if (EL_OK == status)
		{
			if (ctr == 0xffffffffu)
			{
				break;
			}
			else
			{
				ctr++;
				char name[33];
				util_memset(name, 0, 33);
				util_strcpy(name, "ELF", 32);
				if (is_debug_enabled(ELF_LOADER))
				{
					util_strcat(name, " ", 32);
					debug_print(ELF_LOADER, "Loader: PT_LOAD: %d: type %d, offset 0x%8P, virt 0x%8P, phy 0x%8P sz %p align %p flags %d\n",
							ctr,
							addr.p_type,
							addr.p_offset,
							addr.p_vaddr,
							addr.p_paddr,
							addr.p_memsz,
							addr.p_align,
							addr.p_flags);

					if (addr.p_flags & PF_X)
					{
						debug_print(ELF_LOADER, "Loader: PT_LOAD: %d: Executable\n", ctr);
						util_strcat(name, "X", 32);
					}
					if (addr.p_flags & PF_W)
					{
						debug_print(ELF_LOADER, "Loader: PT_LOAD: %d: Writable\n", ctr);
						util_strcat(name, "W", 32);
					}
					if (addr.p_flags & PF_R)
					{
						debug_print(ELF_LOADER, "Loader: PT_LOAD: %d: Readable\n", ctr);
						util_strcat(name, "R", 32);
					}
				}
				if (!loader_add_parts(&ctx, &addr, (mem_t)buffer - min_vaddr, loader->pool, name, &first_part, &current_part))
				{
					loader_free_parts(loader->pool, first_part);
					mem_free(loader->pool, buffer);
					return OUT_OF_MEMORY;
				}
			}
		}
		else
		{
			debug_print(ELF_LOADER, "Loader: Failed to find next section: %d\n", status);
			break;
		}
	}
	return_t ret = NO_ERROR;
	if (first_part)
	{
		process_t * proc = NULL;
		tinker_meminfo_t memory =
		{
				// FIXME 1k stack and heap predefined?
				.stack_size = 4096,
				.heap_size = 4096 * 4,
				.first_part = first_part
		};
		debug_print(ELF_LOADER, "Loader: Start address of app is: %p (0x%p)\n", ctx.ehdr.e_entry, ctx.ehdr.e_entry + (mem_t)buffer);
		ret = proc_create_process(
				loader->list,
				image,
				"main",
				(thread_entry_point*)(ctx.ehdr.e_entry),
				priority,
				&memory,
				flags,
				buffer,
				load_size,
				&proc);
		tgt_code_loaded(buffer, load_size);
		loader_free_parts(loader->pool, first_part);
	}
	else
	{
		ret = INVALID_ELF;
	}
	if (ret != NO_ERROR)
	{
		mem_free(loader->pool, buffer);
	}
	return ret;
}

/* the other loops walk every segment for each segment, so the count has to be bounded first */
static bool_t loader_segment_count_allowed(el_ctx * const ctx)
{
	Elf_Phdr segment;
	unsigned index = 0;
	unsigned count = 0;
	while (el_findphdr(ctx, &segment, PT_LOAD, &index) == EL_OK && index != (unsigned)-1)
	{
		count++;
		if (count > LOADER_MAX_SEGMENTS)
		{
			return false;
		}
		index++;
	}
	return true;
}

/* the segment's flags plus those of every segment it shares the page with */
static uint32_t loader_page_flags(
		el_ctx * const ctx,
		const Elf_Phdr * const segment,
		const mem_t page)
{
	uint32_t flags = segment->p_flags;
	Elf_Phdr other;
	unsigned index = 0;
	while (el_findphdr(ctx, &other, PT_LOAD, &index) == EL_OK && index != (unsigned)-1)
	{
		flags = loader_flags_for_shared_pages(
				page,
				MMU_PAGE_SIZE,
				flags,
				other.p_vaddr,
				other.p_memsz,
				other.p_flags);
		index++;
	}
	return flags;
}

/* segments that overlap would put two sets of permissions on the same memory */
static bool_t loader_segment_overlaps(
		el_ctx * const ctx,
		const Elf_Phdr * const segment,
		const unsigned segment_index)
{
	Elf_Phdr other;
	unsigned index = 0;
	while (el_findphdr(ctx, &other, PT_LOAD, &index) == EL_OK && index != (unsigned)-1)
	{
		if (index != segment_index
				&& loader_ranges_overlap(segment->p_vaddr, segment->p_memsz, other.p_vaddr, other.p_memsz))
		{
			return true;
		}
		index++;
	}
	return false;
}

static void loader_free_parts(
		mem_pool_info_t * const pool,
		tinker_mempart_t * const first_part)
{
	tinker_mempart_t * part = first_part;
	while (part)
	{
		tinker_mempart_t * const next = part->next;
		mem_free(pool, part);
		part = next;
	}
}

/*
 * A page has one set of permissions so a page two segments share needs both segments'
 * permissions, but the rest of each segment keeps its own: a segment becomes up to
 * three parts. The parts are user only: the kernel never runs code from a user segment,
 * so PXN can cover it.
 */
static bool_t loader_add_parts(
		el_ctx * const ctx,
		const Elf_Phdr * const segment,
		const mem_t real_offset,
		mem_pool_info_t * const pool,
		const char * const name,
		tinker_mempart_t ** const first_part,
		tinker_mempart_t ** const last_part)
{
	loader_range_t ranges[LOADER_MAX_RANGES];
	const mem_t end = segment->p_vaddr + segment->p_memsz;
	const mem_t first_page = segment->p_vaddr & ~(mem_t)(MMU_PAGE_SIZE - 1);
	const mem_t last_page = (segment->p_memsz ? (end - 1) : segment->p_vaddr) & ~(mem_t)(MMU_PAGE_SIZE - 1);
	const uint32_t count = loader_split_segment(
			segment->p_vaddr,
			segment->p_memsz,
			segment->p_flags,
			loader_page_flags(ctx, segment, first_page),
			loader_page_flags(ctx, segment, last_page),
			ranges);
	for (uint32_t range = 0 ; range < count ; range++)
	{
		tinker_mempart_t * const part = (tinker_mempart_t*)mem_alloc(pool, sizeof(tinker_mempart_t));
		if (!part)
		{
			return false;
		}
		util_memset(part, 0, sizeof(tinker_mempart_t));
		part->real = ranges[range].start + real_offset;
		part->virt = ranges[range].start;
		part->size = ranges[range].size;
		part->mem_type = MEM_RANDOM_ACCESS_MEMORY;
		part->priv = MEM_USER_ACCESS;
		part->access = loader_access_for_flags(ranges[range].flags);
		util_strcpy(part->name, name, 32);
		if (*last_part)
		{
			(*last_part)->next = part;
		}
		else
		{
			*first_part = part;
		}
		*last_part = part;
	}
	return true;
}
