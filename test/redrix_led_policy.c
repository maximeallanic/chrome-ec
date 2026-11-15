/* Copyright 2026 The ChromiumOS Authors
 * Use of this source code is governed by a BSD-style license that can be
 * found in the LICENSE file.
 *
 * Test the Redrix LED policy (board/redrix/led_policy.h).
 */

#include "../board/redrix/led_policy.h"
#include "test_util.h"
#include "util.h"

#define TICKS_PER_BREATH \
	(LED_POLICY_BREATH_PERIOD_MS / LED_POLICY_BREATH_TICK_MS)

static struct led_policy_battery bat(enum led_pwr_state s, bool ac, int pct,
				     unsigned int ticks)
{
	return led_policy_battery(s, ac, pct, ticks);
}

static int test_charging_is_steady_amber(void)
{
	unsigned int t;

	for (t = 0; t < 8; t++) {
		TEST_EQ(bat(LED_PWRS_CHARGE, true, 50, t).color,
			LED_POLICY_AMBER, "%d");
		/* Even a nearly empty battery: charging wins, no blinking. */
		TEST_EQ(bat(LED_PWRS_CHARGE, true, 3, t).color,
			LED_POLICY_AMBER, "%d");
		TEST_ASSERT(!bat(LED_PWRS_CHARGE, true, 50, t).all_ports);
	}
	return EC_SUCCESS;
}

static int test_held_by_power_is_steady_white(void)
{
	static const enum led_pwr_state held[] = {
		LED_PWRS_FORCED_IDLE, LED_PWRS_IDLE, LED_PWRS_CHARGE_NEAR_FULL,
		/* A charge limit below the level: the battery feeds the system. */
		LED_PWRS_DISCHARGE, LED_PWRS_DISCHARGE_FULL
	};
	unsigned int i, t;

	for (i = 0; i < ARRAY_SIZE(held); i++) {
		for (t = 0; t < 8; t++) {
			TEST_EQ(bat(held[i], true, 78, t).color,
				LED_POLICY_WHITE, "%d");
			TEST_ASSERT(!bat(held[i], true, 78, t).all_ports);
		}
	}
	return EC_SUCCESS;
}

static int test_on_battery_is_off(void)
{
	unsigned int t;

	for (t = 0; t < 8; t++) {
		TEST_EQ(bat(LED_PWRS_DISCHARGE, false, 50, t).color,
			LED_POLICY_OFF, "%d");
		TEST_EQ(bat(LED_PWRS_DISCHARGE, false, 10, t).color,
			LED_POLICY_OFF, "%d");
		TEST_EQ(bat(LED_PWRS_DISCHARGE_FULL, false, 100, t).color,
			LED_POLICY_OFF, "%d");
	}
	return EC_SUCCESS;
}

static int test_low_battery_blinks_slowly_on_both_ports(void)
{
	/* 500 ms ticks: on, on, off, off = 1 s on, 1 s off. */
	static const enum led_policy_color expect[] = {
		LED_POLICY_AMBER, LED_POLICY_AMBER, LED_POLICY_OFF,
		LED_POLICY_OFF
	};
	unsigned int t;

	for (t = 0; t < 12; t++) {
		struct led_policy_battery r =
			bat(LED_PWRS_DISCHARGE, false, 9, t);

		TEST_EQ(r.color, expect[t % 4], "%d");
		TEST_ASSERT(r.all_ports);
	}
	return EC_SUCCESS;
}

static int test_error_blinks_fast_on_both_ports(void)
{
	unsigned int t;

	for (t = 0; t < 12; t++) {
		struct led_policy_battery r = bat(LED_PWRS_ERROR, true, 50, t);

		TEST_EQ(r.color, t % 2 ? LED_POLICY_OFF : LED_POLICY_AMBER,
			"%d");
		TEST_ASSERT(r.all_ports);
	}
	return EC_SUCCESS;
}

static int test_unsettled_states_keep(void)
{
	static const enum led_pwr_state s[] = { LED_PWRS_UNCHANGE,
						LED_PWRS_INIT, LED_PWRS_REINIT,
						LED_PWRS_IDLE0 };
	unsigned int i;

	for (i = 0; i < ARRAY_SIZE(s); i++)
		TEST_EQ(bat(s[i], true, 50, 0).color, LED_POLICY_KEEP, "%d");
	return EC_SUCCESS;
}

