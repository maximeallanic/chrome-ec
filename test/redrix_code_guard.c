/* Copyright 2026 The ChromiumOS Authors
 * Use of this source code is governed by a BSD-style license that can be
 * found in the LICENSE file.
 *
 * Test the Redrix code RAM guard (board/redrix/code_guard.h): every single
 * bit flip of a block is found, with its word, bit and direction.
 */

#include "../board/redrix/code_guard.h"
#include "test_util.h"
#include "util.h"

static uint32_t block[CODE_GUARD_BLOCK_WORDS];

static void fill(unsigned int n)
{
	uint32_t x = 0x1d0ab5eedu;
	unsigned int i;

	for (i = 0; i < n; i++) {
		x = x * 1664525u + 1013904223u;
		block[i] = x;
	}
}

static int test_every_single_bit_is_located(void)
{
	static const unsigned int sizes[] = { CODE_GUARD_BLOCK_WORDS, 77, 1,
					      2 };
	unsigned int s, w, b;

	for (s = 0; s < ARRAY_SIZE(sizes); s++) {
		unsigned int n = sizes[s];
		struct code_guard_sig was, now;

		fill(n);
		code_guard_sign(block, n, &was);
		for (w = 0; w < n; w++) {
			for (b = 0; b < 32; b++) {
				unsigned int gw = 0xffff, gb = 0xffff;
				bool set = false;
				bool was_set = block[w] >> b & 1;

				block[w] ^= BIT(b);
				code_guard_sign(block, n, &now);
				TEST_ASSERT(!code_guard_same(&was, &now));
				TEST_ASSERT(code_guard_locate(&was, &now, n,
							      &gw, &gb, &set));
				TEST_EQ(gw, w, "%u");
				TEST_EQ(gb, b, "%u");
				TEST_EQ(set, !was_set, "%d");
				block[w] ^= BIT(b);
			}
		}
	}
	return EC_SUCCESS;
}

static int test_the_observed_flip(void)
{
	/* Word at 0x1009d0a8 of the lid fade image: ldr.w + ldrb.w. */
	struct code_guard_sig was, now;
	unsigned int w = 0, b = 0;
	bool set = false;

	fill(CODE_GUARD_BLOCK_WORDS);
	block[10] = 0x4303f893u;
	code_guard_sign(block, CODE_GUARD_BLOCK_WORDS, &was);
	block[10] |= BIT(26);
	code_guard_sign(block, CODE_GUARD_BLOCK_WORDS, &now);
	TEST_ASSERT(code_guard_locate(&was, &now, CODE_GUARD_BLOCK_WORDS, &w,
				      &b, &set));
	TEST_EQ(w, 10u, "%u");
	TEST_EQ(b, 26u, "%u");
	TEST_ASSERT(set);
	return EC_SUCCESS;
}

static int test_no_change_and_larger_corruptions(void)
{
	struct code_guard_sig was, now;
	unsigned int w = 0, b = 0;
	bool set = false;

	fill(CODE_GUARD_BLOCK_WORDS);
	code_guard_sign(block, CODE_GUARD_BLOCK_WORDS, &was);
	code_guard_sign(block, CODE_GUARD_BLOCK_WORDS, &now);
	TEST_ASSERT(code_guard_same(&was, &now));
	TEST_ASSERT(!code_guard_locate(&was, &now, CODE_GUARD_BLOCK_WORDS, &w,
				       &b, &set));

	/* Two bits of two words. */
	block[3] ^= BIT(5);
	block[200] ^= BIT(5);
	code_guard_sign(block, CODE_GUARD_BLOCK_WORDS, &now);
	TEST_ASSERT(!code_guard_same(&was, &now));
	TEST_ASSERT(!code_guard_locate(&was, &now, CODE_GUARD_BLOCK_WORDS, &w,
				       &b, &set));

	/* A word rewritten. */
	block[3] ^= BIT(5);
	block[200] ^= BIT(5);
	block[7] = 0;
	code_guard_sign(block, CODE_GUARD_BLOCK_WORDS, &was);
	block[7] = 0x300u;
	code_guard_sign(block, CODE_GUARD_BLOCK_WORDS, &now);
	TEST_ASSERT(!code_guard_locate(&was, &now, CODE_GUARD_BLOCK_WORDS, &w,
				       &b, &set));
	return EC_SUCCESS;
}

void run_test(int argc, const char **argv)
{
	RUN_TEST(test_every_single_bit_is_located);
	RUN_TEST(test_the_observed_flip);
	RUN_TEST(test_no_change_and_larger_corruptions);
	test_print_result();
}
