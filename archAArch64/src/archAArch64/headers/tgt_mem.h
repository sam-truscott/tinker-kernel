/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */
#ifndef TGT_MEM_H_
#define TGT_MEM_H_

#include "tgt_types.h"

#define MMU_PAGE_SIZE 	4096

/* v0-v31 are 128 bits each, twice the room that fp_block_t has by default */
#define FP_BLOCK_REGISTER_WORDS 128u

/* where the exception vectors are mapped, in the kernel-only (TTBR1) half of the address space */
#define TGT_VECTOR_PAGE_ADDRESS 0xFFFFFFFFFFFF0000ull

typedef struct tgt_mem
{
	uint32_t unused;
} tgt_mem_t;

#define AARCH64_TABLE_ENTRIES 512u

/* a translation table of any level: 512 entries of 8 bytes, which is one page. A process's page table is its level 1 table */
typedef struct tgt_pg_tbl
{
	uint64_t entry[AARCH64_TABLE_ENTRIES];
} tgt_pg_tbl_t;

typedef uint64_t mem_t;

#endif /* TGT_MEM_H_ */
