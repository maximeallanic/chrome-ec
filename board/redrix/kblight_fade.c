/* Copyright 2026 The ChromiumOS Authors
 * Use of this source code is governed by a BSD-style license that can be
 * found in the LICENSE file.
 *
 * Keyboard backlight of Redrix: the PWM driver of common/pwm_kblight.c, with
 * every change of brightness played as a fade (led_policy.h), whoever asks
 * for it: the AP through the host command, resume, suspend, the lid. The usual
 * fade lasts LED_POLICY_KBLIGHT_FADE_MS whatever the levels (the one that
 * takes a slow step, the keyboard going out by itself, keeps its 2 s). The
 * lid fade (lid_fade.c) dims that level by the lid angle; its changes are
 * followed at once, not faded, so that the light keeps up with the lid.
 *
 * Folded back (tablet mode) the level aimed at is 0 whoever owns the level (the
 * host, the automatic backlight, the lid fade's S3 window): the fade-out is the
 * usual one, nothing lights it until the screen is unfolded, and then it fades
 * back to the level asked for (powerd does the same: KeyboardBacklightController
 * gives 0 in tablet mode before anything else).
 *
 * Deep sleep (allowed once the AP is suspended or off) stops this PWM's clock
 * wherever the duty is, so the EC stays out of it while a fade runs.
 */

#include "chipset.h"
#include "common.h"
#include "hooks.h"
#include "kblight_fade.h"
#include "keyboard_backlight.h"
#include "led_policy.h"
#include "lid_fade.h"
#include "pwm.h"
#include "system.h"
#include "tablet_mode.h"

/* Level the backlight is fading toward while enabled. */
static int target;
/* Level shown now. */
static int level;
/* Enable state asked for; the PWM stays on until a fade out is over. */
static bool enabled;
/* A tick is scheduled: a new request joins the running fade. */
static bool ticking;
/* Lid fade factor of the target, and whether the next tick jumps to it. */
static int lid_factor = LID_FADE_FACTOR_MAX;
static bool follow;
/* The lid fade's S3 window: lit although the AP is suspended. */
static bool suspended_ok;
/* The automatic backlight owns the level: the host's is not applied. */
static bool auto_owner;
/* Level change per tick of the slow fade out, 0: the usual fade. */
static int slow_step;
/* The usual fade (constant duration). */
static struct led_policy_timed_fade fade = LED_POLICY_TIMED_FADE_INIT;

static void kblight_fade_tick(void);
DECLARE_DEFERRED(kblight_fade_tick);

static void kblight_fade_tick(void)
{
	int aim = enabled && !tablet_get_mode() ?
			  lid_fade_level(target, lid_factor) :
			  0;

	if (follow)
		level = aim;
	else if (slow_step && aim == 0)
		level = led_policy_power_step_down(level, aim, slow_step);
	else
		level = led_policy_timed_fade_tick(&fade, level, aim);
	follow = false;
	pwm_set_raw_duty(PWM_CH_KBLIGHT, led_policy_power_duty(level));
	if (level != aim) {
		ticking = true;
		disable_sleep(SLEEP_MASK_PWM);
		hook_call_deferred(&kblight_fade_tick_data,
				   LED_POLICY_POWER_TICK_MS * MSEC);
		return;
	}
	ticking = false;
	slow_step = 0;
	fade.aim = -1;
	if (!enabled)
		pwm_enable(PWM_CH_KBLIGHT, 0);
	/* Lit in the S3 window: deep sleep would freeze the PWM. */
	if (enabled && suspended_ok) {
		disable_sleep(SLEEP_MASK_PWM);
		return;
	}
	enable_sleep(SLEEP_MASK_PWM);
}

static void kblight_fade_kick(void)
{
	if (ticking)
		return;
	ticking = true;
	hook_call_deferred(&kblight_fade_tick_data, 0);
}

static void kblight_fade_tablet_change(void)
{
	kblight_fade_kick();
}
DECLARE_HOOK(HOOK_TABLET_MODE_CHANGE, kblight_fade_tablet_change,
	     HOOK_PRIO_DEFAULT);

