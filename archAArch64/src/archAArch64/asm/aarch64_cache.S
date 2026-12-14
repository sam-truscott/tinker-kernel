/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */

/*
 * Cleans and invalidates every data and unified cache level up to the level of coherency, by set and way: CLIDR_EL1
 * says how many levels and what each is, CCSIDR_EL1 (selected with CSSELR_EL1) the ways and sets of the level, so the
 * loops are as long as the caches are. It uses caller-saved registers only and no memory, so it is safe to run
 * while the data cache is off or its contents are unknown.
 */
.text
.balign 4

.global aarch64_cache_clean_invalidate_all
.type aarch64_cache_clean_invalidate_all, %function
aarch64_cache_clean_invalidate_all:
	dsb sy
	mrs x0, clidr_el1
	/* LoC (bits 26:24) as a level number times two, the same as the level in CSSELR_EL1 (bits 3:1) */
	and x3, x0, #0x7000000
	lsr x3, x3, #23
	cbz x3, cache_all_done
	mov x10, #0
cache_level_loop:
	/* the cache type of this level (3 bits at 3 * level): 0 none, 1 instruction only, 2 or more has data */
	add x2, x10, x10, lsr #1
	lsr x1, x0, x2
	and x1, x1, #7
	cmp x1, #2
	b.lt cache_level_next
	msr csselr_el1, x10
	isb
	mrs x1, ccsidr_el1
	/* log2 of the line size in bytes, the highest way and set numbers, and where a way number goes in the operand */
	and x2, x1, #7
	add x2, x2, #4
	mov x4, #0x3ff
	and x4, x4, x1, lsr #3
	clz w5, w4
	mov x7, #0x7fff
	and x7, x7, x1, lsr #13
cache_set_loop:
	mov x9, x4
cache_way_loop:
	lsl x6, x9, x5
	orr x11, x10, x6
	lsl x6, x7, x2
	orr x11, x11, x6
	dc cisw, x11
	subs x9, x9, #1
	b.ge cache_way_loop
	subs x7, x7, #1
	b.ge cache_set_loop
cache_level_next:
	add x10, x10, #2
	cmp x3, x10
	b.gt cache_level_loop
cache_all_done:
	msr csselr_el1, xzr
	dsb sy
	isb
	ret
.size aarch64_cache_clean_invalidate_all, .-aarch64_cache_clean_invalidate_all
