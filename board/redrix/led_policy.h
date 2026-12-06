/* Copyright 2026 The ChromiumOS Authors
 * Use of this source code is governed by a BSD-style license that can be
 * found in the LICENSE file.
 *
 * LED policy of Redrix, without any EC dependency so that it can be tested
 * on the host (test/redrix_led_policy.c).
 *
 * Charge LEDs (GPIO only, no fade): amber while charging, white while
 * external power holds the battery without charging it (full, or a charge
 * limit), off on battery. Blinking is kept for what needs attention: a low
 * battery (amber, 1 s on / 1 s off) and a charger error (amber, 0.5 s).
 *
 * Meanings added with the session's help (docs/54 item 10), all on the same
 * steady/blink grammar and none of them touching the power LED:
 *  - a low battery blinks amber on both ports in every chipset state, off
 *    included (the EC is awake in S5/G3 until it hibernates), and a critical
 *    one (under 5 %, the EC shuts the machine down at 3 %) blinks twice as fast;
 *  - a complete charge (plugged, not charging, 95 % or more) is white on BOTH
 *    ports, whereas a battery held by the 75-80 % band shows white on the
 *    active port only;
 *  - a notification the session left pending (host command 0x3E60, with a
 *    time to live so that a dead session cannot leave it for ever) is a white
 *    blip on both ports every 4 s, only while the chipset is not in S0 and
 *    never over an alert. It rides the 500 ms tick the LED task already has in
 *    every state: it adds no wake-up to the sleeping EC.
 *
 * Power LED (PWM): on in S0, a faint steady glow in suspend, off when off;
 * every change of level is a fade. The keyboard backlight (kblight_fade.c)
 * uses the same fade.
 */

#ifndef __CROS_EC_REDRIX_LED_POLICY_H
#define __CROS_EC_REDRIX_LED_POLICY_H

#include "charge_state.h"

#include <stdbool.h>
#include <stdint.h>

/* The battery LED logic runs every LED_POLICY_BATTERY_TICK_MS. */
#define LED_POLICY_BATTERY_TICK_MS 500
/* Below this charge, on battery, the charge LEDs blink amber. */
#define LED_POLICY_LOW_BATTERY_PERCENT 10
/* Below this one, twice as fast. */
#define LED_POLICY_CRITICAL_BATTERY_PERCENT 5
/* Plugged in and not charging at or above this: complete, both ports white. */
#define LED_POLICY_COMPLETE_PERCENT 95
/* A pending notification shows for one tick out of this many (4 s). */
#define LED_POLICY_NOTIFY_PERIOD_TICKS 8
/* Longest time to live the session may give a notification (s). */
#define LED_POLICY_NOTIFY_MAX_TTL_S 3600

enum led_policy_color {
	LED_POLICY_KEEP = 0, /* State in transition: leave the LEDs alone */
	LED_POLICY_OFF,
	LED_POLICY_AMBER,
	LED_POLICY_WHITE,
};

struct led_policy_battery {
	enum led_policy_color color;
	/* true: both ports show the color; false: the active port only. */
	bool all_ports;
};

/*
 * Color of the charge LEDs.
 *
 * @param state		charge state as led_pwr_get_state() reports it
 * @param ac		external power is present
 * @param percent	battery charge, 0-100
 * @param ticks		battery ticks elapsed (LED_POLICY_BATTERY_TICK_MS
 *			each), the time base of the blinking
 */
static inline struct led_policy_battery
led_policy_battery(enum led_pwr_state state, bool ac, int percent,
		   unsigned int ticks)
{
	struct led_policy_battery r = { LED_POLICY_KEEP, false };
	/* 1 s on, 1 s off. */
	bool slow_on = ticks % 4 < 2;
	/* 0.5 s on, 0.5 s off. */
	bool fast_on = ticks % 2 == 0;

	switch (state) {
	case LED_PWRS_ERROR:
		r.color = fast_on ? LED_POLICY_AMBER : LED_POLICY_OFF;
		r.all_ports = true;
		break;
	case LED_PWRS_CHARGE:
		/* Always shown when charging, even in suspend. */
		r.color = LED_POLICY_AMBER;
		break;
	case LED_PWRS_CHARGE_NEAR_FULL:
	case LED_PWRS_IDLE:
	case LED_PWRS_FORCED_IDLE:
		/* Plugged in, not charging: full or held by a charge limit. */
		r.color = LED_POLICY_WHITE;
		r.all_ports = percent >= LED_POLICY_COMPLETE_PERCENT;
		break;
	case LED_PWRS_DISCHARGE:
	case LED_PWRS_DISCHARGE_FULL:
		if (ac) {
			/*
			 * A charge limit above the battery level lets the
			 * battery feed the system although power is present.
			 */
			r.color = LED_POLICY_WHITE;
			r.all_ports = percent >= LED_POLICY_COMPLETE_PERCENT;
		} else if (percent < LED_POLICY_LOW_BATTERY_PERCENT) {
			bool on = percent < LED_POLICY_CRITICAL_BATTERY_PERCENT ?
					  fast_on :
					  slow_on;

			r.color = on ? LED_POLICY_AMBER : LED_POLICY_OFF;
			r.all_ports = true;
		} else {
			r.color = LED_POLICY_OFF;
			r.all_ports = true;
		}
		break;
	default:
		/* Init and re-init states: the charger is not settled yet. */
		break;
	}
	return r;
}

