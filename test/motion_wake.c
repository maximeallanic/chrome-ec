/* Copyright 2026 The ChromiumOS Authors
 * Use of this source code is governed by a BSD-style license that can be
 * found in the LICENSE file.
 *
 * Test the motion wake detector (common/motion_wake.c, algorithm only).
 */

#include "accelgyro.h" /* config.h first: it #undefs the options below */

/* The algorithm has no EC dependency: test it as the board would configure it. */
#define CONFIG_MOTION_WAKE_QUIET_MG 50
#define CONFIG_MOTION_WAKE_STILL_MS 30000
#define CONFIG_MOTION_WAKE_SUM_MG 600
#define CONFIG_MOTION_WAKE_HIT_MG 80
#define CONFIG_MOTION_WAKE_HITS 4
#define CONFIG_MOTION_WAKE_MAX_ANGLE 180

#include "../common/motion_wake.c"
#include "test_util.h"

/* LSM6DSM base accelerometer: 4 g range, sampled at 12.5 Hz. */
#define RANGE_G 4
#define STEP_MS 80
#define ONE_G (MOTION_SCALING_FACTOR / RANGE_G)

static struct motion_wake_state st;
static uint32_t now;

static int counts_from_mg(int mg)
{
	return mg * ONE_G / 1000;
}

/* Feed one sample, gravity on Z plus an offset (mg) on each axis. */
static bool feed(int x_mg, int y_mg, int z_mg, bool lid_open)
{
	int xyz[3] = { counts_from_mg(x_mg), counts_from_mg(y_mg),
		       counts_from_mg(1000 + z_mg) };

	now += STEP_MS;
	return motion_wake_update(&st, xyz, RANGE_G, now, lid_open);
}

/* Quiet samples with a little noise (+-5 mg) for @ms milliseconds. */
static bool rest(uint32_t ms)
{
	uint32_t start = now;
	bool fired = false;
	int i = 0;

	while (now - start < ms) {
		int n = (i++ % 2) ? 5 : -5;

		fired |= feed(n, -n, n, true);
	}
	return fired;
}

/* A pick-up: the gravity vector swings by hundreds of mg per sample. */
static bool pick_up(int samples)
{
	bool fired = false;
	int i;

	for (i = 0; i < samples; i++)
		fired |= feed(i % 2 ? 400 : -300, i % 2 ? -250 : 350, 0, true);
	return fired;
}

static void reset_detector(void)
{
	motion_wake_reset(&st);
	now = 1000;
	feed(0, 0, 0, true); /* the reference sample */
}

static int test_pick_up_after_stillness_fires(void)
{
	reset_detector();
	TEST_ASSERT(!rest(31000));
	TEST_ASSERT(pick_up(8));
	return EC_SUCCESS;
}

static int test_fires_only_once(void)
{
	reset_detector();
	rest(31000);
	TEST_ASSERT(pick_up(8));
	TEST_ASSERT(!pick_up(16));
	/* ... until it has been still again. */
	TEST_ASSERT(!rest(20000));
	TEST_ASSERT(!pick_up(8));
	TEST_ASSERT(!rest(31000));
	TEST_ASSERT(pick_up(8));
	return EC_SUCCESS;
}

static int test_not_armed_before_still_period(void)
{
	reset_detector();
	TEST_ASSERT(!rest(29000));
	TEST_ASSERT(!pick_up(16));
	return EC_SUCCESS;
}

static int test_noise_does_not_fire(void)
{
	int i;

	reset_detector();
	TEST_ASSERT(!rest(60000));
	/* Typing on the same desk: p99 of the measured noise is ~30 mg. */
	for (i = 0; i < 400; i++)
		TEST_ASSERT(!feed(i % 2 ? 15 : -15, i % 3 ? 5 : -5, 0, true));
	return EC_SUCCESS;
}

static int test_single_knock_does_not_fire(void)
{
	reset_detector();
	rest(31000);
	/* One big jolt, a rebound, one ring, then it settles: 3 hits only. */
	TEST_ASSERT(!feed(900, 300, 400, true));
	TEST_ASSERT(!feed(-100, 50, 0, true));
	TEST_ASSERT(!feed(-30, 20, 0, true));
	TEST_ASSERT(!feed(0, 0, 0, true));
	TEST_ASSERT(!rest(5000));
	return EC_SUCCESS;
}

static int test_lid_closed_never_fires(void)
{
	int i;

	reset_detector();
	rest(31000);
	for (i = 0; i < 40; i++)
		TEST_ASSERT(!feed(i % 2 ? 400 : -300, 300, 0, false));
	/* Closing the lid forgot the stillness: reopening needs a new period. */
	TEST_ASSERT(!feed(0, 0, 0, true));
	TEST_ASSERT(!pick_up(16));
	return EC_SUCCESS;
}

static int test_stalled_sensor_is_not_stillness(void)
{
	reset_detector();
	/* One sample after ten minutes counts for 1 s, not for 10 minutes. */
	now += 600000;
	TEST_ASSERT(!feed(0, 0, 0, true));
	TEST_ASSERT(!pick_up(16));
	return EC_SUCCESS;
}

static int test_time_wrap(void)
{
	reset_detector();
	now = UINT32_MAX - 5000;
	feed(0, 0, 0, true);
	TEST_ASSERT(!rest(31000)); /* crosses the 32-bit wrap */
	TEST_ASSERT(pick_up(8));
	return EC_SUCCESS;
}

