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

static int test_level_is_non_increasing_and_one_of_the_levels(void)
{
	int s, i, prev = 100;

	for (s = 0; s <= 100; s++) {
		int l = auto_kblight_level(s, 0);
		int found = 0;

		TEST_ASSERT(l <= prev);
		for (i = 0; i < AUTO_KBLIGHT_LEVELS; i++)
			found |= l == auto_kblight_levels[i];
		TEST_ASSERT(found);
		prev = l;
	}
	return EC_SUCCESS;
}

static int test_levels_are_strictly_increasing(void)
{
	int i;

	TEST_EQ(auto_kblight_levels[0], 0, "%d");
	TEST_EQ(auto_kblight_levels[AUTO_KBLIGHT_LEVELS - 1], 100, "%d");
	for (i = 1; i < AUTO_KBLIGHT_LEVELS; i++)
		TEST_ASSERT(auto_kblight_levels[i] > auto_kblight_levels[i - 1]);
	return EC_SUCCESS;
}

static int test_offset_counts_in_levels(void)
{
	/* 5 points of offset is one level, up or down, whatever the base. */
	TEST_EQ(auto_kblight_level(15, 5), 69, "%d");
	TEST_EQ(auto_kblight_level(15, -5), 51, "%d");
	TEST_EQ(auto_kblight_level(15, 50), 100, "%d");
	TEST_EQ(auto_kblight_level(15, -20), 30, "%d");
	/* Where the line gives nothing the offset still lights the dim levels, one by one. */
	TEST_EQ(auto_kblight_level(50, 5), 1, "%d");
	TEST_EQ(auto_kblight_level(50, 10), 2, "%d");
	TEST_EQ(auto_kblight_level(50, 20), 4, "%d");
	TEST_EQ(auto_kblight_level(50, -50), 0, "%d");
	TEST_EQ(auto_kblight_level(25, -50), 2, "%d");
	return EC_SUCCESS;
}

static int test_offset_rounds_to_the_nearest_level(void)
{
	TEST_EQ(auto_kblight_level(100, 2), 0, "%d");
	TEST_EQ(auto_kblight_level(100, 3), 1, "%d");
	TEST_EQ(auto_kblight_level(35, -2), 0, "%d");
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

static int test_motion_relights_only_from_idle_off_in_a_dark_tier(void)
{
	const struct auto_kblight_tier *dark = &tiers[0];
	const struct auto_kblight_tier *bright = &tiers[2];

	/* Lit (a key a moment ago): a move changes nothing. */
	TEST_ASSERT(!auto_kblight_motion_relights(dark, 9999, 10));
	/* Off because of the idle delay, in a dark tier: a move lights it. */
	TEST_ASSERT(auto_kblight_motion_relights(dark, 10000, 10));
	TEST_ASSERT(auto_kblight_motion_relights(dark, 3600000, 10));
	/* A tier without keyboard: the policy keeps it off, whatever moves. */
	TEST_ASSERT(!auto_kblight_motion_relights(bright, 10000, 10));
	/* idle_s of 0: never off for idleness, nothing to relight. */
	TEST_ASSERT(!auto_kblight_motion_relights(dark, 100000000, 0));
	return EC_SUCCESS;
}

static int test_motion_relight_agrees_with_the_target(void)
{
	uint32_t since;
	int t;

	/* After a move (since = 0) the target is lit exactly where it relights. */
	for (t = 0; t < AUTO_KBLIGHT_TIERS; t++)
		for (since = 0; since <= 20000; since += 2500) {
			bool relights = auto_kblight_motion_relights(&tiers[t], since, 10);
			bool lit_after = auto_kblight_target(&tiers[t], 15, 0, 0, 10) > 0;
			bool off_now = auto_kblight_target(&tiers[t], 15, 0, since, 10) == 0;

			TEST_EQ(relights, off_now && lit_after, "%d");
		}
	return EC_SUCCESS;
}

static int test_nothing_lights_the_keyboard_in_tablet_mode(void)
{
	int ti, offset, since, light;

	/* Every tier, offset, key age and screen: 0 folded back, unchanged otherwise. */
	for (ti = 0; ti < AUTO_KBLIGHT_TIERS; ti++)
		for (offset = -AUTO_KBLIGHT_OFFSET_MAX; offset <= AUTO_KBLIGHT_OFFSET_MAX; offset += 10)
			for (since = 0; since <= 20000; since += 5000)
				for (light = 0; light <= 100; light += 5) {
					int t = auto_kblight_target(&tiers[ti], light, offset, since, 10);

					TEST_EQ(auto_kblight_target_in_posture(t, true), 0, "%d");
					TEST_EQ(auto_kblight_target_in_posture(t, false), t, "%d");
				}
	/* A lit target the first key would give: still off folded back. */
	TEST_EQ(auto_kblight_target_in_posture(auto_kblight_target(&tiers[0], 15, 0, 0, 10), true), 0, "%d");
	TEST_EQ(auto_kblight_target_in_posture(auto_kblight_target(&tiers[0], 15, 0, 0, 10), false), 60, "%d");
	return EC_SUCCESS;
}

void run_test(int argc, const char **argv)
{
	RUN_TEST(test_motion_relights_only_from_idle_off_in_a_dark_tier);
	RUN_TEST(test_motion_relight_agrees_with_the_target);
	RUN_TEST(test_level_rule_matches_the_old_behaviour);
	RUN_TEST(test_level_is_non_increasing_and_one_of_the_levels);
	RUN_TEST(test_levels_are_strictly_increasing);
	RUN_TEST(test_offset_counts_in_levels);
	RUN_TEST(test_offset_rounds_to_the_nearest_level);
	RUN_TEST(test_tier_hysteresis);
	RUN_TEST(test_tier_between_ranges_and_out_of_range);
	RUN_TEST(test_target);
	RUN_TEST(test_nothing_lights_the_keyboard_in_tablet_mode);
	test_print_result();
}
