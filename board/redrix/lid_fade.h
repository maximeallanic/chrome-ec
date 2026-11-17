/* Copyright 2026 The ChromiumOS Authors
 * Use of this source code is governed by a BSD-style license that can be
 * found in the LICENSE file.
 *
 * Lid fade of Redrix, without any EC dependency so that it can be tested on
 * the host (test/redrix_lid_fade.c): between LID_FADE_FULL_DEG and the lid
 * switch, the keyboard backlight follows the lid angle, from the level asked
 * for down to black, linear in perceived lightness (the led_policy level).
 *
 * When the lid opens in S3, the EC lights the keyboard before the AP is back:
 * a window that the resume, the lid closing again or LID_FADE_S3_WINDOW_MS
 * ends, so that a lid opened a crack never keeps the EC out of deep sleep.
 */

#ifndef __CROS_EC_REDRIX_LID_FADE_H
#define __CROS_EC_REDRIX_LID_FADE_H

#include "ec_commands.h"
#include "led_policy.h"

#include <stdbool.h>
#include <stdint.h>

/* At and above this angle, the level asked for. */
#define LID_FADE_FULL_DEG 45
/*
 * Black at and below this angle: a few degrees above the lid switch, so that
 * the EC's cut at the switch (backlight_lid.c, kblight_lid_change) is never
 * seen.
 *
 * PROVISIONAL (3 is a guess): replace it by the Hall measurement of
 * post-install/lid-fade/measure-lid.py (docs/52-fondu-capot.md) plus a few
 * degrees of margin. This is the only place in the EC; the Shell has its own
 * ZERO_DEG in m3e-motion's lid-fade-math.js, which must get the same value.
 */
#define LID_FADE_ZERO_DEG 3
/* Factor of the level asked for, 0 .. LID_FADE_FACTOR_MAX. */
#define LID_FADE_FACTOR_MAX 1000
/* Below this angle the motion sensors run fast (LID_FADE_FAST_RATE_MS). */
#define LID_FADE_FAST_BELOW_DEG 60
/* Hysteresis of the fast/slow switch, in degrees. */
#define LID_FADE_FAST_HYS_DEG 5
#define LID_FADE_FAST_RATE_MS 20
#define LID_FADE_S3_WINDOW_MS 3000

/*
 * Factor of the level for a lid angle in degrees (LID_ANGLE_UNRELIABLE, a
 * tablet or tent angle, or no angle: no dimming).
 */
static inline int lid_fade_factor(int angle_deg)
{
	if (angle_deg < 0 || angle_deg > 180 || angle_deg >= LID_FADE_FULL_DEG)
		return LID_FADE_FACTOR_MAX;
	if (angle_deg <= LID_FADE_ZERO_DEG)
		return 0;
	return (angle_deg - LID_FADE_ZERO_DEG) * LID_FADE_FACTOR_MAX /
	       (LID_FADE_FULL_DEG - LID_FADE_ZERO_DEG);
}

/* A led_policy level (perceived lightness) dimmed by a factor. */
static inline int lid_fade_level(int level, int factor)
{
	return level * factor / LID_FADE_FACTOR_MAX;
}

struct lid_fade_window {
	bool open;
	uint64_t opened_us;
};

enum lid_fade_event {
	LID_FADE_EV_LID_OPEN_S3,
	LID_FADE_EV_RESUME,
	LID_FADE_EV_LID_CLOSE,
	LID_FADE_EV_TICK,
};

/* Whether the S3 window is open after the event at now_us. */
static inline bool lid_fade_window_step(struct lid_fade_window *w,
					enum lid_fade_event ev, uint64_t now_us)
{
	switch (ev) {
	case LID_FADE_EV_LID_OPEN_S3:
		w->open = true;
		w->opened_us = now_us;
		break;
	case LID_FADE_EV_RESUME:
	case LID_FADE_EV_LID_CLOSE:
		w->open = false;
		break;
	case LID_FADE_EV_TICK:
		if (w->open &&
		    now_us - w->opened_us >= LID_FADE_S3_WINDOW_MS * 1000ULL)
			w->open = false;
		break;
	}
	return w->open;
}

/*
 * Whether the motion sensors run fast: lid open and either the S3 window
 * open, or the AP on and the lid below LID_FADE_FAST_BELOW_DEG (with a
 * hysteresis). An unreliable angle keeps the current rate.
 */
static inline bool lid_fade_fast(bool was_fast, int angle_deg, bool lid_open,
				 bool ap_on, bool window)
{
	if (!lid_open)
		return false;
	if (window)
		return true;
	if (!ap_on)
		return false;
	if (angle_deg == LID_ANGLE_UNRELIABLE)
		return was_fast;
	if (was_fast)
		return angle_deg < LID_FADE_FAST_BELOW_DEG + LID_FADE_FAST_HYS_DEG;
	return angle_deg < LID_FADE_FAST_BELOW_DEG;
}

/*
 * An unreliable angle (device held on its side, hinge along gravity) keeps
 * the last factor for this long, then the level goes back to full in a fade.
 */
#define LID_FADE_UNRELIABLE_HOLD_MS 1000

struct lid_fade_tracker {
	int factor;
	bool held;
	uint64_t held_since_us;
};

#define LID_FADE_TRACKER_INIT { .factor = LID_FADE_FACTOR_MAX }

/*
 * The factor for an angle at now_us; *fade is true when the change should be
 * played as a fade rather than followed (the end of a hold).
 */
static inline int lid_fade_track(struct lid_fade_tracker *t, int angle_deg,
				 uint64_t now_us, bool *fade)
{
	*fade = false;
	if (angle_deg != LID_ANGLE_UNRELIABLE) {
		t->held = false;
		t->factor = lid_fade_factor(angle_deg);
		return t->factor;
	}
	if (!t->held) {
		t->held = true;
		t->held_since_us = now_us;
	}
	if (now_us - t->held_since_us >= LID_FADE_UNRELIABLE_HOLD_MS * 1000ULL &&
	    t->factor != LID_FADE_FACTOR_MAX) {
		*fade = true;
		t->factor = LID_FADE_FACTOR_MAX;
	}
	return t->factor;
}

#endif /* __CROS_EC_REDRIX_LID_FADE_H */
