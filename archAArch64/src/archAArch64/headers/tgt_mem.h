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

/* where the exception vectors are mapped, in the kernel-only (TTBR1) half of the address space */
#define TGT_VECTOR_PAGE_ADDRESS 0xFFFFFFFFFFFF0000ull

/* 4 KB granule: every table level holds 512 eight byte descriptors */
#define AARCH64_TABLE_ENTRIES 512

typedef struct tgt_mem
{
	uint32_t unused;
} tgt_mem_t;

typedef struct tgt_pg_tbl
{
	uint64_t entry[AARCH64_TABLE_ENTRIES];
} tgt_pg_tbl_t;

#define PAGE_TABLE_SIZE sizeof(tgt_pg_tbl_t)

typedef uint64_t mem_t;

#endif /* TGT_MEM_H_ */
