/* Copyright 2026 The ChromiumOS Authors
 * Use of this source code is governed by a BSD-style license that can be
 * found in the LICENSE file.
 *
 * Automatic keyboard backlight of Redrix, decided in the EC (docs/54 item 1,
 * auto_kblight_policy.h): light tiers from the ambient light sensor the EC
 * already samples in S0 (1 Hz), the keyboard following the inverse of the
 * screen, off after a pause in typing and back on the first key. Off until
 * the host enables it, and only in S0: the EC forgets the settings at every
 * reset and the session sends them again.
 *
 * A move of the laptop lights it again after the idle delay (the detector of
 * motion_wake.c, fed in S0 by motion_wake_ec.c), under the same tiers: see
 * auto_kblight_motion_relights() and docs/54.
 *
 * Folded back (tablet mode) the target is 0 and keys and pokes are ignored;
 * unfolding counts as a key (see auto_kblight_tablet_change()).
 *
 * While it is on, kblight_fade.c takes its target from here and ignores the
 * level the host asks for (gsd-power's dimming still reaches the enable).
 */

#include "atomic.h"
#include "auto_kblight.h"
#include "chipset.h"
#include "common.h"
#include "hooks.h"
#include "host_command.h"
#include "kblight_fade.h"
#include "keyboard_scan.h"
#include "motion_sense.h"
#include "tablet_mode.h"
#include "timer.h"
#include "util.h"

#define TICK_MS 500

static struct {
	bool enabled;
	bool active; /* enabled and the AP runs */
	uint8_t idle_s;
	uint8_t choice; /* the user's level, or AUTO_KBLIGHT_LEVEL_NONE */
	bool choice_room; /* the keyboard was allowed in the tier it was chosen in */
	uint8_t screen_pct;
	int8_t tier;
	int8_t target;
	uint32_t last_key_ms;
	bool motion_allowed; /* the session lets a move light the keyboard */
	uint8_t motion_count;
	struct auto_kblight_tier tiers[AUTO_KBLIGHT_TIERS];
} st = { .screen_pct = AUTO_KBLIGHT_SCREEN_UNKNOWN, .tier = -1, .target = -1,
	 .choice = AUTO_KBLIGHT_LEVEL_NONE, .motion_allowed = true };

/* Raised by the MOTIONSENSE task, consumed on the HOOKS task. */
static atomic_t motion_pending;

static uint32_t now_ms(void)
{
	return (uint32_t)(get_time().val / MSEC);
}

static uint16_t lux_now(void)
{
	return ec_motion_sensor_clamp_u16(motion_als_sensors[0]->xyz[X]);
}

static void auto_kblight_tick(void);
DECLARE_DEFERRED(auto_kblight_tick);

static void auto_kblight_tick(void)
{
	if (!st.active)
		return;
	st.tier = auto_kblight_tier_find(st.tiers, AUTO_KBLIGHT_TIERS, st.tier,
					 lux_now());
	/* The room changed from dark to lit or back: the choice was for the other one. */
	if (auto_kblight_choice_set(st.choice) &&
	    !auto_kblight_choice_outlives(st.choice_room,
					  st.tiers[st.tier].keyboard))
		st.choice = AUTO_KBLIGHT_LEVEL_NONE;
	st.target = auto_kblight_target_in_posture(
		auto_kblight_target(&st.tiers[st.tier], st.screen_pct,
				    st.choice, now_ms() - st.last_key_ms,
				    st.idle_s),
		tablet_get_mode());
	kblight_fade_set_auto(st.target);
	hook_call_deferred(&auto_kblight_tick_data, TICK_MS * MSEC);
}

static void auto_kblight_update(void)
{
	bool active = st.enabled && chipset_in_state(CHIPSET_STATE_ON);

	if (active == st.active) {
		if (active)
			hook_call_deferred(&auto_kblight_tick_data, 0);
		return;
	}
	st.active = active;
	st.choice = AUTO_KBLIGHT_LEVEL_NONE;
	if (active) {
		st.last_key_ms = now_ms();
		hook_call_deferred(&auto_kblight_tick_data, 0);
	} else {
		hook_call_deferred(&auto_kblight_tick_data, -1);
		st.target = -1;
		kblight_fade_set_auto(-1);
	}
}

void redrix_auto_kblight_activity(void)
{
	/* A key against the table, a poke, a motion: not a reason to light it. */
	if (!st.active || tablet_get_mode())
		return;
	st.last_key_ms = now_ms();
	/* From the idle-off state: light at once, not at the next tick. */
	if (st.target == 0)
		hook_call_deferred(&auto_kblight_tick_data, 0);
}

static void auto_kblight_motion_handle(void)
{
	if (!atomic_clear(&motion_pending) || !st.active || !st.motion_allowed ||
	    st.tier < 0)
		return;
	/* The tiers decide: bright room, or the light is on already: nothing. */
	if (!auto_kblight_motion_relights(&st.tiers[st.tier], st.choice,
					  now_ms() - st.last_key_ms, st.idle_s))
		return;
	st.motion_count++;
	redrix_auto_kblight_activity();
}
DECLARE_DEFERRED(auto_kblight_motion_handle);

/* MOTIONSENSE task: no more than a flag and a deferred call. */
void redrix_auto_kblight_motion(void)
{
	atomic_or(&motion_pending, 1);
	hook_call_deferred(&auto_kblight_motion_handle_data, 0);
}

/* The awake detector runs only while a move could light the keyboard. */
bool redrix_auto_kblight_motion_wanted(void)
{
	return st.active && st.motion_allowed && st.idle_s;
}

