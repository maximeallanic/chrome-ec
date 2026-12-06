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

#define NONE AUTO_KBLIGHT_LEVEL_NONE

/* The percent the line of the screen brightness gives. */
static int line_pct(int screen_pct)
{
	return auto_kblight_levels[auto_kblight_line_level(screen_pct)];
}

static int test_level_rule_matches_the_old_behaviour(void)
{
	/* The two points of the old fixed behaviour. */
	TEST_EQ(line_pct(15), 60, "%d");
	TEST_EQ(line_pct(25), 30, "%d");
	/* Bounds: 100 % for a screen at 1.5 % and under, off from 35 %. */
	TEST_EQ(line_pct(0), 100, "%d");
	TEST_EQ(line_pct(1), 100, "%d");
	TEST_EQ(line_pct(35), 0, "%d");
	TEST_EQ(line_pct(100), 0, "%d");
	return EC_SUCCESS;
}

static int test_level_is_non_increasing_and_one_of_the_levels(void)
{
	int s, i, prev = 100;

	for (s = 0; s <= 100; s++) {
		int l = line_pct(s);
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

static int test_choice_is_an_absolute_level_whatever_the_screen(void)
{
	const struct auto_kblight_tier *dark = &tiers[0];
	int screen, c;

	/* Notch c is level c for every screen brightness: 1 to 1, the table's percent. */
	for (screen = 0; screen <= 100; screen += 5)
		for (c = 0; c < AUTO_KBLIGHT_LEVELS; c++) {
			TEST_EQ(auto_kblight_shown_level(dark, screen, c), c, "%d");
			TEST_EQ(auto_kblight_target(dark, screen, c, 0, 10), auto_kblight_levels[c], "%d");
		}
	/* Bottom is off, top is 100 %, at a dark screen and at a bright one. */
	TEST_EQ(auto_kblight_target(dark, 16, 0, 0, 10), 0, "%d");
	TEST_EQ(auto_kblight_target(dark, 16, 20, 0, 10), 100, "%d");
	TEST_EQ(auto_kblight_target(dark, 60, 0, 0, 10), 0, "%d");
	TEST_EQ(auto_kblight_target(dark, 60, 20, 0, 10), 100, "%d");
	return EC_SUCCESS;
}

static int test_slider_starts_where_the_policy_is(void)
{
	const struct auto_kblight_tier *dark = &tiers[0];
	const struct auto_kblight_tier *bright = &tiers[2];

	/* No choice: the shown level is the line's, and its percent is the target. */
	TEST_EQ(auto_kblight_shown_level(dark, 15, NONE), 16, "%d");
	TEST_EQ(auto_kblight_levels[auto_kblight_shown_level(dark, 15, NONE)], 60, "%d");
	TEST_EQ(auto_kblight_shown_level(dark, 60, NONE), 0, "%d");
	TEST_EQ(auto_kblight_shown_level(dark, AUTO_KBLIGHT_SCREEN_UNKNOWN, NONE), 16, "%d");
	/* A tier that forbids the keyboard starts the slider at the bottom. */
	TEST_EQ(auto_kblight_shown_level(bright, 0, NONE), 0, "%d");
	/* Idle does not move the slider: it shows the level the key press brings back. */
	TEST_EQ(auto_kblight_shown_level(dark, 15, 9), 9, "%d");
	TEST_EQ(auto_kblight_target(dark, 15, NONE, 100000, 10), 0, "%d");
	TEST_EQ(auto_kblight_target(dark, 15, 9, 100000, 10), 0, "%d");
	TEST_EQ(auto_kblight_target(dark, 15, 9, 0, 10), 16, "%d");
	return EC_SUCCESS;
}

static int test_choice_lights_a_lit_room_and_outlives_the_room(void)
{
	const struct auto_kblight_tier *bright = &tiers[2];

	/* In a tier that forbids the keyboard, a choice still lights it (same whatever the ambient light). */
	TEST_EQ(auto_kblight_target(bright, 60, 20, 0, 10), 100, "%d");
	TEST_EQ(auto_kblight_target(bright, 60, 0, 0, 10), 0, "%d");
	TEST_EQ(auto_kblight_target(bright, 60, NONE, 0, 10), 0, "%d");
	/* The room flipping dark to lit or back does not end the choice (user, 2026-12-06), whatever the tiers. */
	TEST_EQ(auto_kblight_choice_after(AUTO_KBLIGHT_EV_ROOM, 7), 7, "%d");
	TEST_EQ(auto_kblight_choice_after(AUTO_KBLIGHT_EV_ROOM, NONE), NONE, "%d");
	/* Suspend, resume, the mode switched or sent again end it. */
	TEST_EQ(auto_kblight_choice_after(AUTO_KBLIGHT_EV_SUSPEND, 7), NONE, "%d");
	TEST_EQ(auto_kblight_choice_after(AUTO_KBLIGHT_EV_RESUME, 7), NONE, "%d");
	TEST_EQ(auto_kblight_choice_after(AUTO_KBLIGHT_EV_MODE, 7), NONE, "%d");
	/* Values that are no level are no choice. */
	TEST_ASSERT(auto_kblight_choice_set(0));
	TEST_ASSERT(auto_kblight_choice_set(AUTO_KBLIGHT_LEVELS - 1));
	TEST_ASSERT(!auto_kblight_choice_set(AUTO_KBLIGHT_LEVELS));
	TEST_ASSERT(!auto_kblight_choice_set(NONE));
	return EC_SUCCESS;
}

/* A choice made in one room is what the keyboard shows in every tier, before and after a flip. */
static int test_choice_survives_a_tier_flip(void)
{
	int ti, tj, choice;

	for (choice = 0; choice < AUTO_KBLIGHT_LEVELS; choice++) {
		int chosen = choice;

		for (ti = 0; ti < AUTO_KBLIGHT_TIERS; ti++) {
			for (tj = 0; tj < AUTO_KBLIGHT_TIERS; tj++) {
				if (tiers[ti].keyboard != tiers[tj].keyboard)
					chosen = auto_kblight_choice_after(AUTO_KBLIGHT_EV_ROOM, chosen);
				TEST_EQ(chosen, choice, "%d");
				TEST_EQ(auto_kblight_shown_level(&tiers[tj], 60, chosen), choice, "%d");
				TEST_EQ(auto_kblight_target(&tiers[tj], 60, chosen, 0, 10),
					auto_kblight_levels[choice], "%d");
			}
		}
		/* ... and suspend/resume ends it, in any room. */
		TEST_EQ(auto_kblight_choice_after(AUTO_KBLIGHT_EV_SUSPEND, chosen), NONE, "%d");
	}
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
	TEST_EQ(auto_kblight_target(dark, AUTO_KBLIGHT_SCREEN_UNKNOWN, NONE, 0, 10), 60, "%d");
	/* Told: the screen the session shows. */
	TEST_EQ(auto_kblight_target(dark, 25, NONE, 0, 10), 30, "%d");
	/* Tier without keyboard: off whatever the screen. */
	TEST_EQ(auto_kblight_target(bright, 0, NONE, 0, 10), 0, "%d");
	/* Idle: off after idle_s, on again at the first key (since = 0). */
	TEST_EQ(auto_kblight_target(dark, 15, NONE, 9999, 10), 60, "%d");
	TEST_EQ(auto_kblight_target(dark, 15, NONE, 10000, 10), 0, "%d");
	TEST_EQ(auto_kblight_target(dark, 15, NONE, 0, 10), 60, "%d");
	/* idle_s of 0: never idle. */
	TEST_EQ(auto_kblight_target(dark, 15, NONE, 100000000, 0), 60, "%d");
	return EC_SUCCESS;
}

static int test_motion_relights_only_from_idle_off_in_a_dark_tier(void)
{
	const struct auto_kblight_tier *dark = &tiers[0];
	const struct auto_kblight_tier *bright = &tiers[2];

	/* Lit (a key a moment ago): a move changes nothing. */
	TEST_ASSERT(!auto_kblight_motion_relights(dark, NONE, 9999, 10));
	/* Off because of the idle delay, in a dark tier: a move lights it. */
	TEST_ASSERT(auto_kblight_motion_relights(dark, NONE, 10000, 10));
	TEST_ASSERT(auto_kblight_motion_relights(dark, NONE, 3600000, 10));
	/* A tier without keyboard: the policy keeps it off, whatever moves. */
	TEST_ASSERT(!auto_kblight_motion_relights(bright, NONE, 10000, 10));
	/* idle_s of 0: never off for idleness, nothing to relight. */
	TEST_ASSERT(!auto_kblight_motion_relights(dark, NONE, 100000000, 0));
	return EC_SUCCESS;
}

static int test_motion_relights_in_a_lit_room_when_the_user_chose(void)
{
	const struct auto_kblight_tier *bright = &tiers[2];

	TEST_ASSERT(auto_kblight_motion_relights(bright, 9, 10000, 10));
	TEST_ASSERT(!auto_kblight_motion_relights(bright, 9, 9999, 10));
	TEST_ASSERT(!auto_kblight_motion_relights(bright, NONE, 10000, 10));
	return EC_SUCCESS;
}

static int test_motion_relight_agrees_with_the_target(void)
{
	uint32_t since;
	int t;

	/* After a move (since = 0) the target is lit exactly where it relights. */
	for (t = 0; t < AUTO_KBLIGHT_TIERS; t++)
		for (since = 0; since <= 20000; since += 2500) {
			bool relights = auto_kblight_motion_relights(&tiers[t], NONE, since, 10);
			bool lit_after = auto_kblight_target(&tiers[t], 15, NONE, 0, 10) > 0;
			bool off_now = auto_kblight_target(&tiers[t], 15, NONE, since, 10) == 0;

			TEST_EQ(relights, off_now && lit_after, "%d");
		}
	return EC_SUCCESS;
}

static int test_nothing_lights_the_keyboard_in_tablet_mode(void)
{
	int ti, offset, since, light;

	/* Every tier, choice (-1: none), key age and screen: 0 folded back, unchanged otherwise. */
	for (ti = 0; ti < AUTO_KBLIGHT_TIERS; ti++)
		for (offset = -1; offset < AUTO_KBLIGHT_LEVELS; offset += 4)
			for (since = 0; since <= 20000; since += 5000)
				for (light = 0; light <= 100; light += 5) {
					int t = auto_kblight_target(&tiers[ti], light, offset < 0 ? NONE : offset, since, 10);

					TEST_EQ(auto_kblight_target_in_posture(t, true), 0, "%d");
					TEST_EQ(auto_kblight_target_in_posture(t, false), t, "%d");
				}
	/* A lit target the first key would give: still off folded back. */
	TEST_EQ(auto_kblight_target_in_posture(auto_kblight_target(&tiers[0], 15, NONE, 0, 10), true), 0, "%d");
	TEST_EQ(auto_kblight_target_in_posture(auto_kblight_target(&tiers[0], 15, NONE, 0, 10), false), 60, "%d");
	return EC_SUCCESS;
}

void run_test(int argc, const char **argv)
{
	RUN_TEST(test_motion_relights_only_from_idle_off_in_a_dark_tier);
	RUN_TEST(test_motion_relight_agrees_with_the_target);
	RUN_TEST(test_motion_relights_in_a_lit_room_when_the_user_chose);
	RUN_TEST(test_level_rule_matches_the_old_behaviour);
	RUN_TEST(test_level_is_non_increasing_and_one_of_the_levels);
	RUN_TEST(test_levels_are_strictly_increasing);
	RUN_TEST(test_choice_is_an_absolute_level_whatever_the_screen);
	RUN_TEST(test_slider_starts_where_the_policy_is);
	RUN_TEST(test_choice_lights_a_lit_room_and_outlives_the_room);
	RUN_TEST(test_tier_hysteresis);
	RUN_TEST(test_tier_between_ranges_and_out_of_range);
	RUN_TEST(test_target);
	RUN_TEST(test_nothing_lights_the_keyboard_in_tablet_mode);
	test_print_result();
}