static int test_range_scaling(void)
{
	int a[3] = { 0, 0, 0 }, b[3] = { 0, 0, MOTION_SCALING_FACTOR / 2 };

	/* Half of full scale is 0.5 * range g: 2000 mg at 4 g, 1000 mg at 2 g. */
	motion_wake_reset(&st);
	motion_wake_update(&st, a, 4, 0, true);
	TEST_EQ(delta_mg(&st, b, 4), 2000U, "%u");
	TEST_EQ(delta_mg(&st, b, 2), 1000U, "%u");
	return EC_SUCCESS;
}

/* Noise above the quiet threshold but far below a pick-up (60 mg per sample). */
static bool buzz(uint32_t ms)
{
	uint32_t start = now;
	bool fired = false;
	int i = 0;

	while (now - start < ms)
		fired |= feed((i++ % 2) ? 30 : -30, 0, 0, true);
	return fired;
}

static int test_medium_noise_disarms(void)
{
	reset_detector();
	TEST_ASSERT(!rest(31000));
	TEST_ASSERT(!buzz(60000));
	/* Calm was 60 s ago: picking it up now is not "after stillness". */
	TEST_ASSERT(!pick_up(16));
	TEST_ASSERT(!rest(20000));
	TEST_ASSERT(!pick_up(16));
	/* A new complete still period arms it again. */
	TEST_ASSERT(!rest(31000));
	TEST_ASSERT(pick_up(8));
	return EC_SUCCESS;
}

static int test_continuous_vibration_never_fires(void)
{
	int i;

	reset_detector();
	/* Engine/road: 70 mg changes with a 150 mg jolt now and then. */
	for (i = 0; i < 2000; i++) {
		if (i % 7 == 0)
			TEST_ASSERT(!feed(i % 2 ? 100 : -50, 0, 0, true));
		else
			TEST_ASSERT(!feed(i % 2 ? 35 : -35, 0, 0, true));
	}
	/* ... and then the laptop is picked up: still no stillness before. */
	TEST_ASSERT(!pick_up(16));
	return EC_SUCCESS;
}

static int test_vibration_after_calm_disarms_for_good(void)
{
	reset_detector();
	TEST_ASSERT(!rest(40000));
	/* A door slams: one weak jolt, then a bus passes (30 s of 60 mg). */
	TEST_ASSERT(!feed(60, 0, 0, true));
	TEST_ASSERT(!buzz(30000));
	TEST_ASSERT(!pick_up(16));
	return EC_SUCCESS;
}

static int test_wake_packet_still_fires_after_weak_start(void)
{
	reset_detector();
	rest(31000);
	/* A slow lift: two weak changes, then the real movement. */
	TEST_ASSERT(!feed(60, 0, 0, true));
	TEST_ASSERT(!feed(-60, 0, 0, true));
	TEST_ASSERT(pick_up(8));
	return EC_SUCCESS;
}

static int test_posture(void)
{
	TEST_ASSERT(motion_wake_posture_ok(true, false, 105));
	TEST_ASSERT(motion_wake_posture_ok(true, false, 179));
	TEST_ASSERT(!motion_wake_posture_ok(true, false, 180));
	TEST_ASSERT(!motion_wake_posture_ok(true, false, 270)); /* tent */
	TEST_ASSERT(!motion_wake_posture_ok(true, true, 105));  /* GMR says tablet */
	TEST_ASSERT(!motion_wake_posture_ok(true, true, 360));
	TEST_ASSERT(!motion_wake_posture_ok(false, false, 105));
	/* Angle unreliable: the lid and tablet Hall sensors decide. */
	TEST_ASSERT(motion_wake_posture_ok(true, false, LID_ANGLE_UNRELIABLE));
	TEST_ASSERT(!motion_wake_posture_ok(true, true, LID_ANGLE_UNRELIABLE));
	return EC_SUCCESS;
}

static int test_tent_never_fires(void)
{
	int i;
	bool fired = false;

	reset_detector();
	rest(31000);
	/* Folded back: the lid Hall sensor may say "open", the posture says no. */
	for (i = 0; i < 40; i++) {
		int xyz[3] = { counts_from_mg(i % 2 ? 400 : -300),
			       counts_from_mg(300), counts_from_mg(1000) };

		now += STEP_MS;
		fired |= motion_wake_update(
			&st, xyz, RANGE_G, now,
			motion_wake_posture_ok(true, false, 270));
	}
	TEST_ASSERT(!fired);
	/* Back to clamshell: the stillness has to be earned again. */
	TEST_ASSERT(!feed(0, 0, 0, true));
	TEST_ASSERT(!pick_up(16));
	return EC_SUCCESS;
}

void run_test(int argc, const char **argv)
{
	RUN_TEST(test_pick_up_after_stillness_fires);
	RUN_TEST(test_fires_only_once);
	RUN_TEST(test_not_armed_before_still_period);
	RUN_TEST(test_noise_does_not_fire);
	RUN_TEST(test_single_knock_does_not_fire);
	RUN_TEST(test_lid_closed_never_fires);
	RUN_TEST(test_stalled_sensor_is_not_stillness);
	RUN_TEST(test_time_wrap);
	RUN_TEST(test_range_scaling);
	RUN_TEST(test_medium_noise_disarms);
	RUN_TEST(test_continuous_vibration_never_fires);
	RUN_TEST(test_vibration_after_calm_disarms_for_good);
	RUN_TEST(test_wake_packet_still_fires_after_weak_start);
	RUN_TEST(test_posture);
	RUN_TEST(test_tent_never_fires);
	test_print_result();
}