/* The charge LEDs blink for something that needs the user: no overlay on it. */
static inline bool led_policy_is_alert(enum led_pwr_state state, bool ac,
				       int percent)
{
	return state == LED_PWRS_ERROR ||
	       ((state == LED_PWRS_DISCHARGE ||
		 state == LED_PWRS_DISCHARGE_FULL) &&
		!ac && percent < LED_POLICY_LOW_BATTERY_PERCENT);
}

/*
 * led_policy_battery() with a pending notification overlaid: one white blip
 * on both ports every LED_POLICY_NOTIFY_PERIOD_TICKS, except over an alert
 * and while the charger is not settled.
 */
static inline struct led_policy_battery
led_policy_battery_notify(enum led_pwr_state state, bool ac, int percent,
			  unsigned int ticks, bool notify)
{
	struct led_policy_battery r = led_policy_battery(state, ac, percent,
							 ticks);

	if (notify && r.color != LED_POLICY_KEEP &&
	    !led_policy_is_alert(state, ac, percent) &&
	    ticks % LED_POLICY_NOTIFY_PERIOD_TICKS == 0) {
		r.color = LED_POLICY_WHITE;
		r.all_ports = true;
	}
	return r;
}

/*
 * A notification left until @until_s (seconds of EC time, 0: none) is
 * pending at @now_s. Wrapping-safe.
 */
static inline bool led_policy_notify_pending(uint32_t until_s, uint32_t now_s)
{
	return until_s != 0 && (int32_t)(until_s - now_s) > 0;
}

/*
 * Power LED levels are perceptual (lightness), 0 to LED_POLICY_LEVEL_MAX;
 * led_policy_power_duty() turns one into a PWM duty.
 */
#define LED_POLICY_LEVEL_MAX 1000
/* The power LED is updated every LED_POLICY_POWER_TICK_MS. */
#define LED_POLICY_POWER_TICK_MS 50
/* A fade from off to full (or back) takes LED_POLICY_FADE_MS. */
#define LED_POLICY_FADE_MS 400
/*
 * Level in suspend: a faint, steady glow (9 % duty). Steady on purpose: the
 * LED breathed here once, the LED task waking the sleeping EC five times a
 * second to rewrite the duty, and with the lid closed (the only case where
 * the EC really reaches deep sleep in S3, keyboard scanning being off) the EC
 * then reset on its watchdog when the lid opened. A fixed duty needs no wake
 * and no register write while the AP sleeps.
 */
#define LED_POLICY_SUSPEND_LEVEL 300

/*
 * PWM frequency of the power LED, which runs from the 32 kHz clock so that it
 * stays lit while the EC sleeps: that clock gives 32768 / HZ duty steps
 * (the prescaler stays at 1 up to 0xffff steps). 150 Hz leaves 218 steps and
 * no visible flicker; the 300 Hz used before left 109, of which the lowest 67
 * levels all rounded to a dark LED and the first lit ones doubled in
 * brightness from one step to the next.
 */
#define LED_POLICY_POWER_PWM_HZ 150
#define LED_POLICY_POWER_PWM_STEPS (32768 / LED_POLICY_POWER_PWM_HZ)

/* Largest level change in one power tick. */
#define LED_POLICY_FADE_STEP                                \
	((LED_POLICY_LEVEL_MAX * LED_POLICY_POWER_TICK_MS + \
	  LED_POLICY_FADE_MS - 1) /                         \
	 LED_POLICY_FADE_MS)

enum led_policy_power_mode {
	LED_POLICY_POWER_OFF = 0,
	LED_POLICY_POWER_ON,
	LED_POLICY_POWER_SUSPEND,
};

/* Level the power LED aims at in the chipset state @mode. */
static inline int led_policy_power_target(enum led_policy_power_mode mode)
{
	switch (mode) {
	case LED_POLICY_POWER_ON:
		return LED_POLICY_LEVEL_MAX;
	case LED_POLICY_POWER_SUSPEND:
		return LED_POLICY_SUSPEND_LEVEL;
	default:
		return 0;
	}
}