static int kblight_fade_init(void)
{
	enabled = false;
	ticking = false;
	target = 0;
	level = 0;
	pwm_set_raw_duty(PWM_CH_KBLIGHT, 0);
	pwm_enable(PWM_CH_KBLIGHT, 0);
	return EC_SUCCESS;
}

static int kblight_fade_set(int percent)
{
	if (auto_owner)
		return EC_SUCCESS;
	target = led_policy_level_from_percent(percent);
	kblight_fade_kick();
	return EC_SUCCESS;
}

void kblight_fade_set_auto(int percent)
{
	int next;

	auto_owner = percent >= 0;
	/* Given back: the level the host asked for last (common/keyboard_backlight.c). */
	next = led_policy_level_from_percent(auto_owner ? percent :
							  kblight_get());
	/*
	 * Going out by itself (idle, bright room): over LED_POLICY_SLOW_FADE_MS
	 * from the level shown now. Fixed when the fall starts: the automatic
	 * backlight repeats its target every tick. Any other change, a rise
	 * included (the first key), uses the quick fade.
	 */
	if (auto_owner && next == 0 && target != 0 && level > 0)
		slow_step = led_policy_slow_step(level);
	else if (next != 0)
		slow_step = 0;
	target = next;
	kblight_fade_kick();
}

static int kblight_fade_enable(int enable)
{
	/*
	 * Only the running AP lights it (boot, resume and lid changes all
	 * come back through the host command then): lit while the AP sleeps,
	 * deep sleep would freeze the PWM, or the sleep mask would drain the
	 * battery. The lid hook can ask for it in S3.
	 *
	 * HOOK_CHIPSET_RESUME runs in POWER_S3S0, where chipset_in_state(ON)
	 * is still false: ask for the state the chipset is in or heading to
	 * (true in S0 and S3S0, false in S3 and S0S3).
	 *
	 * The exception is the lid fade's S3 window (lid opened in S3, until
	 * the AP is back, at most LID_FADE_S3_WINDOW_MS).
	 */
	if (enable && !suspended_ok &&
	    !chipset_in_or_transitioning_to_state(CHIPSET_STATE_ON))
		enable = 0;
	if (enable && !pwm_get_enabled(PWM_CH_KBLIGHT)) {
		/* Off until now: fade in from black. */
		level = 0;
		fade.aim = -1;
		pwm_set_raw_duty(PWM_CH_KBLIGHT, 0);
		pwm_enable(PWM_CH_KBLIGHT, 1);
	}
	enabled = enable;
	kblight_fade_kick();
	return EC_SUCCESS;
}

/*
 * Called from the motion sense task, which preempts the hook task: a tick
 * running there may have read the old factor and be about to stop, so the
 * tick is always scheduled again rather than joined (kblight_fade_kick()).
 */
void kblight_fade_set_lid_factor(int factor, bool fade)
{
	if (factor == lid_factor)
		return;
	lid_factor = factor;
	/*
	 * Off and at rest (lid closed in S3: the angle jitters near the zero):
	 * only recorded, so that no tick wakes the EC; the next enable fades
	 * toward the dimmed level.
	 */
	if (!enabled && !ticking)
		return;
	if (!fade)
		follow = true;
	ticking = true;
	hook_call_deferred(&kblight_fade_tick_data, 0);
}

void kblight_fade_allow_suspended(bool allow)
{
	/*
	 * No change, no tick: with the lid closed in S3 nothing here may touch
	 * the PWM or wake the EC (lid_fade_resume() and every lid close call
	 * this with the window already closed).
	 */
	if (allow == suspended_ok)
		return;
	suspended_ok = allow;
	/* The window is over without the AP: off, in a fade. */
	if (!allow && enabled &&
	    !chipset_in_or_transitioning_to_state(CHIPSET_STATE_ON))
		enabled = false;
	kblight_fade_kick();
}

/* The state asked for, not the PWM's: it stays on during a fade out. */
static int kblight_fade_get_enabled(void)
{
	return enabled;
}

static const struct kblight_drv kblight_fade = {
	.init = kblight_fade_init,
	.set = kblight_fade_set,
	.enable = kblight_fade_enable,
	.get_enabled = kblight_fade_get_enabled,
};

/* Called by common/keyboard_backlight.c right after it registers the PWM. */
void board_kblight_init(void)
{
	kblight_register(&kblight_fade);
}
