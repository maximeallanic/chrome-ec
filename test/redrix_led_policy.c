/* Copyright 2026 The ChromiumOS Authors
 * Use of this source code is governed by a BSD-style license that can be
 * found in the LICENSE file.
 *
 * Test the Redrix LED policy (board/redrix/led_policy.h).
 */

#include "../board/redrix/led_policy.h"
#include "test_util.h"
#include "util.h"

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

static int test_critical_battery_blinks_fast_in_every_state(void)
{
	unsigned int t;

	for (t = 0; t < 12; t++) {
		/* No chipset state in the policy: off, suspend and S0 alike. */
		struct led_policy_battery r =
			bat(LED_PWRS_DISCHARGE, false, 4, t);

		TEST_EQ(r.color, t % 2 ? LED_POLICY_OFF : LED_POLICY_AMBER,
			"%d");
		TEST_ASSERT(r.all_ports);
		/* 5 % and over: back to the slow blink. */
		TEST_EQ(bat(LED_PWRS_DISCHARGE, false, 5, t).color,
			(t % 4 < 2) ? LED_POLICY_AMBER : LED_POLICY_OFF, "%d");
	}
	return EC_SUCCESS;
}

static int test_complete_charge_is_white_on_both_ports(void)
{
	static const enum led_pwr_state held[] = {
		LED_PWRS_FORCED_IDLE, LED_PWRS_IDLE, LED_PWRS_CHARGE_NEAR_FULL,
		LED_PWRS_DISCHARGE, LED_PWRS_DISCHARGE_FULL
	};
	unsigned int i;

	for (i = 0; i < ARRAY_SIZE(held); i++) {
		struct led_policy_battery full = bat(held[i], true, 95, 0);
		struct led_policy_battery limit = bat(held[i], true, 94, 0);

		TEST_EQ(full.color, LED_POLICY_WHITE, "%d");
		TEST_ASSERT(full.all_ports);
		TEST_EQ(limit.color, LED_POLICY_WHITE, "%d");
		TEST_ASSERT(!limit.all_ports);
	}
	/* Charging is never "complete": amber on the active port. */
	TEST_ASSERT(!bat(LED_PWRS_CHARGE, true, 99, 0).all_ports);
	return EC_SUCCESS;
}

static struct led_policy_battery bat_n(enum led_pwr_state s, bool ac, int pct,
				       unsigned int ticks, bool notify)
{
	return led_policy_battery_notify(s, ac, pct, ticks, notify);
}

static int test_notification_is_a_white_blip_every_four_seconds(void)
{
	unsigned int t;

	for (t = 0; t < 32; t++) {
		/* On battery: off, except the blip. */
		struct led_policy_battery r =
			bat_n(LED_PWRS_DISCHARGE, false, 50, t, true);

		if (t % 8 == 0) {
			TEST_EQ(r.color, LED_POLICY_WHITE, "%d");
			TEST_ASSERT(r.all_ports);
		} else {
			TEST_EQ(r.color, LED_POLICY_OFF, "%d");
		}
		/* Not pending: exactly the policy without it. */
		TEST_EQ(bat_n(LED_PWRS_DISCHARGE, false, 50, t, false).color,
			LED_POLICY_OFF, "%d");
		/* Charging keeps its colour between two blips. */
		if (t % 8)
			TEST_EQ(bat_n(LED_PWRS_CHARGE, true, 50, t, true).color,
				LED_POLICY_AMBER, "%d");
	}
	return EC_SUCCESS;
}

static int test_notification_never_covers_an_alert(void)
{
	unsigned int t;

	for (t = 0; t < 16; t++) {
		/* Low and critical battery, charger error: the plain blink. */
		TEST_EQ(bat_n(LED_PWRS_DISCHARGE, false, 9, t, true).color,
			bat(LED_PWRS_DISCHARGE, false, 9, t).color, "%d");
		TEST_EQ(bat_n(LED_PWRS_DISCHARGE, false, 3, t, true).color,
			bat(LED_PWRS_DISCHARGE, false, 3, t).color, "%d");
		TEST_EQ(bat_n(LED_PWRS_ERROR, true, 50, t, true).color,
			bat(LED_PWRS_ERROR, true, 50, t).color, "%d");
		/* An unsettled charger keeps the LEDs as they are. */
		TEST_EQ(bat_n(LED_PWRS_INIT, true, 50, t, true).color,
			LED_POLICY_KEEP, "%d");
	}
	return EC_SUCCESS;
}

