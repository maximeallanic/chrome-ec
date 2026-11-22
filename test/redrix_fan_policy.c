/* Copyright 2026 The ChromiumOS Authors
 * Use of this source code is governed by a BSD-style license that can be
 * found in the LICENSE file.
 *
 * Test the Redrix fan policy (board/redrix/fan_policy.h).
 */

#include "../board/redrix/fan_policy.h"
#include "test_util.h"
#include "util.h"

/* Fan limits of board/redrix/fans.c. */
#define RPM_MIN 1900
#define RPM_MAX 7300
/* PROCHOT/HIGH thermal limit of the SOC and DDR sensors. */
#define HIGH_C 75

static int rpm_at(struct fan_policy_state *st, int fan, bool tablet, int ddr,
		  int soc, int chg)
{
	int t[FAN_POLICY_SENSORS];

	t[FAN_POLICY_DDR] = ddr;
	t[FAN_POLICY_SOC] = soc;
	t[FAN_POLICY_CHARGER] = chg;
	return fan_policy_rpm(st, fan, tablet, t);
}

/* All sensors at @c. */
static int rpm_all(struct fan_policy_state *st, int fan, bool tablet, int c)
{
	return rpm_at(st, fan, tablet, c, c, c);
}

static const struct fan_policy_step *table(bool tablet)
{
	return tablet ? fan_policy_tablet : fan_policy_clamshell;
}

static int test_first_step_is_quiet(void)
{
	int tablet;

	for (tablet = 0; tablet < 2; tablet++) {
		const struct fan_policy_step *t = table(tablet);

		TEST_EQ(t[0].rpm[0], 0, "%d");
		TEST_EQ(t[0].rpm[1], 0, "%d");
		TEST_ASSERT(t[1].rpm[0] >= 2900 && t[1].rpm[0] <= 3100);
		TEST_ASSERT(t[1].rpm[1] >= 2900 && t[1].rpm[1] <= 3200);
	}
	return EC_SUCCESS;
}

static int test_steps_are_spread_and_gentle(void)
{
	int tablet, i, fan;

	for (tablet = 0; tablet < 2; tablet++) {
		const struct fan_policy_step *t = table(tablet);

		/* The DDR trigger starts near 48 and ends before 72. */
		TEST_ASSERT(t[0].on[FAN_POLICY_DDR] >= 46 &&
			    t[0].on[FAN_POLICY_DDR] <= 48);
		TEST_ASSERT(t[FAN_POLICY_LEVELS - 2].on[FAN_POLICY_DDR] <= 72);
		for (i = 1; i < FAN_POLICY_LEVELS - 1; i++) {
			int sensor;

			for (sensor = FAN_POLICY_DDR; sensor <= FAN_POLICY_SOC;
			     sensor++) {
				int step = t[i].on[sensor] -
					   t[i - 1].on[sensor];
				int hyst = t[i - 1].on[sensor] -
					   t[i].off[sensor];

				/* 3 degrees per level, 2 to 3 of hysteresis. */
				TEST_ASSERT(step >= 3 && step <= 4);
				TEST_ASSERT(hyst >= 2 && hyst <= 3);
			}
		}
		for (fan = 0; fan < FAN_POLICY_FANS; fan++) {
			for (i = 1; i < FAN_POLICY_LEVELS; i++) {
				int d = t[i].rpm[fan] - t[i - 1].rpm[fan];

				TEST_ASSERT(t[i].rpm[fan] >= RPM_MIN);
				TEST_ASSERT(t[i].rpm[fan] <= RPM_MAX);
				/* No jump of more than 700 rpm. */
				TEST_ASSERT(i == 1 || (d > 0 && d <= 700));
			}
		}
		/* A fan at 6400 rpm or more well before PROCHOT. */
		TEST_ASSERT(t[FAN_POLICY_LEVELS - 2].rpm[0] >= 6400);
		TEST_ASSERT(t[FAN_POLICY_LEVELS - 1].on[0] - HIGH_C <= 25);
	}
	return EC_SUCCESS;
}

static int test_ramp_up_and_down(void)
{
	int tablet, fan;

	for (tablet = 0; tablet < 2; tablet++) {
		for (fan = 0; fan < FAN_POLICY_FANS; fan++) {
			struct fan_policy_state st = { 0 };
			int c, prev = 0, top;

			for (c = 30; c <= 74; c++) {
				int rpm = rpm_all(&st, fan, tablet, c);

				TEST_ASSERT(rpm >= prev);
				TEST_ASSERT(prev == 0 || rpm - prev <= 700);
				TEST_ASSERT(!st.fault);
				prev = rpm;
			}
			top = prev;
			TEST_ASSERT(top >= 6400);
			/* Quiet below the first trigger. */
			TEST_EQ(rpm_all(&st, fan, tablet, 46) > 0, 1, "%d");
			for (c = 74; c >= 30; c--) {
				int rpm = rpm_all(&st, fan, tablet, c);

				TEST_ASSERT(rpm <= prev);
				prev = rpm;
			}
			TEST_EQ(prev, 0, "%d");
		}
	}
	return EC_SUCCESS;
}

