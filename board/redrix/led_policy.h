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
 * Power LED (PWM): on in S0, a slow breathing in suspend, off when off;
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
		break;
	case LED_PWRS_DISCHARGE:
	case LED_PWRS_DISCHARGE_FULL:
		if (ac) {
			/*
			 * A charge limit above the battery level lets the
			 * battery feed the system although power is present.
			 */
			r.color = LED_POLICY_WHITE;
		} else if (percent < LED_POLICY_LOW_BATTERY_PERCENT) {
			r.color = slow_on ? LED_POLICY_AMBER : LED_POLICY_OFF;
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
 * Breathing in suspend: one full cycle, its peak (~40 % duty) and the faint
 * glow it falls back to instead of going dark (see LED_POLICY_POWER_PWM_HZ).
 */
#define LED_POLICY_BREATH_PERIOD_MS 5000
#define LED_POLICY_BREATH_PEAK 630
#define LED_POLICY_BREATH_FLOOR 100
/*
 * While it only breathes, the LED task wakes the sleeping EC every
 * LED_POLICY_BREATH_TICK_MS (a fade still ticks every
 * LED_POLICY_POWER_TICK_MS). Each tick moves the breath by at most ~12 % of
 * its range, which the eye reads as continuous.
 */
#define LED_POLICY_BREATH_TICK_MS 200

/*
 * PWM frequency of the power LED, which runs from the 32 kHz clock so that it
 * keeps breathing while the EC sleeps: that clock gives 32768 / HZ duty steps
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

/*
 * Level the power LED aims at.
 *
 * @param mode		chipset state
 * @param ms_in_mode	time spent in this mode; breathing starts at its
 *			peak so that S0 fades straight into it
 */
static inline int led_policy_power_target(enum led_policy_power_mode mode,
					  uint32_t ms_in_mode)
{
	const uint32_t half = LED_POLICY_BREATH_PERIOD_MS / 2;
	uint32_t phase;
	int32_t p, s;

	switch (mode) {
	case LED_POLICY_POWER_ON:
		return LED_POLICY_LEVEL_MAX;
	case LED_POLICY_POWER_SUSPEND:
		phase = (ms_in_mode % LED_POLICY_BREATH_PERIOD_MS + half) %
			LED_POLICY_BREATH_PERIOD_MS;
		/* Triangle 0..1000..0, starting at its top. */
		p = phase < half ? phase * 1000 / half :
				   (LED_POLICY_BREATH_PERIOD_MS - phase) *
					   1000 / half;
		/* Smoothstep: no sharp turn at either end of the breath. */
		s = p * p / 1000 * (3000 - 2 * p) / 1000;
		return LED_POLICY_BREATH_FLOOR +
		       s * (LED_POLICY_BREATH_PEAK - LED_POLICY_BREATH_FLOOR) /
			       1000;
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
