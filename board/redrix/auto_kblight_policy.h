/* Copyright 2026 The ChromiumOS Authors
 * Use of this source code is governed by a BSD-style license that can be
 * found in the LICENSE file.
 *
 * Automatic brightness of Redrix decided in the EC, without any EC
 * dependency so that it can be tested on the host (test/redrix_auto_kblight.c).
 * The rules are the ones the Adaptive Brightness extension applies today
 * (docs/35-luminosite-auto.md), moved here so that they hold without a
 * session (greeter, lock screen, a frozen Shell):
 *
 *  - Light tiers. Each tier is a range of lux with the screen brightness the
 *    tier asks for and whether the keyboard backlight may be lit in it. The
 *    ranges overlap on purpose: the tier is left only when the light is out
 *    of its own range, which is the hysteresis (BucketMapper.js of the
 *    extension does the same). Out of every range: the closest one.
 *  - The keyboard follows the INVERSE of the screen brightness S (percent
 *    of the screen the session shows): 105 - 3 S, bounded to 0..100 (the
 *    line through screen 15 % = keyboard 60 % and screen 25 % = 30 %, the
 *    two points of the old fixed behaviour), then
 *    taken to one of AUTO_KBLIGHT_LEVELS perceived levels (0, 1, 2, 3, 4, 6,
 *    8, 10 ... 100 %, about 1.2 times the light of the one below from 10 % up,
 *    1 % apart under it). That is where the quick settings slider starts.
 *  - The user's choice is an ABSOLUTE level (0..20): the slider's notch n is
 *    level n whatever the screen or the light. It replaces the line until the
 *    session ends it (EC reset, suspend, the room going from dark to lit or
 *    back, mode off); it also lights the keyboard in a tier that forbids it.
 *    Idle, tablet mode and the fade still apply to it.
 *  - Off in a tier that does not allow the keyboard (unless the user chose), and after IDLE_S
 *    seconds without a key; the first key lights it again.
 *  - Off while the screen is folded back (tablet mode), whatever the light,
 *    the keys and the user's level say: the model is powerd's
 *    KeyboardBacklightController::UpdateState, which gives 0 as soon as
 *    tablet_mode_ is ON, before any user activity is looked at.
 *  - Picking the laptop up or moving it lights it again too, but only from
 *    the idle-off state of a tier that allows the keyboard
 *    (auto_kblight_motion_relights()): the light thresholds are the tiers',
 *    nothing is repeated for the motion.
 */

#ifndef __CROS_EC_REDRIX_AUTO_KBLIGHT_POLICY_H
#define __CROS_EC_REDRIX_AUTO_KBLIGHT_POLICY_H

#include <stdbool.h>
#include <stdint.h>

#define AUTO_KBLIGHT_TIERS 5
#define AUTO_KBLIGHT_LEVELS 21
/* No user's choice: the policy decides the level. */
#define AUTO_KBLIGHT_LEVEL_NONE 0xFF
/* The screen brightness the session has not told yet. */
#define AUTO_KBLIGHT_SCREEN_UNKNOWN 0xFF
/*
 * Stillness the base must show before a move relights the keyboard. The idle
 * delay is 10 s by default: a laptop put down is armed before the light goes
 * out, and typing, a knock or a vehicle (never still) do not relight it.
 */
#define AUTO_KBLIGHT_MOTION_STILL_MS 5000

struct auto_kblight_tier {
	uint16_t min_lux;
	uint16_t max_lux;
	uint8_t screen_pct; /* what this tier asks of the screen */
	uint8_t keyboard; /* 1: the keyboard backlight may be lit */
};

/* Index of the tier for this light, `cur` being the tier now (hysteresis). */
static inline int auto_kblight_tier_find(const struct auto_kblight_tier *t,
					 int n, int cur, uint32_t lux)
{
	int i, best = 0;
	uint32_t best_d = 0xFFFFFFFF;

	if (cur >= 0 && cur < n && lux >= t[cur].min_lux &&
	    lux <= t[cur].max_lux)
		return cur;
	for (i = 0; i < n; i++) {
		uint32_t d;

		if (lux >= t[i].min_lux && lux <= t[i].max_lux)
			return i;
		d = lux < t[i].min_lux ? t[i].min_lux - lux : lux - t[i].max_lux;
		if (d < best_d) {
			best_d = d;
			best = i;
		}
	}
	return best;
}

/* Duty (percent) of each level, level 0 being off: the host command takes whole percents, so the dim end is 1 % apart. */
static const uint8_t auto_kblight_levels[AUTO_KBLIGHT_LEVELS] = {
	0, 1, 2, 3, 4, 6, 8, 10, 13, 16, 20, 25, 30, 36, 43, 51, 60, 69, 79, 89, 100
};

