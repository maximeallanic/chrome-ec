/* Copyright 2026 The ChromiumOS Authors
 * Use of this source code is governed by a BSD-style license that can be
 * found in the LICENSE file.
 *
 * Lid fade of Redrix (rules in lid_fade.h): after each lid angle calculation
 * the keyboard backlight is dimmed by the angle, and the two accelerometers
 * of the lid angle run at about 50 Hz while the lid is below
 * LID_FADE_FAST_BELOW_DEG (or in the S3 window), so that the light follows
 * without steps; above it they go back to their board rates.
 *
 * S3 window: when the lid opens in S3 the keyboard lights before the AP is
 * back. The resume, the lid closing or LID_FADE_S3_WINDOW_MS end it.
 */

#include "chipset.h"
#include "common.h"
#include "hooks.h"
#include "kblight_fade.h"
#include "lid_fade.h"
#include "lid_switch.h"
#include "motion_lid.h"
#include "motion_sense.h"
#include "timer.h"
#include "util.h"

/* ODR asked for while fast, mHz: the drivers round it up (50 or 52 Hz). */
#define LID_FADE_FAST_ODR_MHZ 50000

static struct lid_fade_window window;
static struct lid_fade_tracker tracker = LID_FADE_TRACKER_INIT;
/* Rate of the sensors, as last applied. */
static bool fast;

static const int fade_sensors[] = {
	CONFIG_LID_ANGLE_SENSOR_LID,
	CONFIG_LID_ANGLE_SENSOR_BASE,
};

/*
 * Board configs of those sensors, saved at the first switch to fast: the lid
 * sensor is chosen at HOOK_INIT (BMA253 or BMA422), after which they are
 * fixed.
 */
static struct ec_rates {
	uint32_t odr;
	uint32_t ec_rate;
} saved[ARRAY_SIZE(fade_sensors)][2];
static bool saved_ok;

static const enum sensor_config ec_configs[] = {
	SENSOR_CONFIG_EC_S0,
	SENSOR_CONFIG_EC_S3,
};

static void save_rates(void)
{
	int i, c;

	for (i = 0; i < ARRAY_SIZE(fade_sensors); i++) {
		struct motion_sensor_t *s = &motion_sensors[fade_sensors[i]];

		for (c = 0; c < ARRAY_SIZE(ec_configs); c++) {
			saved[i][c].odr = s->config[ec_configs[c]].odr;
			saved[i][c].ec_rate = s->config[ec_configs[c]].ec_rate;
		}
	}
	saved_ok = true;
}

/* Board rates of the lid angle sensors, or about 50 Hz. */
static void apply_rates(bool to_fast)
{
	int i, c;

	if (!saved_ok)
		save_rates();
	for (i = 0; i < ARRAY_SIZE(fade_sensors); i++) {
		struct motion_sensor_t *s = &motion_sensors[fade_sensors[i]];

		for (c = 0; c < ARRAY_SIZE(ec_configs); c++) {
			struct motion_data_t *cfg = &s->config[ec_configs[c]];
			const struct ec_rates *b = &saved[i][c];

			if (!to_fast) {
				cfg->odr = b->odr;
				cfg->ec_rate = b->ec_rate;
				continue;
			}
			cfg->odr = MAX(BASE_ODR(b->odr),
				       LID_FADE_FAST_ODR_MHZ) |
				   ROUND_UP_FLAG;
			cfg->ec_rate =
				b->ec_rate ?
					MIN(b->ec_rate,
					    LID_FADE_FAST_RATE_MS * MSEC) :
					0;
		}
		motion_sense_request_odr_change(s);
	}
}

/* Runs in the motion sense task, after each lid angle calculation. */
void board_lid_fade_angle(int fade_angle)
{
	bool fade;
	bool want;
	int factor = lid_fade_track(&tracker, fade_angle, get_time().val,
				    &fade);

	kblight_fade_set_lid_factor(factor, fade);

	want = lid_fade_fast(
		fast, fade_angle, lid_is_open(),
		chipset_in_or_transitioning_to_state(CHIPSET_STATE_ON),
		window.open);
	if (want != fast) {
		fast = want;
		apply_rates(fast);
	}
}

static void lid_fade_window_end(void);
DECLARE_DEFERRED(lid_fade_window_end);

static void lid_fade_window_end(void)
{
	if (!lid_fade_window_step(&window, LID_FADE_EV_TICK, get_time().val))
		kblight_fade_allow_suspended(false);
}

/*
 * Before kblight_lid_change (HOOK_PRIO_DEFAULT): the window must be open when
 * it asks for the backlight.
 */
static void lid_fade_lid_change(void)
{
	uint64_t now = get_time().val;

	if (!lid_is_open()) {
		lid_fade_window_step(&window, LID_FADE_EV_LID_CLOSE, now);
		hook_call_deferred(&lid_fade_window_end_data, -1);
		kblight_fade_allow_suspended(false);
		return;
	}
	if (!chipset_in_state(CHIPSET_STATE_ANY_SUSPEND))
		return;
	lid_fade_window_step(&window, LID_FADE_EV_LID_OPEN_S3, now);
	kblight_fade_allow_suspended(true);
	hook_call_deferred(&lid_fade_window_end_data,
			   LID_FADE_S3_WINDOW_MS * MSEC);
}
DECLARE_HOOK(HOOK_LID_CHANGE, lid_fade_lid_change, HOOK_PRIO_DEFAULT - 1);

static void lid_fade_resume(void)
{
	lid_fade_window_step(&window, LID_FADE_EV_RESUME, get_time().val);
	hook_call_deferred(&lid_fade_window_end_data, -1);
	kblight_fade_allow_suspended(false);
}
DECLARE_HOOK(HOOK_CHIPSET_RESUME, lid_fade_resume, HOOK_PRIO_DEFAULT - 1);
