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
#define CONFIG_MOTION_WAKE_TILT_MG 350
#define CONFIG_MOTION_WAKE_TILT_HOLD 3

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
	return motion_wake_update(&st, xyz, RANGE_G, STEP_MS, lid_open);
}

/* A movement is over once the vector held ~2 s (the tilt look-back). */
#define REST_AFTER_MOTION_MS (CONFIG_MOTION_WAKE_STILL_MS + 3000)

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
	TEST_ASSERT(!rest(REST_AFTER_MOTION_MS));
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

static int test_stillness_counts_samples_not_the_clock(void)
{
	int i;

	reset_detector();
	/* No samples, no stillness: 10 minutes of silence, then 29 s of them. */
	now += 600000;
	for (i = 0; i < 29000 / STEP_MS; i++)
		feed(0, 0, 0, true);
	TEST_ASSERT(!pick_up(16));
	return EC_SUCCESS;
}

static int test_range_scaling(void)
{
	int a[3] = { 0, 0, 0 }, b[3] = { 0, 0, MOTION_SCALING_FACTOR / 2 };

	/* Half of full scale is 0.5 * range g: 2000 mg at 4 g, 1000 mg at 2 g. */
	motion_wake_reset(&st);
	motion_wake_update(&st, a, 4, STEP_MS, true);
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
	TEST_ASSERT(!rest(REST_AFTER_MOTION_MS));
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
			&st, xyz, RANGE_G, STEP_MS,
			motion_wake_posture_ok(true, false, 270));
	}
	TEST_ASSERT(!fired);
	/* Back to clamshell: the stillness has to be earned again. */
	TEST_ASSERT(!feed(0, 0, 0, true));
	TEST_ASSERT(!pick_up(16));
	return EC_SUCCESS;
}


/* Gravity (1 g) tilted about X by deg10 tenths of a degree: y and z in mg. */
static void tilt_vector(int deg10, int *y, int *z)
{
	static const int sine[] = { 0, 87, 174, 259, 342, 423, 500, 574, 643, 707 };
	static const int cosine[] = { 1000, 996, 985, 966, 940,
				      906,  866, 819, 766, 707 };
	int i = deg10 / 50, f = deg10 % 50;

	*y = sine[i] + (sine[i + 1] - sine[i]) * f / 50;
	*z = cosine[i] + (cosine[i + 1] - cosine[i]) * f / 50;
}

static bool feed_tilt(int deg10, bool posture_ok)
{
	int y, z, xyz[3];

	tilt_vector(deg10, &y, &z);
	xyz[0] = 0;
	xyz[1] = counts_from_mg(y);
	xyz[2] = counts_from_mg(z);
	now += STEP_MS;
	return motion_wake_update(&st, xyz, RANGE_G, STEP_MS, posture_ok);
}

/* Tilt from @from to @to degrees (x10) in @samples samples; true if it woke. */
static bool tilt_over(int from, int to, int samples, bool posture_ok)
{
	bool fired = false;
	int i;

	for (i = 1; i <= samples; i++)
		fired |= feed_tilt(from + (to - from) * i / samples,
				   posture_ok);
	return fired;
}

static int test_slow_tilt_fires(void)
{
	reset_detector();
	TEST_ASSERT(!rest(31000));
	/* 30 degrees in 2 s: about 25 mg per sample, every one of them quiet. */
	TEST_ASSERT(tilt_over(0, 300, 25, true));
	return EC_SUCCESS;
}

static int test_gentle_pick_up_fires(void)
{
	int i;
	bool fired = false;

	reset_detector();
	TEST_ASSERT(!rest(31000));
	/* 55 mg per sample: not quiet, no hit, ~440 mg over 8: no shake. */
	for (i = 1; i <= 16 && !fired; i++)
		fired = feed(0, 55 * i, 0, true);
	TEST_ASSERT(fired);
	return EC_SUCCESS;
}

static int test_slow_drift_does_not_fire(void)
{
	reset_detector();
	TEST_ASSERT(!rest(31000));
	/* The same 30 degrees over a minute: 0.5 degree per second. */
	TEST_ASSERT(!tilt_over(0, 300, 750, true));
	return EC_SUCCESS;
}

static int test_tilt_needs_stillness_first(void)
{
	reset_detector();
	TEST_ASSERT(!rest(20000));
	TEST_ASSERT(!tilt_over(0, 300, 25, true));
	return EC_SUCCESS;
}

