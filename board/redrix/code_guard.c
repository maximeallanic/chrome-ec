/* Copyright 2026 The ChromiumOS Authors
 * Use of this source code is governed by a BSD-style license that can be
 * found in the LICENSE file.
 *
 * Code RAM guard of Redrix (rules and reason in code_guard.h): signs the RW
 * image in code RAM once the EC is up, then checks a few blocks every second
 * (HOOK_SECOND: no wake-up of its own). A change is printed on the console
 * and kept in the EC journal (EC_JOURNAL_CODE_FLIP), with the word before and
 * after, and is not repaired: the point is to learn when and where it
 * happens, not to hide it.
 */

#include "code_guard.h"
#include "common.h"
#include "console.h"
#include "ec_journal.h"
#include "hooks.h"
#include "system.h"
#include "timer.h"
#include "util.h"

#define CPRINTS_GUARD(format, args...) cprints(CC_SYSTEM, "CodeGuard " format, ##args)

#define GUARD_BLOCK_BYTES (CODE_GUARD_BLOCK_WORDS * sizeof(uint32_t))
/* The RW image is at most CONFIG_RW_SIZE long. */
#define GUARD_MAX_BLOCKS (CONFIG_RW_SIZE / GUARD_BLOCK_BYTES)
#define GUARD_BLOCKS_PER_SECOND 8

extern const void *__image_size;

static struct code_guard_sig sigs[GUARD_MAX_BLOCKS];
static unsigned int blocks;
static unsigned int next_block;
static uint32_t flips;

static const uint32_t *block_ptr(unsigned int i)
{
	return (const uint32_t *)(CONFIG_PROGRAM_MEMORY_BASE +
				  i * GUARD_BLOCK_BYTES);
}

static unsigned int block_words(unsigned int i)
{
	uint32_t size = (uint32_t)(uintptr_t)&__image_size;
	uint32_t left = size - i * GUARD_BLOCK_BYTES;

	return MIN(left, GUARD_BLOCK_BYTES) / sizeof(uint32_t);
}

#ifdef CONFIG_CODE_RAM_HOLE
extern const uint32_t __code_ram_hole_start[];
extern const uint32_t __code_ram_hole_end[];

/* The words of the hole must still hold the filler the linker put there. */
static unsigned int hole_damaged_words(void)
{
	const uint32_t *w;
	unsigned int n = 0;

	for (w = __code_ram_hole_start; w < __code_ram_hole_end; w++)
		if (*w != CONFIG_CODE_RAM_HOLE_FILL)
			n++;
	return n;
}
#endif

static void code_guard_init(void)
{
	uint32_t size = (uint32_t)(uintptr_t)&__image_size;
	unsigned int i;

	blocks = MIN(DIV_ROUND_UP(size, GUARD_BLOCK_BYTES), GUARD_MAX_BLOCKS);
	for (i = 0; i < blocks; i++)
		code_guard_sign(block_ptr(i), block_words(i), &sigs[i]);
	CPRINTS_GUARD("%u blocks signed", blocks);
#ifdef CONFIG_CODE_RAM_HOLE
	CPRINTS_GUARD("hole %08x-%08x holds the known bad cell %08x, %u words not the filler",
		      (uint32_t)(uintptr_t)__code_ram_hole_start,
		      (uint32_t)(uintptr_t)__code_ram_hole_end,
		      CODE_GUARD_KNOWN_BAD_ADDR, hole_damaged_words());
#endif
}
DECLARE_HOOK(HOOK_INIT, code_guard_init, HOOK_PRIO_LAST);

static void report(unsigned int i, const struct code_guard_sig *now)
{
	unsigned int word, bit;
	bool set;
	bool one = code_guard_locate(&sigs[i], now, block_words(i), &word,
				     &bit, &set);
	uint32_t addr = (uint32_t)(uintptr_t)block_ptr(i) +
			(one ? word * sizeof(uint32_t) : 0);
	uint32_t after = one ? *(const uint32_t *)(uintptr_t)addr : 0;
	uint32_t before = one ? (set ? after & ~BIT(bit) : after | BIT(bit)) :
				0;
	uint32_t p[EC_JOURNAL_ENTRY_WORDS - 1] = { 0 };

	flips++;
	if (one)
		CPRINTS_GUARD("FLIP at %08x bit %u %s: %08x -> %08x%s", addr,
			      bit, set ? "0->1" : "1->0", before, after,
			      code_guard_is_known_bad(addr, bit) ?
				      " (the known bad cell)" :
				      "");
	else
		CPRINTS_GUARD("block %08x changed, not one bit", addr);
	p[0] = (uint32_t)(get_time().val / MSEC);
	p[1] = addr;
	p[2] = before;
	p[3] = after;
	p[4] = one ? (bit | (set ? BIT(8) : 0) | BIT(9)) : 0;
	p[5] = flips;
	ec_journal_note(EC_JOURNAL_CODE_FLIP, 0, p);
}

static void code_guard_scan(void)
{
	unsigned int n;

	for (n = 0; n < GUARD_BLOCKS_PER_SECOND && blocks; n++) {
		struct code_guard_sig now;

		code_guard_sign(block_ptr(next_block), block_words(next_block),
				&now);
		if (!code_guard_same(&sigs[next_block], &now)) {
			report(next_block, &now);
			sigs[next_block] = now;
		}
		next_block = (next_block + 1) % blocks;
	}
}
DECLARE_HOOK(HOOK_SECOND, code_guard_scan, HOOK_PRIO_LAST);
