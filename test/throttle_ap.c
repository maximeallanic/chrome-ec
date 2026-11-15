/* Copyright 2026 The ChromiumOS Authors
 * Use of this source code is governed by a BSD-style license that can be
 * found in the LICENSE file.
 *
 * Test the fan override of an external PROCHOT (common/throttle_ap.c).
 */

/* The AP is on: PROCHOT changes are not ignored. */
#define CONFIG_TEST_DISABLE_INLINE_CHIPSET_IN_STATE
#include "common.h"

/*
 * The code under test is compiled into this test as the board would configure
 * it, with the fan layer replaced: the real one (common/fan.c) needs fans.
 */
#define CONFIG_THROTTLE_AP
#define CONFIG_FANS 1
#define CONFIG_THROTTLE_AP_FAN_DELAY_MS 500
#define dptf_set_fan_duty_target mock_dptf_set_fan_duty_target

#include "dptf.h"
#include "gpio.h"
#include "hooks.h"
#include "../common/throttle_ap.c"
#include "test_util.h"
#include "timer.h"

/* Any input of the host board will do as the PROCHOT line. */
#define PROCHOT_GPIO GPIO_EC_INT_L

/* Fan duty the thermal engine is told to force, -1 for automatic control. */
static int fan_duty = -1;
static int fan_calls;
static int callbacks;

void mock_dptf_set_fan_duty_target(int pct)
{
	fan_duty = pct;
	fan_calls++;
}

int chipset_in_state(int state_mask)
{
	return 0;
}

static void prochot_cb(bool asserted, void *data)
{
	callbacks++;
}

static const struct prochot_cfg cfg = {
	.gpio_prochot_in = PROCHOT_GPIO,
	.callback = prochot_cb,
};

/* Move the PROCHOT line as the interrupt would see it, wait out debounce. */
static void prochot(int asserted)
{
	/* The host board input is active high here. */
	gpio_set_level(PROCHOT_GPIO, asserted);
	throttle_ap_prochot_input_interrupt(PROCHOT_GPIO);
	crec_msleep(PROCHOT_IN_DEBOUNCE_US / MSEC + 50);
}

static int test_short_prochot_leaves_the_fans(void)
{
	callbacks = 0;
	prochot(1);
	TEST_EQ(callbacks, 1, "%d");
	/* A charger glitch, ~200 ms: the fans must not be touched. */
	crec_msleep(200);
	prochot(0);
	crec_msleep(CONFIG_THROTTLE_AP_FAN_DELAY_MS + 200);
	TEST_EQ(fan_calls, 0, "%d");
	TEST_EQ(fan_duty, -1, "%d");
	TEST_EQ(callbacks, 2, "%d");
	return EC_SUCCESS;
}

static int test_long_prochot_boosts_the_fans_then_releases(void)
{
	prochot(1);
	TEST_EQ(fan_duty, -1, "%d");
	crec_msleep(CONFIG_THROTTLE_AP_FAN_DELAY_MS);
	TEST_EQ(fan_duty, 100, "%d");
	/* It ends: back to the thermal table. */
	prochot(0);
	TEST_EQ(fan_duty, -1, "%d");
	return EC_SUCCESS;
}

static int test_release_before_delay_cancels_the_boost(void)
{
	int calls;

	prochot(1);
	crec_msleep(CONFIG_THROTTLE_AP_FAN_DELAY_MS / 2);
	prochot(0);
	calls = fan_calls;
	/* The first boost timer must not fire into the next, short PROCHOT. */
	prochot(1);
	crec_msleep(CONFIG_THROTTLE_AP_FAN_DELAY_MS / 2);
	TEST_EQ(fan_calls, calls, "%d");
	prochot(0);
	return EC_SUCCESS;
}

void run_test(int argc, const char **argv)
{
	test_reset();
	throttle_ap_config_prochot(&cfg);
	RUN_TEST(test_short_prochot_leaves_the_fans);
	RUN_TEST(test_long_prochot_boosts_the_fans_then_releases);
	RUN_TEST(test_release_before_delay_cancels_the_boost);
	test_print_result();
}