static int test_tilt_knock_does_not_fire(void)
{
	reset_detector();
	rest(31000);
	/* Two samples 25 degrees away, then back: shorter than the hold. */
	TEST_ASSERT(!feed_tilt(250, true));
	TEST_ASSERT(!feed_tilt(250, true));
	TEST_ASSERT(!feed_tilt(0, true));
	TEST_ASSERT(!rest(5000));
	return EC_SUCCESS;
}

static int test_tilt_in_tent_does_not_fire(void)
{
	reset_detector();
	rest(31000);
	/* Posture says folded back: even a big tilt does nothing. */
	TEST_ASSERT(!tilt_over(0, 300, 25, false));
	/* And the stillness is lost with it. */
	TEST_ASSERT(!tilt_over(300, 0, 25, true));
	TEST_ASSERT(!tilt_over(0, 300, 25, true));
	return EC_SUCCESS;
}

static int test_slow_rocking_is_not_stillness(void)
{
	int i;

	reset_detector();
	/*
	 * Rocked 30 degrees back and forth every 4 s: every change is small
	 * (quiet), yet the laptop is not still.
	 */
	for (i = 0; i < 40000 / STEP_MS; i++) {
		int ph = i % 50;

		/* 0 to 30 degrees and back, 1.2 degree (~20 mg) per sample. */
		TEST_ASSERT(!feed_tilt((ph < 25 ? ph : 50 - ph) * 12, true));
	}
	TEST_ASSERT(!pick_up(16));
	return EC_SUCCESS;
}

/* Deliver a pick-up the way the sensor FIFO does: @burst samples at a time. */
static bool pick_up_in_bursts(int samples, int burst)
{
	struct motion_wake_queue q;
	bool fired = false;
	int xyz[3], i, n = 0;

	motion_wake_queue_reset(&q);
	for (i = 0; i < samples; i++) {
		xyz[0] = counts_from_mg(i % 2 ? 400 : -300);
		xyz[1] = counts_from_mg(i % 2 ? -250 : 350);
		xyz[2] = counts_from_mg(1000);
		motion_wake_queue_push(&q, xyz);
		if (++n < burst && i != samples - 1)
			continue;
		n = 0;
		while (motion_wake_queue_pop(&q, xyz))
			fired |= motion_wake_update(&st, xyz, RANGE_G, STEP_MS,
						    true);
	}
	return fired;
}

static int test_burst_of_samples_all_count(void)
{
	int burst;

	/* The same pick-up wakes whether samples come one, two or eight at once. */
	for (burst = 1; burst <= MOTION_WAKE_QUEUE; burst *= 2) {
		reset_detector();
		TEST_ASSERT(!rest(31000));
		TEST_ASSERT(pick_up_in_bursts(8, burst));
	}
	return EC_SUCCESS;
}

static int test_queue_order_and_overflow(void)
{
	struct motion_wake_queue q;
	int xyz[3], i;

	motion_wake_queue_reset(&q);
	TEST_ASSERT(!motion_wake_queue_pop(&q, xyz));
	for (i = 0; i < 3; i++) {
		xyz[0] = i;
		xyz[1] = xyz[2] = -i;
		motion_wake_queue_push(&q, xyz);
	}
	TEST_ASSERT(!q.lost);
	for (i = 0; i < 3; i++) {
		TEST_ASSERT(motion_wake_queue_pop(&q, xyz));
		TEST_EQ(xyz[0], i, "%d");
		TEST_EQ(xyz[2], -i, "%d");
	}
	TEST_ASSERT(!motion_wake_queue_pop(&q, xyz));

	/* Four more than it holds: the oldest four go, and it says so. */
	for (i = 0; i < MOTION_WAKE_QUEUE + 4; i++) {
		xyz[0] = xyz[1] = xyz[2] = i;
		motion_wake_queue_push(&q, xyz);
	}
	TEST_ASSERT(q.lost);
	TEST_EQ(q.count, MOTION_WAKE_QUEUE, "%d");
	TEST_ASSERT(motion_wake_queue_pop(&q, xyz));
	TEST_EQ(xyz[0], 4, "%d");
	return EC_SUCCESS;
}

