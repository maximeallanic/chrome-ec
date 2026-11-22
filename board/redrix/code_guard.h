/* Copyright 2026 The ChromiumOS Authors
 * Use of this source code is governed by a BSD-style license that can be
 * found in the LICENSE file.
 *
 * Code RAM guard of Redrix, without any EC dependency so that it can be
 * tested on the host (test/redrix_code_guard.c).
 *
 * Why: three different RW builds (2026-11-15 audit-fixes, lid-fade 27888,
 * slim 27896) were each broken by the same change, bit 2 of the byte at
 * 0x1009d0ab (offset 0x1d0ab of the RW image) going from 0 to 1 in code RAM,
 * which turns a hot instruction of the host command path into a coprocessor
 * instruction (NOCP) or a longer register list (stack imbalance, pc = 0). The
 * guard tells when it happens again and which bit changed, without keeping a
 * copy of the code: each block of CODE_GUARD_BLOCK_WORDS words keeps three
 * sums, from which one flipped bit is located:
 *   sum  = sum of the words (mod 2^32)            -> +/- 2^bit
 *   xor  = xor of the words                       -> 2^bit
 *   wsum = sum of (index + 1) * word (mod 2^64)   -> (index + 1) * (+/- 2^bit)
 */

#ifndef __CROS_EC_REDRIX_CODE_GUARD_H
#define __CROS_EC_REDRIX_CODE_GUARD_H

#include <stdbool.h>
#include <stdint.h>

#define CODE_GUARD_BLOCK_WORDS 256

/*
 * The defective cell of the code RAM: bit 26 of the word at this address
 * (byte 0x1009d0ab bit 2) is seen going 0 -> 1 on every image. Since the
 * ec-badcell image nothing the EC uses is stored there (CONFIG_CODE_RAM_HOLE,
 * board.h), so a flip is expected and harmless, and still reported: it is the
 * way to confirm the hardware hypothesis.
 */
#define CODE_GUARD_KNOWN_BAD_ADDR 0x1009d0a8u
#define CODE_GUARD_KNOWN_BAD_BIT 26u

static inline bool code_guard_is_known_bad(uint32_t addr, unsigned int bit)
{
	return addr == CODE_GUARD_KNOWN_BAD_ADDR &&
	       bit == CODE_GUARD_KNOWN_BAD_BIT;
}

struct code_guard_sig {
	uint32_t sum;
	uint32_t xor;
	uint64_t wsum;
};

static inline void code_guard_sign(const uint32_t *w, unsigned int n,
				   struct code_guard_sig *s)
{
	unsigned int i;

	s->sum = 0;
	s->xor = 0;
	s->wsum = 0;
	for (i = 0; i < n; i++) {
		s->sum += w[i];
		s->xor ^= w[i];
		s->wsum += (uint64_t)(i + 1) * w[i];
	}
}

static inline bool code_guard_same(const struct code_guard_sig *a,
				   const struct code_guard_sig *b)
{
	return a->sum == b->sum && a->xor == b->xor && a->wsum == b->wsum;
}

/*
 * What changed between two signatures of a block of n words. True when it is
 * one bit of one word: *word is its index, *bit its position and *set is true
 * for 0 -> 1. False (outputs untouched) for anything else, which is a larger
 * corruption.
 */
static inline bool code_guard_locate(const struct code_guard_sig *was,
				     const struct code_guard_sig *now,
				     unsigned int n, unsigned int *word,
				     unsigned int *bit, bool *set)
{
	uint32_t dx = was->xor ^ now->xor;
	uint32_t ds = now->sum - was->sum;
	uint64_t dw = now->wsum - was->wsum;
	int64_t delta, idx;
	unsigned int b, set_try;

	if (!dx || (dx & (dx - 1)))
		return false;
	for (b = 0; !(dx >> b & 1); b++)
		;
	/*
	 * 0 -> 1 adds 2^bit, 1 -> 0 subtracts it; for bit 31 both give the same
	 * sum, so the weighted sum has to agree with one of them.
	 */
	for (set_try = 0; set_try < 2; set_try++) {
		delta = set_try ? -(int64_t)dx : (int64_t)dx;
		if (ds != (uint32_t)delta)
			continue;
		if ((int64_t)dw % delta)
			continue;
		idx = (int64_t)dw / delta;
		if (idx >= 1 && idx <= (int64_t)n)
			goto found;
	}
	return false;
found:
	*word = (unsigned int)(idx - 1);
	*bit = b;
	*set = delta > 0;
	return true;
}

#endif /* __CROS_EC_REDRIX_CODE_GUARD_H */