/* The level (index into auto_kblight_levels) nearest to the line the screen brightness gives. */
static inline int auto_kblight_line_level(int screen_pct)
{
	int v = 105 - 3 * screen_pct;
	int i = 0;

	v = v < 0 ? 0 : v > 100 ? 100 : v;
	/* The midpoint goes to the brighter level. */
	while (i < AUTO_KBLIGHT_LEVELS - 1 &&
	       2 * v >= auto_kblight_levels[i] + auto_kblight_levels[i + 1])
		i++;
	return i;
}

/* Whether `choice` is the user's level (0..LEVELS-1) and not "no choice". */
static inline bool auto_kblight_choice_set(int choice)
{
	return choice >= 0 && choice < AUTO_KBLIGHT_LEVELS;
}

/*
 * May the keyboard be lit in this tier? The tier says so, or the user chose a
 * level: a choice holds in a lit room too, whatever the room does
 * (auto_kblight_choice_after() says what ends it).
 */
static inline bool auto_kblight_lit_allowed(const struct auto_kblight_tier *tier,
					    int choice)
{
	return tier->keyboard || auto_kblight_choice_set(choice);
}

/*
 * The level (0..LEVELS-1) the quick settings slider shows: the user's choice,
 * else the line of the screen brightness while the tier allows the keyboard,
 * else 0. Idle and posture are not looked at: they dim the light, not the slider.
 */
static inline int auto_kblight_shown_level(const struct auto_kblight_tier *tier,
					   int screen_pct, int choice)
{
	if (auto_kblight_choice_set(choice))
		return choice;
	if (!tier->keyboard)
		return 0;
	if (screen_pct == AUTO_KBLIGHT_SCREEN_UNKNOWN)
		screen_pct = tier->screen_pct;
	return auto_kblight_line_level(screen_pct);
}

/*
 * What ends the user's choice (docs/54). A choice is held by the EC, and
 * nothing but these events takes it back: it must not follow the room (user,
 * 2026-12-06: turning a lamp on or off does not move the slider the user set).
 * LEVEL_SET 255 also ends it, by writing AUTO_KBLIGHT_LEVEL_NONE itself.
 * Idle and the folded posture dim the light, they never reach this function.
 */
enum auto_kblight_choice_event {
	AUTO_KBLIGHT_EV_ROOM, /* the room flipped between dark and lit */
	AUTO_KBLIGHT_EV_SUSPEND, /* the AP suspends (lid closed included) */
	AUTO_KBLIGHT_EV_RESUME,
	AUTO_KBLIGHT_EV_MODE, /* the mode is switched on, off or sent again */
};

static inline int auto_kblight_choice_after(enum auto_kblight_choice_event ev,
					    int choice)
{
	return ev == AUTO_KBLIGHT_EV_ROOM ? choice : AUTO_KBLIGHT_LEVEL_NONE;
}

/* True once IDLE_S seconds have passed without a key (0: never). */
static inline bool auto_kblight_idle(uint32_t since_key_ms, uint32_t idle_s)
{
	return idle_s && since_key_ms >= idle_s * 1000;
}

/*
 * Whether a movement of the laptop should light the keyboard: it is off only
 * because of the idle delay, in a tier where the policy would have it lit
 * (ambient light low enough). A move while it is lit changes nothing (it is
 * not a key: it does not hold the light on); in a bright tier the policy
 * keeps it off whatever happens.
 */
static inline bool auto_kblight_motion_relights(const struct auto_kblight_tier *tier,
						int choice,
						uint32_t since_key_ms,
						uint32_t idle_s)
{
	return auto_kblight_lit_allowed(tier, choice) &&
	       auto_kblight_idle(since_key_ms, idle_s);
}

/*
 * What the keyboard backlight should show now.
 *
 * @param screen_pct	the screen brightness the session reported, or
 *			AUTO_KBLIGHT_SCREEN_UNKNOWN: the tier's own
 * @param choice	the user's level (0..LEVELS-1) or AUTO_KBLIGHT_LEVEL_NONE
 * @param since_key_ms	time since the last key
 * @param idle_s		seconds of no key before it goes off, 0: never
 */
static inline int auto_kblight_target(const struct auto_kblight_tier *tier,
				      int screen_pct, int choice,
				      uint32_t since_key_ms, uint32_t idle_s)
{
	if (!auto_kblight_lit_allowed(tier, choice) ||
	    auto_kblight_idle(since_key_ms, idle_s))
		return 0;
	return auto_kblight_levels[auto_kblight_shown_level(tier, screen_pct,
							    choice)];
}

/* The target once the posture is taken into account: nothing lights the keyboard in tablet mode. */
static inline int auto_kblight_target_in_posture(int target, bool tablet)
{
	return tablet ? 0 : target;
}

#endif /* __CROS_EC_REDRIX_AUTO_KBLIGHT_POLICY_H */