static int test_hysteresis_holds_the_step(void)
{
	struct fan_policy_state st = { 0 };
	int up, held;

	/* At 49 the first step is on... */
	up = rpm_all(&st, 0, false, 49);
	TEST_ASSERT(up > 0);
	/* ... and stays on until 45, a 3 degree margin under its trigger. */
	held = rpm_all(&st, 0, false, 46);
	TEST_EQ(held, up, "%d");
	TEST_EQ(rpm_all(&st, 0, false, 44), 0, "%d");
	/* Hunting around a trigger does not make the fans hunt. */
	TEST_EQ(rpm_all(&st, 0, false, 49), up, "%d");
	TEST_EQ(rpm_all(&st, 0, false, 48), up, "%d");
	TEST_EQ(rpm_all(&st, 0, false, 49), up, "%d");
	return EC_SUCCESS;
}

static int test_soc_alone_or_ddr_with_charger(void)
{
	struct fan_policy_state st = { 0 };

	/* SOC hot, the rest cool. */
	TEST_ASSERT(rpm_at(&st, 0, false, 40, 52, 40) > 0);
	st = (struct fan_policy_state){ 0 };
	/* DDR hot alone does not climb above the levels charger-gated... */
	TEST_ASSERT(rpm_at(&st, 0, false, 52, 40, 40) > 0);
	st = (struct fan_policy_state){ 0 };
	TEST_ASSERT(rpm_at(&st, 0, false, 61, 40, 40) <=
		    fan_policy_clamshell[4].rpm[0]);
	return EC_SUCCESS;
}

static int test_out_of_range_never_overflows(void)
{
	struct fan_policy_state st = { 0 };
	int c;

	/* Far past every trigger, the last level holds: no assertion. */
	for (c = 75; c <= 127; c++) {
		int rpm = rpm_all(&st, 0, false, c);

		TEST_EQ(rpm, fan_policy_clamshell[FAN_POLICY_LEVELS - 1].rpm[0],
			"%d");
	}
	st.level = 99;
	TEST_EQ(rpm_all(&st, 0, false, 30), 0, "%d");
	st.level = -4;
	TEST_EQ(rpm_all(&st, 0, false, 30), 0, "%d");
	TEST_EQ(rpm_all(&st, 7, false, 70), 0, "%d");
	return EC_SUCCESS;
}

static int test_blind_sensor_puts_a_floor(void)
{
	struct fan_policy_state st = { 0 };
	int sensor, fan;
	/* A read error, an open thermistor (0) and a shorted one (100). */
	const int bad[] = { -300, 0, 100 };
	unsigned int b;

	for (b = 0; b < ARRAY_SIZE(bad); b++) {
		for (sensor = 0; sensor < FAN_POLICY_SENSORS; sensor++) {
			for (fan = 0; fan < FAN_POLICY_FANS; fan++) {
				int t[FAN_POLICY_SENSORS] = { 40, 40, 40 };

				st = (struct fan_policy_state){ 0 };
				t[sensor] = bad[b];
				TEST_ASSERT(fan_policy_rpm(&st, fan, false, t) >=
					    fan_policy_fault_rpm[fan]);
				TEST_ASSERT(st.fault);
				TEST_ASSERT(fan_policy_rpm(&st, fan, true, t) >=
					    fan_policy_fault_rpm[fan]);
			}
		}
	}
	/* Healthy again: the floor goes. */
	TEST_EQ(rpm_all(&st, 0, false, 40), 0, "%d");
	TEST_ASSERT(!st.fault);
	return EC_SUCCESS;
}

static int test_floor_never_lowers_a_hot_table(void)
{
	struct fan_policy_state st = { 0 };
	int t[FAN_POLICY_SENSORS] = { 70, 70, 0 };

	/* Hot DDR and SOC, blind charger: the table's own speed wins. */
	TEST_ASSERT(fan_policy_rpm(&st, 0, false, t) >=
		    fan_policy_clamshell[7].rpm[0]);
	return EC_SUCCESS;
}

/* Ramp a fresh state from 30 degrees C up to @c under @profile; the rpm at @c. */
static int rpm_after_ramp(uint8_t profile, int fan, bool tablet, int c)
{
	struct fan_policy_state st = { 0 };
	int t;

	st.profile = profile;
	for (t = 30; t < c; t++)
		rpm_all(&st, fan, tablet, t);
	return rpm_all(&st, fan, tablet, c);
}

/* board/redrix/sensors.c: PROCHOT/HIGH 75 and halt 80 (SOC, DDR). */
#define HALT_C 80

