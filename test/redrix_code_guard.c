/* Copyright 2026 The ChromiumOS Authors
 * Use of this source code is governed by a BSD-style license that can be
 * found in the LICENSE file.
 *
 * Test the Redrix code RAM guard (board/redrix/code_guard.h): every single
 * bit flip of a block is found, with its word, bit and direction.
 */

#include "../board/redrix/code_guard.h"
#include "../board/redrix/code_ram_trap.h"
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

static int test_the_known_bad_cell(void)
{
	/* Offset 0x1d0ab of the image, bit 2 of that byte: bit 26 of the word at 0x1009d0a8. */
	TEST_EQ(CODE_GUARD_KNOWN_BAD_ADDR - 0x10080000u + 3u, 0x1d0abu, "%x");
	TEST_ASSERT(code_guard_is_known_bad(0x1009d0a8u, 26));
	TEST_ASSERT(!code_guard_is_known_bad(0x1009d0a8u, 25));
	TEST_ASSERT(!code_guard_is_known_bad(0x1009d0acu, 26));
	TEST_ASSERT(!code_guard_is_known_bad(0x1009d0a4u, 26));
	/*
	 * The hole of board.h (offset 0x1d080, 80 bytes, filler 0xa000f7f0):
	 * the filler keeps the cell at 0, so that a 0 -> 1 flip stays visible,
	 * and the hole covers the 16-byte row of the cell and two rows on each
	 * side.
	 */
	TEST_ASSERT(!(0xa000f7f0u & BIT(CODE_GUARD_KNOWN_BAD_BIT)));
	TEST_ASSERT(0x1009d080u <= (CODE_GUARD_KNOWN_BAD_ADDR & ~15u) - 32u);
	TEST_ASSERT((CODE_GUARD_KNOWN_BAD_ADDR & ~15u) + 48u <= 0x1009d0d0u);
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

static int test_trap_covers_the_image(void)
{
	uint8_t srd = 0;
	uint32_t size;

	/* The 27899 image: 0x3d580 bytes, tail 0x5580 -> 6 subregions of 4 KiB. */
	TEST_ASSERT(code_trap_b_srd(0x3d580, &srd));
	TEST_EQ(srd, 0xc0, "%x");
	/* Every size up to 256 KiB: the enabled subregions reach the end. */
	for (size = 1; size <= 0x40000; size += 0x37) {
		TEST_ASSERT(code_trap_b_srd(size, &srd));
		if (size > CODE_TRAP_B_OFFSET) {
			unsigned int n = 0;

			while (!(srd >> n & 1) && n < 8)
				n++;
			TEST_ASSERT(CODE_TRAP_B_OFFSET + n * CODE_TRAP_B_SUB >=
				    size);
			TEST_ASSERT(n < 8 ||
				    CODE_TRAP_B_OFFSET + 8 * CODE_TRAP_B_SUB >=
					    size);
		} else {
			TEST_EQ(srd, 0xff, "%x");
		}
	}
	TEST_ASSERT(!code_trap_b_srd(0x38000 + 0x8001, &srd));
	return EC_SUCCESS;
}

void run_test(int argc, const char **argv)
{
	RUN_TEST(test_every_single_bit_is_located);
	RUN_TEST(test_the_observed_flip);
	RUN_TEST(test_the_known_bad_cell);
	RUN_TEST(test_no_change_and_larger_corruptions);
	RUN_TEST(test_trap_covers_the_image);
	test_print_result();
}