static int test_power_targets(void)
{
	TEST_EQ(led_policy_power_target(LED_POLICY_POWER_ON, 0),
		LED_POLICY_LEVEL_MAX, "%d");
	TEST_EQ(led_policy_power_target(LED_POLICY_POWER_ON, 123456),
		LED_POLICY_LEVEL_MAX, "%d");
	TEST_EQ(led_policy_power_target(LED_POLICY_POWER_OFF, 0), 0, "%d");
	return EC_SUCCESS;
}

static int test_breath_shape(void)
{
	const uint32_t half = LED_POLICY_BREATH_PERIOD_MS / 2;
	int i, prev, lo = LED_POLICY_LEVEL_MAX, hi = 0;

	/* Starts at its peak, bottoms out at half a period, peaks again. */
	TEST_EQ(led_policy_power_target(LED_POLICY_POWER_SUSPEND, 0),
		LED_POLICY_BREATH_PEAK, "%d");
	TEST_EQ(led_policy_power_target(LED_POLICY_POWER_SUSPEND, half),
		LED_POLICY_BREATH_FLOOR, "%d");
	TEST_EQ(led_policy_power_target(LED_POLICY_POWER_SUSPEND,
					LED_POLICY_BREATH_PERIOD_MS),
		LED_POLICY_BREATH_PEAK, "%d");

	/* Monotonic down then up, never past the peak. */
	prev = led_policy_power_target(LED_POLICY_POWER_SUSPEND, 0);
	for (i = 1; i <= TICKS_PER_BREATH; i++) {
		int v = led_policy_power_target(LED_POLICY_POWER_SUSPEND,
						i * LED_POLICY_BREATH_TICK_MS);

		if (i * LED_POLICY_BREATH_TICK_MS <= half)
			TEST_ASSERT(v <= prev);
		else
			TEST_ASSERT(v >= prev);
		lo = MIN(lo, v);
		hi = MAX(hi, v);
		prev = v;
	}
	/* The ticks do not land exactly on the trough. */
	TEST_NEAR(lo, LED_POLICY_BREATH_FLOOR, 3, "%d");
	TEST_EQ(hi, LED_POLICY_BREATH_PEAK, "%d");

	/*
	 * Smooth at the pace the LED task ticks while breathing: a tick moves
	 * the level by at most ~12 % of the peak, and the fade (which follows
	 * the target one tick at a time) is always able to keep up.
	 */
	for (i = 0; i < TICKS_PER_BREATH; i++) {
		int a = led_policy_power_target(
			LED_POLICY_POWER_SUSPEND,
			i * LED_POLICY_BREATH_TICK_MS);
		int b = led_policy_power_target(
			LED_POLICY_POWER_SUSPEND,
			(i + 1) * LED_POLICY_BREATH_TICK_MS);

		TEST_ASSERT(ABS(a - b) <= LED_POLICY_BREATH_PEAK * 12 / 100);
		TEST_ASSERT(ABS(a - b) <= LED_POLICY_FADE_STEP);
	}
	return EC_SUCCESS;
}

/* Duty steps the PWM hardware actually produces for a perceptual @level. */
static int pwm_steps(int level)
{
	return (led_policy_power_duty(level) * LED_POLICY_POWER_PWM_STEPS +
		0xffff / 2) / 0xffff;
}

static int test_breath_never_goes_dark(void)
{
	int ms;

	/*
	 * The PWM turns a duty that rounds to zero steps into a dark LED: the
	 * whole breath must stay clear of that, with room for the first lit
	 * steps not to double in brightness (at least 2 steps at the floor).
	 */
	TEST_ASSERT(pwm_steps(LED_POLICY_BREATH_FLOOR) >= 2);
	for (ms = 0; ms < LED_POLICY_BREATH_PERIOD_MS; ms += 10)
		TEST_ASSERT(pwm_steps(led_policy_power_target(
				    LED_POLICY_POWER_SUSPEND, ms)) >= 2);
	/* The resolution is the one the board configures at 150 Hz. */
	TEST_EQ(LED_POLICY_POWER_PWM_STEPS, 218, "%d");
	return EC_SUCCESS;
}