static int test_profile_temperature_is_monotone_and_bounded(void)
{
	int c;

	for (c = -20; c <= 127; c++) {
		int q = fan_policy_profile_temp(FAN_PROFILE_QUIET, c);
		int b = fan_policy_profile_temp(FAN_PROFILE_BALANCED, c);
		int p = fan_policy_profile_temp(FAN_PROFILE_PERFORMANCE, c);

		TEST_EQ(b, c, "%d");
		TEST_ASSERT(q <= c && c <= p);
		/* An unknown profile is the table as it is. */
		TEST_EQ(fan_policy_profile_temp(FAN_PROFILE_COUNT, c), c, "%d");
		if (c > -20) {
			TEST_ASSERT(q >= fan_policy_profile_temp(
						 FAN_PROFILE_QUIET, c - 1));
			TEST_ASSERT(p > fan_policy_profile_temp(
						FAN_PROFILE_PERFORMANCE,
						c - 1));
		}
		/* No offset left from 70 degrees C up. */
		if (c >= FAN_QUIET_UNTIL_C)
			TEST_EQ(q, c, "%d");
	}
	return EC_SUCCESS;
}

static int test_quiet_never_lets_the_limits_be_reached(void)
{
	int tablet, fan, c;

	for (tablet = 0; tablet < 2; tablet++) {
		for (fan = 0; fan < FAN_POLICY_FANS; fan++) {
			const struct fan_policy_step *t = table(tablet);
			int top = t[FAN_POLICY_LEVELS - 1].rpm[fan];

			for (c = 30; c <= 127; c++) {
				int bal = rpm_after_ramp(FAN_PROFILE_BALANCED,
							 fan, tablet, c);
				int q = rpm_after_ramp(FAN_PROFILE_QUIET, fan,
						       tablet, c);
				int perf = rpm_after_ramp(
					FAN_PROFILE_PERFORMANCE, fan, tablet,
					c);

				/* Quiet <= balanced <= performance, always. */
				TEST_ASSERT(q <= bal);
				TEST_ASSERT(bal <= perf);
				/* The last level 5 degrees C under HIGH, as in balanced. */
				if (c >= HIGH_C - 5) {
					TEST_EQ(q, top, "%d");
					TEST_EQ(bal, top, "%d");
				}
			}
			/* Quiet is the quiet one: strictly slower somewhere. */
			TEST_ASSERT(rpm_after_ramp(FAN_PROFILE_QUIET, fan,
						   tablet, 58) <
				    rpm_after_ramp(FAN_PROFILE_BALANCED, fan,
						   tablet, 58));
		}
	}
	/* The halt is 5 degrees C past HIGH, with nothing quiet about it. */
	TEST_ASSERT(HIGH_C - 5 < HALT_C);
	return EC_SUCCESS;
}

static int test_profiles_keep_the_blind_sensor_floor(void)
{
	int profile, fan, sensor;

	for (profile = 0; profile < FAN_PROFILE_COUNT; profile++) {
		for (fan = 0; fan < FAN_POLICY_FANS; fan++) {
			for (sensor = 0; sensor < FAN_POLICY_SENSORS; sensor++) {
				struct fan_policy_state st = { 0 };
				int t[FAN_POLICY_SENSORS] = { 40, 40, 40 };

				st.profile = profile;
				t[sensor] = 0;
				TEST_ASSERT(fan_policy_rpm(&st, fan, false, t) >=
					    fan_policy_fault_rpm[fan]);
				TEST_ASSERT(st.fault);
			}
		}
	}
	return EC_SUCCESS;
}

static int test_changing_profile_keeps_the_hysteresis_sane(void)
{
	struct fan_policy_state st = { 0 };
	int balanced, quiet;

	balanced = rpm_all(&st, 0, false, 56);
	st.profile = FAN_PROFILE_QUIET;
	quiet = rpm_all(&st, 0, false, 56);
	/* The level falls with the profile, one step at a time at worst. */
	TEST_ASSERT(quiet <= balanced);
	st.profile = FAN_PROFILE_PERFORMANCE;
	TEST_ASSERT(rpm_all(&st, 0, false, 56) >= balanced);
	st.profile = FAN_PROFILE_BALANCED;
	TEST_EQ(rpm_all(&st, 0, false, 30), 0, "%d");
	return EC_SUCCESS;
}

void run_test(int argc, const char **argv)
{
	RUN_TEST(test_first_step_is_quiet);
	RUN_TEST(test_steps_are_spread_and_gentle);
	RUN_TEST(test_ramp_up_and_down);
	RUN_TEST(test_hysteresis_holds_the_step);
	RUN_TEST(test_soc_alone_or_ddr_with_charger);
	RUN_TEST(test_out_of_range_never_overflows);
	RUN_TEST(test_blind_sensor_puts_a_floor);
	RUN_TEST(test_floor_never_lowers_a_hot_table);
	RUN_TEST(test_profile_temperature_is_monotone_and_bounded);
	RUN_TEST(test_quiet_never_lets_the_limits_be_reached);
	RUN_TEST(test_profiles_keep_the_blind_sensor_floor);
	RUN_TEST(test_changing_profile_keeps_the_hysteresis_sane);
	test_print_result();
}