/* Move @level toward @target by at most one fade step. */
static inline int led_policy_power_step(int level, int target)
{
	if (target > level + LED_POLICY_FADE_STEP)
		return level + LED_POLICY_FADE_STEP;
	if (target < level - LED_POLICY_FADE_STEP)
		return level - LED_POLICY_FADE_STEP;
	return target;
}

/*
 * The keyboard backlight's quick fade lasts the same whatever the levels it
 * goes between (user, 2026-12-06): the level change per tick is the distance
 * left over the ticks left, so a fade from 1 % to off is as visible as one from
 * 100 %. The power LED keeps the constant-rate fade above (LED_POLICY_FADE_MS).
 */
#define LED_POLICY_KBLIGHT_FADE_MS 300
#define LED_POLICY_KBLIGHT_FADE_TICKS \
	(LED_POLICY_KBLIGHT_FADE_MS / LED_POLICY_POWER_TICK_MS)

/* Move @level toward @target, to arrive in @ticks_left ticks (1 or less: now). */
static inline int led_policy_timed_step(int level, int target, int ticks_left)
{
	int delta = target - level;
	int dist = delta < 0 ? -delta : delta;
	int step;

	if (ticks_left <= 1 || dist == 0)
		return target;
	step = (dist + ticks_left - 1) / ticks_left;
	return delta < 0 ? level - step : level + step;
}

/* A running quick fade: the level it aims at (-1: none running) and the ticks it has left. */
struct led_policy_timed_fade {
	int aim;
	int left;
};

#define LED_POLICY_TIMED_FADE_INIT { .aim = -1, .left = 0 }

/* One tick of the quick fade toward @aim; a new aim starts the clock again. */
static inline int led_policy_timed_fade_tick(struct led_policy_timed_fade *f,
					     int level, int aim)
{
	if (aim != f->aim) {
		f->aim = aim;
		f->left = LED_POLICY_KBLIGHT_FADE_TICKS;
	}
	level = led_policy_timed_step(level, aim, f->left);
	if (f->left > 0)
		f->left--;
	return level;
}

/*
 * The keyboard backlight going out on its own (idle, or enough light around)
 * fades slowly, whatever its level: powerd of ChromeOS animates such a change
 * over kSlowBacklightTransition = 2 s, against kFastBacklightTransition =
 * 200 ms for the fade in on activity.
 */
#define LED_POLICY_SLOW_FADE_MS 2000

/* Level change per power tick that takes @level to 0 in LED_POLICY_SLOW_FADE_MS. */
static inline int led_policy_slow_step(int level)
{
	int step = (level * LED_POLICY_POWER_TICK_MS + LED_POLICY_SLOW_FADE_MS -
		    1) / LED_POLICY_SLOW_FADE_MS;

	return step < 1 ? 1 : step;
}

/* Like led_policy_power_step(), going down by @down_step at most. */
static inline int led_policy_power_step_down(int level, int target,
					     int down_step)
{
	if (target < level - down_step)
		return level - down_step;
	return led_policy_power_step(level, target);
}

/*
 * PWM duty (0-0xffff, as pwm_set_raw_duty() takes it) giving a perceptual
 * @level: lightness goes roughly with the square root of the duty.
 */
static inline uint16_t led_policy_power_duty(int level)
{
	uint32_t l;

	if (level <= 0)
		return 0;
	l = level >= LED_POLICY_LEVEL_MAX ? LED_POLICY_LEVEL_MAX : level;
	/* l * l / 16 <= 62500: times 0xffff still fits in 32 bits. */
	return l * l / 16 * 0xffffu /
	       (LED_POLICY_LEVEL_MAX * LED_POLICY_LEVEL_MAX / 16);
}

/*
 * Perceptual level of a PWM duty given in percent (the unit the keyboard
 * backlight host command uses): the inverse of led_policy_power_duty().
 */
static inline int led_policy_level_from_percent(int percent)
{
	uint32_t sq, root = 0, bit = 1u << 20;

	if (percent <= 0)
		return 0;
	if (percent >= 100)
		return LED_POLICY_LEVEL_MAX;
	/* Integer square root of percent * 10^4 (at most 10^6). */
	sq = (uint32_t)percent * 10000;
	while (bit > sq)
		bit >>= 2;
	while (bit) {
		if (sq >= root + bit) {
			sq -= root + bit;
			root = (root >> 1) + bit;
		} else {
			root >>= 1;
		}
		bit >>= 2;
	}
	return root;
}

#endif /* __CROS_EC_REDRIX_LED_POLICY_H */
