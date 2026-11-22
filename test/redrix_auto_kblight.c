/* Copyright 2026 The ChromiumOS Authors
 * Use of this source code is governed by a BSD-style license that can be
 * found in the LICENSE file.
 *
 * Test the Redrix automatic backlight policy (board/redrix/auto_kblight_policy.h).
 */

#include "../board/redrix/auto_kblight_policy.h"
#include "test_util.h"
#include "util.h"

/* The tiers of the Adaptive Brightness extension (docs/35-luminosite-auto.md), keyboard on in the first two. */
static const struct auto_kblight_tier tiers[AUTO_KBLIGHT_TIERS] = {
	{ 0, 20, 15, 1 },     { 5, 200, 25, 1 },     { 50, 650, 50, 0 },
	{ 350, 2000, 75, 0 }, { 1000, 10000, 100, 0 },
};

static int test_level_rule_matches_the_old_behaviour(void)
{
	/* The two points of the old fixed behaviour. */
	TEST_EQ(auto_kblight_level(15, 0), 60, "%d");
	TEST_EQ(auto_kblight_level(25, 0), 30, "%d");
	/* Bounds: 100 % for a screen at 1.5 % and under, off from 35 %. */
	TEST_EQ(auto_kblight_level(0, 0), 100, "%d");
	TEST_EQ(auto_kblight_level(1, 0), 100, "%d");
	TEST_EQ(auto_kblight_level(35, 0), 0, "%d");
	TEST_EQ(auto_kblight_level(100, 0), 0, "%d");
	return EC_SUCCESS;
}

static int test_level_is_non_increasing_and_in_steps(void)
{
	int s, prev = 100;

	for (s = 0; s <= 100; s++) {
		int l = auto_kblight_level(s, 0);

		TEST_ASSERT(l <= prev);
		TEST_EQ(l % AUTO_KBLIGHT_STEP_PCT, 0, "%d");
		prev = l;
	}
	return EC_SUCCESS;
}

static int test_offset_is_added_after_the_bound(void)
{
	/* +20 % is 20 % more than the line gives, even where the line gives nothing. */
	TEST_EQ(auto_kblight_level(50, 20), 20, "%d");
	TEST_EQ(auto_kblight_level(15, 20), 80, "%d");
	TEST_EQ(auto_kblight_level(15, 50), 100, "%d");
	TEST_EQ(auto_kblight_level(15, -20), 40, "%d");
	TEST_EQ(auto_kblight_level(15, -50), 10, "%d");
	TEST_EQ(auto_kblight_level(25, -50), 0, "%d");
	return EC_SUCCESS;
}

static int test_rounding_under_half_a_step_is_off(void)
{
	TEST_EQ(auto_kblight_level(100, 2), 0, "%d");
	TEST_EQ(auto_kblight_level(100, 3), 5, "%d");
	return EC_SUCCESS;
}

static int test_tier_hysteresis(void)
{
	int t = 0;

	TEST_EQ(auto_kblight_tier_find(tiers, 5, -1, 0), 0, "%d");
	/* 5..20 is in both tiers 0 and 1: the tier is kept. */
	TEST_EQ(auto_kblight_tier_find(tiers, 5, 0, 10), 0, "%d");
	TEST_EQ(auto_kblight_tier_find(tiers, 5, 1, 10), 1, "%d");
	/* Leaving the range of the tier moves to the first that holds the light. */
	TEST_EQ(auto_kblight_tier_find(tiers, 5, 0, 21), 1, "%d");
	TEST_EQ(auto_kblight_tier_find(tiers, 5, 1, 4), 0, "%d");
	TEST_EQ(auto_kblight_tier_find(tiers, 5, 1, 201), 2, "%d");
	/* A flicker around a limit does not flap. */
	t = auto_kblight_tier_find(tiers, 5, 1, 201);
	TEST_EQ(auto_kblight_tier_find(tiers, 5, t, 199), 2, "%d");
	TEST_EQ(auto_kblight_tier_find(tiers, 5, t, 60), 2, "%d");
	TEST_EQ(auto_kblight_tier_find(tiers, 5, t, 49), 1, "%d");
	return EC_SUCCESS;
}

static int test_tier_between_ranges_and_out_of_range(void)
{
	static const struct auto_kblight_tier gap[2] = {
		{ 0, 10, 10, 1 },
		{ 100, 200, 50, 0 },
	};

	/* In the gap: the closest range. */
	TEST_EQ(auto_kblight_tier_find(gap, 2, 0, 40), 0, "%d");
	TEST_EQ(auto_kblight_tier_find(gap, 2, 0, 60), 1, "%d");
	TEST_EQ(auto_kblight_tier_find(gap, 2, 1, 5000), 1, "%d");
	return EC_SUCCESS;
}

static int test_target(void)
{
	const struct auto_kblight_tier *dark = &tiers[0];
	const struct auto_kblight_tier *bright = &tiers[2];

	/* Screen not told: the tier's own, 15 % gives 60. */
	TEST_EQ(auto_kblight_target(dark, AUTO_KBLIGHT_SCREEN_UNKNOWN, 0, 0, 10), 60, "%d");
	/* Told: the screen the session shows. */
	TEST_EQ(auto_kblight_target(dark, 25, 0, 0, 10), 30, "%d");
	/* Tier without keyboard: off whatever the screen. */
	TEST_EQ(auto_kblight_target(bright, 0, 50, 0, 10), 0, "%d");
	/* Idle: off after idle_s, on again at the first key (since = 0). */
	TEST_EQ(auto_kblight_target(dark, 15, 0, 9999, 10), 60, "%d");
	TEST_EQ(auto_kblight_target(dark, 15, 0, 10000, 10), 0, "%d");
	TEST_EQ(auto_kblight_target(dark, 15, 0, 0, 10), 60, "%d");
	/* idle_s of 0: never idle. */
	TEST_EQ(auto_kblight_target(dark, 15, 0, 100000000, 0), 60, "%d");
	return EC_SUCCESS;
}

void run_test(int argc, const char **argv)
{
	RUN_TEST(test_level_rule_matches_the_old_behaviour);
	RUN_TEST(test_level_is_non_increasing_and_in_steps);
	RUN_TEST(test_offset_is_added_after_the_bound);
	RUN_TEST(test_rounding_under_half_a_step_is_off);
	RUN_TEST(test_tier_hysteresis);
	RUN_TEST(test_tier_between_ranges_and_out_of_range);
	RUN_TEST(test_target);
	test_print_result();
}