static int test_notification_pending_window(void)
{
	TEST_ASSERT(!led_policy_notify_pending(0, 100));
	TEST_ASSERT(led_policy_notify_pending(110, 100));
	TEST_ASSERT(!led_policy_notify_pending(100, 100));
	TEST_ASSERT(!led_policy_notify_pending(90, 100));
	/* The 32-bit seconds counter wrapping. */
	TEST_ASSERT(led_policy_notify_pending(5, 0xfffffffeu));
	TEST_ASSERT(!led_policy_notify_pending(0xfffffffeu, 5));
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
	TEST_EQ(led_policy_power_target(LED_POLICY_POWER_ON),
		LED_POLICY_LEVEL_MAX, "%d");
	TEST_EQ(led_policy_power_target(LED_POLICY_POWER_SUSPEND),
		LED_POLICY_SUSPEND_LEVEL, "%d");
	TEST_EQ(led_policy_power_target(LED_POLICY_POWER_OFF), 0, "%d");
	return EC_SUCCESS;
}

/* Duty steps the PWM hardware actually produces for a perceptual @level. */
static int pwm_steps(int level)
{
	return (led_policy_power_duty(level) * LED_POLICY_POWER_PWM_STEPS +
		0xffff / 2) / 0xffff;
}

static int test_suspend_is_a_faint_steady_glow(void)
{
	/*
	 * One level for the whole suspend: the target takes no time, so
	 * nothing can make the LED task wake the sleeping EC to change it.
	 * Faint (well under the S0 level, ~9 % duty) but clearly lit: the PWM
	 * turns a duty that rounds to zero steps into a dark LED.
	 */
	TEST_ASSERT(LED_POLICY_SUSPEND_LEVEL < LED_POLICY_LEVEL_MAX / 2);
	TEST_NEAR(led_policy_power_duty(LED_POLICY_SUSPEND_LEVEL),
		  0xffff * 9 / 100, 0xffff / 100, "%d");
	TEST_ASSERT(pwm_steps(LED_POLICY_SUSPEND_LEVEL) >= 8);
	/* The resolution is the one the board configures at 150 Hz. */
	TEST_EQ(LED_POLICY_POWER_PWM_STEPS, 218, "%d");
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
	/* S0 to the suspend glow and back end exactly on their level. */
	TEST_ASSERT(fade_ticks(LED_POLICY_LEVEL_MAX, LED_POLICY_SUSPEND_LEVEL) <=
		    full);
	TEST_ASSERT(fade_ticks(LED_POLICY_SUSPEND_LEVEL, LED_POLICY_LEVEL_MAX) <=
		    full);
	return EC_SUCCESS;
}

/* Ticks the keyboard's quick fade takes from @from to @to (levels). */
static int timed_ticks(int from, int to)
{
	struct led_policy_timed_fade f = LED_POLICY_TIMED_FADE_INIT;
	int level = from, n = 0, last;

	while (level != to && n < 1000) {
		last = level;
		level = led_policy_timed_fade_tick(&f, level, to);
		/* Monotonic toward the aim, never past it. */
		if (to > from)
			TEST_ASSERT(level > last && level <= to);
		else
			TEST_ASSERT(level < last && level >= to);
		n++;
	}
	return n;
}

