/* Copyright 2026 The ChromiumOS Authors
 * Use of this source code is governed by a BSD-style license that can be
 * found in the LICENSE file.
 *
 * Test the Redrix lid fade rules (board/redrix/lid_fade.h).
 */

#include "../board/redrix/lid_fade.h"
#include "test_util.h"
#include "util.h"

#define MS 1000ULL

static int test_factor_bounds(void)
{
	TEST_EQ(lid_fade_factor(LID_FADE_FULL_DEG), LID_FADE_FACTOR_MAX, "%d");
	TEST_EQ(lid_fade_factor(90), LID_FADE_FACTOR_MAX, "%d");
	TEST_EQ(lid_fade_factor(180), LID_FADE_FACTOR_MAX, "%d");
	TEST_EQ(lid_fade_factor(LID_FADE_ZERO_DEG), 0, "%d");
	TEST_EQ(lid_fade_factor(0), 0, "%d");
	return EC_SUCCESS;
}

static int test_factor_linear(void)
{
	int a, prev = -1;

	for (a = 0; a <= 90; a++) {
		int f = lid_fade_factor(a);

		TEST_ASSERT(f >= prev);
		TEST_ASSERT(f >= 0 && f <= LID_FADE_FACTOR_MAX);
		prev = f;
	}
	TEST_NEAR(lid_fade_factor((LID_FADE_ZERO_DEG + LID_FADE_FULL_DEG) / 2),
		  500, 30, "%d");
	return EC_SUCCESS;
}

/* Unreliable, tablet or tent: no dimming. */
static int test_factor_unreliable(void)
{
	TEST_EQ(lid_fade_factor(LID_ANGLE_UNRELIABLE), LID_FADE_FACTOR_MAX,
		"%d");
	TEST_EQ(lid_fade_factor(200), LID_FADE_FACTOR_MAX, "%d");
	TEST_EQ(lid_fade_factor(355), LID_FADE_FACTOR_MAX, "%d");
	TEST_EQ(lid_fade_factor(-1), LID_FADE_FACTOR_MAX, "%d");
	return EC_SUCCESS;
}

static int test_level_scale(void)
{
	TEST_EQ(lid_fade_level(800, 500), 400, "%d");
	TEST_EQ(lid_fade_level(800, 0), 0, "%d");
	TEST_EQ(lid_fade_level(800, LID_FADE_FACTOR_MAX), 800, "%d");
	TEST_EQ(lid_fade_level(LED_POLICY_LEVEL_MAX, LID_FADE_FACTOR_MAX),
		LED_POLICY_LEVEL_MAX, "%d");
	return EC_SUCCESS;
}

static int test_window(void)
{
	struct lid_fade_window w = { 0 };

	/* Nothing opened it. */
	TEST_ASSERT(!lid_fade_window_step(&w, LID_FADE_EV_TICK, 5 * MS));
	TEST_ASSERT(lid_fade_window_step(&w, LID_FADE_EV_LID_OPEN_S3, 0));
	TEST_ASSERT(lid_fade_window_step(&w, LID_FADE_EV_TICK, 2999 * MS));
	TEST_ASSERT(!lid_fade_window_step(&w, LID_FADE_EV_TICK, 3000 * MS));

	TEST_ASSERT(lid_fade_window_step(&w, LID_FADE_EV_LID_OPEN_S3, 10 * MS));
	TEST_ASSERT(!lid_fade_window_step(&w, LID_FADE_EV_LID_CLOSE, 20 * MS));

	TEST_ASSERT(lid_fade_window_step(&w, LID_FADE_EV_LID_OPEN_S3, 30 * MS));
	TEST_ASSERT(!lid_fade_window_step(&w, LID_FADE_EV_RESUME, 40 * MS));
	/* Closed for good: a later tick does not reopen it. */
	TEST_ASSERT(!lid_fade_window_step(&w, LID_FADE_EV_TICK, 50 * MS));
	return EC_SUCCESS;
}

static int test_rate_hysteresis(void)
{
	TEST_ASSERT(lid_fade_fast(false, 59, true, true, false));
	TEST_ASSERT(lid_fade_fast(true, 62, true, true, false));
	TEST_ASSERT(!lid_fade_fast(true, 66, true, true, false));
	TEST_ASSERT(!lid_fade_fast(false, 62, true, true, false));
	TEST_ASSERT(lid_fade_fast(true, LID_ANGLE_UNRELIABLE, true, true, false));
	TEST_ASSERT(!lid_fade_fast(false, LID_ANGLE_UNRELIABLE, true, true, false));
	TEST_ASSERT(!lid_fade_fast(false, 200, true, true, false));
	TEST_ASSERT(lid_fade_fast(false, 120, true, true, true));
	/* Lid closed: the angle is small but nothing is lit. */
	TEST_ASSERT(!lid_fade_fast(true, 0, false, true, false));
	TEST_ASSERT(!lid_fade_fast(false, 10, false, true, false));
	/* AP asleep with the lid open below 60: slow, unless in the window. */
	TEST_ASSERT(!lid_fade_fast(true, 30, true, false, false));
	TEST_ASSERT(lid_fade_fast(false, 30, true, false, true));
	return EC_SUCCESS;
}

/* An unreliable angle keeps the last factor, then goes back to full. */
static int test_unreliable_hold(void)
{
	struct lid_fade_tracker t = LID_FADE_TRACKER_INIT;
	bool fade;
	int at30 = lid_fade_factor(30);

	TEST_EQ(lid_fade_track(&t, 30, 0, &fade), at30, "%d");
	TEST_ASSERT(!fade);
	TEST_EQ(lid_fade_track(&t, LID_ANGLE_UNRELIABLE, 500 * MS, &fade),
		at30, "%d");
	TEST_ASSERT(!fade);
	TEST_EQ(lid_fade_track(&t, LID_ANGLE_UNRELIABLE, 1499 * MS, &fade),
		at30, "%d");
	TEST_EQ(lid_fade_track(&t, LID_ANGLE_UNRELIABLE, 1500 * MS, &fade),
		LID_FADE_FACTOR_MAX, "%d");
	TEST_ASSERT(fade);
	/* Already full: no new fade. */
	TEST_EQ(lid_fade_track(&t, LID_ANGLE_UNRELIABLE, 1600 * MS, &fade),
		LID_FADE_FACTOR_MAX, "%d");
	TEST_ASSERT(!fade);
	/* A reliable angle again: followed at once, and the hold restarts. */
	TEST_EQ(lid_fade_track(&t, 30, 1700 * MS, &fade), at30, "%d");
	TEST_ASSERT(!fade);
	TEST_EQ(lid_fade_track(&t, LID_ANGLE_UNRELIABLE, 1800 * MS, &fade),
		at30, "%d");
	return EC_SUCCESS;
}

void run_test(int argc, const char **argv)
{
	RUN_TEST(test_factor_bounds);
	RUN_TEST(test_factor_linear);
	RUN_TEST(test_factor_unreliable);
	RUN_TEST(test_level_scale);
	RUN_TEST(test_window);
	RUN_TEST(test_rate_hysteresis);
	RUN_TEST(test_unreliable_hold);
	test_print_result();
}