static int test_breathing_wake_rate(void)
{
	/* The EC leaves deep sleep at most 5 times a second to breathe. */
	TEST_ASSERT(1000 / LED_POLICY_BREATH_TICK_MS <= 5);
	/* Fades keep their own, finer tick. */
	TEST_ASSERT(LED_POLICY_POWER_TICK_MS < LED_POLICY_BREATH_TICK_MS);
	return EC_SUCCESS;
}

/* Ticks needed to go from @from to @to. */
static int fade_ticks(int from, int to)
{
	int level = from, n = 0;

	while (level != to && n < 1000) {
		level = led_policy_power_step(level, to);
		n++;
	}
	return n;
}

static int test_fades(void)
{
	const int full = LED_POLICY_FADE_MS / LED_POLICY_POWER_TICK_MS;

	/* Off to full and back take the fade time, not one jump. */
	TEST_EQ(fade_ticks(0, LED_POLICY_LEVEL_MAX), full, "%d");
	TEST_EQ(fade_ticks(LED_POLICY_LEVEL_MAX, 0), full, "%d");
	TEST_ASSERT(led_policy_power_step(0, LED_POLICY_LEVEL_MAX) <
		    LED_POLICY_LEVEL_MAX);
	/* Already there: stays. */
	TEST_EQ(led_policy_power_step(500, 500), 500, "%d");
	/* A small gap closes in one step. */
	TEST_EQ(led_policy_power_step(500, 510), 510, "%d");
	return EC_SUCCESS;
}

static int test_duty(void)
{
	int l;
	uint16_t prev = 0;

	TEST_EQ(led_policy_power_duty(0), 0, "%d");
	TEST_EQ(led_policy_power_duty(-5), 0, "%d");
	TEST_EQ(led_policy_power_duty(LED_POLICY_LEVEL_MAX), 0xffff, "%d");
	TEST_EQ(led_policy_power_duty(LED_POLICY_LEVEL_MAX + 7), 0xffff, "%d");
	/* Perceptual: half the lightness is about a quarter of the duty. */
	TEST_NEAR(led_policy_power_duty(500), 0xffff / 4, 64, "%d");
	/* The breathing peak is ~40 % duty. */
	TEST_NEAR(led_policy_power_duty(LED_POLICY_BREATH_PEAK), 0xffff * 40 / 100,
		  0xffff / 100, "%d");
	for (l = 0; l <= LED_POLICY_LEVEL_MAX; l++) {
		uint16_t d = led_policy_power_duty(l);

		TEST_ASSERT(d >= prev);
		prev = d;
	}
	return EC_SUCCESS;
}

static int test_level_from_percent(void)
{
	int p;

	TEST_EQ(led_policy_level_from_percent(0), 0, "%d");
	TEST_EQ(led_policy_level_from_percent(-3), 0, "%d");
	TEST_EQ(led_policy_level_from_percent(100), LED_POLICY_LEVEL_MAX, "%d");
	TEST_EQ(led_policy_level_from_percent(25), 500, "%d");
	TEST_EQ(led_policy_level_from_percent(1), 100, "%d");
	/* Round trip: the duty of the level is the percent asked for. */
	for (p = 0; p <= 100; p++) {
		int duty = led_policy_power_duty(
			led_policy_level_from_percent(p));

		TEST_NEAR(duty, p * 0xffff / 100, 0xffff / 100, "%d");
	}
	return EC_SUCCESS;
}

void run_test(int argc, const char **argv)
{
	RUN_TEST(test_charging_is_steady_amber);
	RUN_TEST(test_held_by_power_is_steady_white);
	RUN_TEST(test_on_battery_is_off);
	RUN_TEST(test_low_battery_blinks_slowly_on_both_ports);
	RUN_TEST(test_error_blinks_fast_on_both_ports);
	RUN_TEST(test_unsettled_states_keep);
	RUN_TEST(test_power_targets);
	RUN_TEST(test_breath_shape);
	RUN_TEST(test_breath_never_goes_dark);
	RUN_TEST(test_breathing_wake_rate);
	RUN_TEST(test_fades);
	RUN_TEST(test_duty);
	RUN_TEST(test_level_from_percent);
	test_print_result();
}
