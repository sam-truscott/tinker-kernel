/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */

#ifndef AARCH64_CACHE_H_
#define AARCH64_CACHE_H_

/*
 * Writes back and invalidates the whole data and unified cache, by set and way. For before the data cache is first
 * used, when whatever the firmware left in it is unknown (and may be dirty, so it is cleaned, not just invalidated).
 * Only for a single core: by set and way is not coherent between cores.
 */
void aarch64_cache_clean_invalidate_all(void);

#endif /* AARCH64_CACHE_H_ */