/* Awake use (keyboard light): the same detector, a stillness of 5 s. */
static bool feed_still(int x_mg, int y_mg, int z_mg, bool posture_ok,
		       uint32_t still_ms)
{
	int xyz[3] = { counts_from_mg(x_mg), counts_from_mg(y_mg),
		       counts_from_mg(1000 + z_mg) };

	now += STEP_MS;
	return motion_wake_update_still(&st, xyz, RANGE_G, STEP_MS, posture_ok,
					still_ms);
}

static bool rest_still(uint32_t ms, uint32_t still_ms)
{
	uint32_t start = now;
	bool fired = false;
	int i = 0;

	while (now - start < ms) {
		int n = (i++ % 2) ? 5 : -5;

		fired |= feed_still(n, -n, n, true, still_ms);
	}
	return fired;
}

static bool pick_up_still(int samples, bool posture_ok, uint32_t still_ms)
{
	bool fired = false;
	int i;

	for (i = 0; i < samples; i++)
		fired |= feed_still(i % 2 ? 400 : -300, i % 2 ? -250 : 350, 0,
				    posture_ok, still_ms);
	return fired;
}

static int test_short_stillness_awake(void)
{
	reset_detector();
	/* 6 s of rest is enough for 5 s, not for the 30 s of the suspend wake. */
	TEST_ASSERT(!rest_still(6000, 5000));
	TEST_ASSERT(pick_up_still(8, true, 5000));

	reset_detector();
	TEST_ASSERT(!rest_still(6000, CONFIG_MOTION_WAKE_STILL_MS));
	TEST_ASSERT(!pick_up_still(16, true, CONFIG_MOTION_WAKE_STILL_MS));
	return EC_SUCCESS;
}

static int test_short_stillness_not_reached(void)
{
	reset_detector();
	TEST_ASSERT(!rest_still(4000, 5000));
	TEST_ASSERT(!pick_up_still(16, true, 5000));
	return EC_SUCCESS;
}

static int test_short_stillness_posture_gates(void)
{
	reset_detector();
	TEST_ASSERT(!rest_still(6000, 5000));
	/* Lid closed or tablet: not a pick-up to use, and it forgets the stillness. */
	TEST_ASSERT(!pick_up_still(8, false, 5000));
	TEST_ASSERT(!pick_up_still(8, true, 5000));
	return EC_SUCCESS;
}

static int test_short_stillness_not_while_typing(void)
{
	int i;

	reset_detector();
	/* A 5 s still period never completes while it is shaken every 3 s. */
	for (i = 0; i < 6; i++) {
		TEST_ASSERT(!rest_still(3000, 5000));
		TEST_ASSERT(!feed_still(120, 100, 0, true, 5000));
	}
	TEST_ASSERT(!pick_up_still(1, true, 5000));
	return EC_SUCCESS;
}

void run_test(int argc, const char **argv)
{
	RUN_TEST(test_short_stillness_awake);
	RUN_TEST(test_short_stillness_not_reached);
	RUN_TEST(test_short_stillness_posture_gates);
	RUN_TEST(test_short_stillness_not_while_typing);
	RUN_TEST(test_pick_up_after_stillness_fires);
	RUN_TEST(test_fires_only_once);
	RUN_TEST(test_not_armed_before_still_period);
	RUN_TEST(test_noise_does_not_fire);
	RUN_TEST(test_single_knock_does_not_fire);
	RUN_TEST(test_lid_closed_never_fires);
	RUN_TEST(test_stillness_counts_samples_not_the_clock);
	RUN_TEST(test_range_scaling);
	RUN_TEST(test_medium_noise_disarms);
	RUN_TEST(test_continuous_vibration_never_fires);
	RUN_TEST(test_vibration_after_calm_disarms_for_good);
	RUN_TEST(test_wake_packet_still_fires_after_weak_start);
	RUN_TEST(test_posture);
	RUN_TEST(test_tent_never_fires);
	RUN_TEST(test_slow_tilt_fires);
	RUN_TEST(test_gentle_pick_up_fires);
	RUN_TEST(test_slow_drift_does_not_fire);
	RUN_TEST(test_tilt_needs_stillness_first);
	RUN_TEST(test_tilt_knock_does_not_fire);
	RUN_TEST(test_tilt_in_tent_does_not_fire);
	RUN_TEST(test_slow_rocking_is_not_stillness);
	RUN_TEST(test_burst_of_samples_all_count);
	RUN_TEST(test_queue_order_and_overflow);
	test_print_result();
}