static void auto_kblight_tablet_change(void)
{
	if (!st.active)
		return;
	/* Unfolding resumes as after a key press: lit, then idle from now. */
	if (!tablet_get_mode())
		st.last_key_ms = now_ms();
	hook_call_deferred(&auto_kblight_tick_data, 0);
}
DECLARE_HOOK(HOOK_TABLET_MODE_CHANGE, auto_kblight_tablet_change,
	     HOOK_PRIO_DEFAULT);

static void auto_kblight_resume(void)
{
	/* HOOK_CHIPSET_RESUME runs in S3S0: the state is not ON yet. */
	if (st.enabled && !st.active) {
		st.active = true;
		st.choice = AUTO_KBLIGHT_LEVEL_NONE;
		st.last_key_ms = now_ms();
		hook_call_deferred(&auto_kblight_tick_data, 0);
	}
}
DECLARE_HOOK(HOOK_CHIPSET_RESUME, auto_kblight_resume, HOOK_PRIO_DEFAULT);

static void auto_kblight_suspend(void)
{
	/* Off: not a single call into the backlight driver. */
	if (!st.active)
		return;
	st.active = false;
	st.choice = AUTO_KBLIGHT_LEVEL_NONE;
	st.target = -1;
	hook_call_deferred(&auto_kblight_tick_data, -1);
	kblight_fade_set_auto(-1);
}
DECLARE_HOOK(HOOK_CHIPSET_SUSPEND, auto_kblight_suspend, HOOK_PRIO_DEFAULT);

static bool tiers_valid(const struct auto_kblight_tier *t)
{
	int i;

	for (i = 0; i < AUTO_KBLIGHT_TIERS; i++)
		if (t[i].min_lux > t[i].max_lux || t[i].screen_pct > 100)
			return false;
	return true;
}

static void fill_level(struct ec_response_redrix_auto_kblight_level *l)
{
	memset(l, 0, sizeof(*l));
	if (st.tier >= 0)
		l->level = auto_kblight_shown_level(&st.tiers[st.tier],
						    st.screen_pct, st.choice);
	if (auto_kblight_choice_set(st.choice))
		l->flags |= EC_REDRIX_AUTO_KBLIGHT_FLAG_CHOICE;
	if (st.active)
		l->flags |= EC_REDRIX_AUTO_KBLIGHT_FLAG_ACTIVE;
}

static enum ec_status host_auto_kblight_level(struct host_cmd_handler_args *args)
{
	const struct ec_params_redrix_auto_kblight *p = args->params;

	if (p->op == EC_REDRIX_AUTO_KBLIGHT_LEVEL_SET) {
		if (!st.enabled)
			return EC_RES_UNAVAILABLE;
		if (p->level != AUTO_KBLIGHT_LEVEL_NONE &&
		    !auto_kblight_choice_set(p->level))
			return EC_RES_INVALID_PARAM;
		if (st.tier < 0)
			st.tier = auto_kblight_tier_find(st.tiers,
							 AUTO_KBLIGHT_TIERS,
							 st.tier, lux_now());
		st.choice = p->level;
		st.choice_room = st.tiers[st.tier].keyboard;
		if (st.active)
			hook_call_deferred(&auto_kblight_tick_data, 0);
	}
	fill_level(args->response);
	args->response_size = sizeof(struct ec_response_redrix_auto_kblight_level);
	return EC_RES_SUCCESS;
}

static enum ec_status host_auto_kblight(struct host_cmd_handler_args *args)
{
	const struct ec_params_redrix_auto_kblight *p = args->params;
	struct ec_response_redrix_auto_kblight *r = args->response;

	if (p->op == EC_REDRIX_AUTO_KBLIGHT_LEVEL_SET ||
	    p->op == EC_REDRIX_AUTO_KBLIGHT_LEVEL_GET)
		return host_auto_kblight_level(args);
	switch (p->op) {
	case EC_REDRIX_AUTO_KBLIGHT_GET:
		break;
	case EC_REDRIX_AUTO_KBLIGHT_SET:
		if (!tiers_valid(p->tiers))
			return EC_RES_INVALID_PARAM;
		memcpy(st.tiers, p->tiers, sizeof(st.tiers));
		st.idle_s = p->idle_s;
		st.tier = -1;
		st.choice = AUTO_KBLIGHT_LEVEL_NONE;
		st.enabled = p->enabled;
		auto_kblight_update();
		break;
	case EC_REDRIX_AUTO_KBLIGHT_SCREEN:
		if (p->screen_pct > 100 &&
		    p->screen_pct != AUTO_KBLIGHT_SCREEN_UNKNOWN)
			return EC_RES_INVALID_PARAM;
		st.screen_pct = p->screen_pct;
		if (st.active)
			hook_call_deferred(&auto_kblight_tick_data, 0);
		break;
	case EC_REDRIX_AUTO_KBLIGHT_POKE:
		redrix_auto_kblight_activity();
		break;
	case EC_REDRIX_AUTO_KBLIGHT_MOTION:
		st.motion_allowed = p->enabled;
		break;
	default:
		return EC_RES_INVALID_PARAM;
	}
	memset(r, 0, sizeof(*r));
	r->enabled = st.enabled;
	r->lux = lux_now();
	if (st.tier >= 0) {
		r->tier = st.tier;
		r->screen_target_pct = st.tiers[st.tier].screen_pct;
	}
	r->kb_target_pct = st.target < 0 ? 0 : st.target;
	r->motion = st.motion_allowed;
	r->motion_count = st.motion_count;
	args->response_size = sizeof(*r);
	return EC_RES_SUCCESS;
}
DECLARE_PRIVATE_HOST_COMMAND(EC_CMD_REDRIX_AUTO_KBLIGHT, host_auto_kblight,
			     EC_VER_MASK(0));