static int test_keyboard_fade_has_a_constant_duration(void)
{
	const int ticks = LED_POLICY_KBLIGHT_FADE_TICKS;
	int pcts[] = { 1, 8, 60, 100 };
	unsigned int i;

	TEST_EQ(LED_POLICY_KBLIGHT_FADE_MS, 300, "%d");
	TEST_EQ(ticks, 6, "%d");
	for (i = 0; i < ARRAY_SIZE(pcts); i++) {
		int l = led_policy_level_from_percent(pcts[i]);
		int down = timed_ticks(l, 0), up = timed_ticks(0, l);

		/* The same time whatever the start, within one tick (rounding up can save one). */
		TEST_ASSERT(down >= ticks - 1 && down <= ticks);
		TEST_ASSERT(up >= ticks - 1 && up <= ticks);
	}
	/* Full range: exactly the time. */
	TEST_EQ(timed_ticks(LED_POLICY_LEVEL_MAX, 0), ticks, "%d");
	TEST_EQ(timed_ticks(0, LED_POLICY_LEVEL_MAX), ticks, "%d");
	/* A tiny gap still closes. */
	TEST_EQ(timed_ticks(10, 11), 1, "%d");
	return EC_SUCCESS;
}

static int test_keyboard_fade_restarts_on_a_new_aim(void)
{
	struct led_policy_timed_fade f = LED_POLICY_TIMED_FADE_INIT;
	int level = 800, i;

	/* Two ticks toward 0, then the aim changes: a whole new fade from here. */
	level = led_policy_timed_fade_tick(&f, level, 0);
	level = led_policy_timed_fade_tick(&f, level, 0);
	TEST_EQ(f.left, LED_POLICY_KBLIGHT_FADE_TICKS - 2, "%d");
	level = led_policy_timed_fade_tick(&f, level, 400);
	TEST_EQ(f.left, LED_POLICY_KBLIGHT_FADE_TICKS - 1, "%d");
	for (i = 0; i < LED_POLICY_KBLIGHT_FADE_TICKS && level != 400; i++)
		level = led_policy_timed_fade_tick(&f, level, 400);
	TEST_EQ(level, 400, "%d");
	return EC_SUCCESS;
}

static int test_slow_fade_out(void)
{
	const int full = LED_POLICY_SLOW_FADE_MS / LED_POLICY_POWER_TICK_MS;
	int level, n, last, steps[] = { 1000, 600, 300, 40, 1 };
	unsigned int i;

	for (i = 0; i < ARRAY_SIZE(steps); i++) {
		int step = led_policy_slow_step(steps[i]);

		level = steps[i];
		n = 0;
		while (level && n < 1000) {
			last = level;
			level = led_policy_power_step_down(level, 0, step);
			TEST_ASSERT(level < last);
			n++;
		}
		/* Whatever the start, out in LED_POLICY_SLOW_FADE_MS at most. */
		TEST_ASSERT(n <= full);
		/* ... and not much sooner (the step is rounded up). */
		if (steps[i] >= 300)
			TEST_ASSERT(n >= full * 9 / 10);
	}
	/* The slow step only slows a fall: a rise is the quick fade. */
	TEST_EQ(led_policy_power_step_down(0, LED_POLICY_LEVEL_MAX, 25),
		LED_POLICY_FADE_STEP, "%d");
	/* A fall to a level above 0 is limited by the slow step too. */
	TEST_EQ(led_policy_power_step_down(500, 100, 25), 475, "%d");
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
	RUN_TEST(test_critical_battery_blinks_fast_in_every_state);
	RUN_TEST(test_complete_charge_is_white_on_both_ports);
	RUN_TEST(test_notification_is_a_white_blip_every_four_seconds);
	RUN_TEST(test_notification_never_covers_an_alert);
	RUN_TEST(test_notification_pending_window);
	RUN_TEST(test_unsettled_states_keep);
	RUN_TEST(test_power_targets);
	RUN_TEST(test_suspend_is_a_faint_steady_glow);
	RUN_TEST(test_fades);
	RUN_TEST(test_keyboard_fade_has_a_constant_duration);
	RUN_TEST(test_keyboard_fade_restarts_on_a_new_aim);
	RUN_TEST(test_slow_fade_out);
	RUN_TEST(test_duty);
	RUN_TEST(test_level_from_percent);
	test_print_result();
}
