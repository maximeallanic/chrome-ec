/* Copyright 2026 The ChromiumOS Authors
 * Use of this source code is governed by a BSD-style license that can be
 * found in the LICENSE file.
 *
 * Adaptive charging of Redrix, without any EC dependency so that it can be
 * tested on the host (test/redrix_adaptive_charge.c).
 *
 * The EC holds the battery inside its sustain band (75-80 %, board.h). The
 * session knows when the user usually unplugs the laptop; it tells the EC
 * "lift the band in START_IN seconds, put it back HOLD seconds after that".
 * The EC has no wall clock (its time is the seconds since its own boot, it
 * keeps counting while the AP sleeps or is off, and starts again at every
 * reset), so the request is relative and the session sends it again after
 * anything that may have reset the EC.
 *
 * Phases:
 *   IDLE     nothing asked: the band is never touched.
 *   ARMED    asked, the window has not started or no power is plugged in.
 *   BOOSTED  the band is lifted: the battery charges to full.
 * The window is [start, end). The band is lifted when the window is open and
 * power is present, put back when the window ends, when power goes away or
 * when the request is cancelled. A reset of the EC forgets the request and
 * restores the band by itself (charge_state.c: the sustainer lives in RAM).
 */

#ifndef __CROS_EC_REDRIX_ADAPTIVE_CHARGE_POLICY_H
#define __CROS_EC_REDRIX_ADAPTIVE_CHARGE_POLICY_H

#include <stdbool.h>
#include <stdint.h>

/* A request further away than this is refused (the session asks again). */
#define ADAPTIVE_CHARGE_MAX_START_S (7 * 24 * 3600)
/*
 * How long the band stays lifted at most: long enough to fill the battery,
 * short enough not to leave it at 100 % all night when nobody unplugs.
 */
#define ADAPTIVE_CHARGE_MIN_HOLD_S 60
#define ADAPTIVE_CHARGE_MAX_HOLD_S (6 * 3600)
/* The deferred function wakes up at least this often. */
#define ADAPTIVE_CHARGE_MAX_STEP_S 600

enum adaptive_charge_phase {
	ADAPTIVE_CHARGE_IDLE = 0,
	ADAPTIVE_CHARGE_ARMED = 1,
	ADAPTIVE_CHARGE_BOOSTED = 2,
};

enum adaptive_charge_action {
	ADAPTIVE_CHARGE_NOTHING = 0,
	ADAPTIVE_CHARGE_LIFT, /* stop sustaining: charge to full */
	ADAPTIVE_CHARGE_PUT_BACK, /* sustain again */
};

struct adaptive_charge {
	uint8_t phase;
	uint32_t start_s; /* EC seconds */
	uint32_t end_s;
};

/* Returns false (state untouched) when the request is out of bounds. */
static inline bool adaptive_charge_arm(struct adaptive_charge *s,
				       uint32_t now_s, uint32_t start_in_s,
				       uint32_t hold_s)
{
	if (start_in_s > ADAPTIVE_CHARGE_MAX_START_S ||
	    hold_s < ADAPTIVE_CHARGE_MIN_HOLD_S ||
	    hold_s > ADAPTIVE_CHARGE_MAX_HOLD_S)
		return false;
	/* A new request while boosted only moves the end of the window. */
	if (s->phase != ADAPTIVE_CHARGE_BOOSTED)
		s->phase = ADAPTIVE_CHARGE_ARMED;
	s->start_s = now_s + start_in_s;
	s->end_s = s->start_s + hold_s;
	return true;
}

/*
 * What to do now. Call after any change of the clock, of the power or of the
 * request.
 */
static inline enum adaptive_charge_action
adaptive_charge_step(struct adaptive_charge *s, uint32_t now_s, bool ac_present)
{
	/* Signed differences: a wrap of the counter is not an early start. */
	bool started = (int32_t)(now_s - s->start_s) >= 0;
	bool over = (int32_t)(now_s - s->end_s) >= 0;

	switch (s->phase) {
	case ADAPTIVE_CHARGE_ARMED:
		if (over) {
			s->phase = ADAPTIVE_CHARGE_IDLE;
		} else if (started && ac_present) {
			s->phase = ADAPTIVE_CHARGE_BOOSTED;
			return ADAPTIVE_CHARGE_LIFT;
		}
		return ADAPTIVE_CHARGE_NOTHING;
	case ADAPTIVE_CHARGE_BOOSTED:
		if (over || !ac_present) {
			s->phase = ADAPTIVE_CHARGE_IDLE;
			return ADAPTIVE_CHARGE_PUT_BACK;
		}
		return ADAPTIVE_CHARGE_NOTHING;
	default:
		return ADAPTIVE_CHARGE_NOTHING;
	}
}

/* Drop the request. */
static inline enum adaptive_charge_action
adaptive_charge_cancel(struct adaptive_charge *s)
{
	bool was_boosted = s->phase == ADAPTIVE_CHARGE_BOOSTED;

	s->phase = ADAPTIVE_CHARGE_IDLE;
	return was_boosted ? ADAPTIVE_CHARGE_PUT_BACK : ADAPTIVE_CHARGE_NOTHING;
}

/* Seconds until the state can change by itself, 0 when nothing is pending. */
static inline uint32_t adaptive_charge_next_s(const struct adaptive_charge *s,
					      uint32_t now_s)
{
	uint32_t at, d;

	if (s->phase == ADAPTIVE_CHARGE_IDLE)
		return 0;
	at = (s->phase == ADAPTIVE_CHARGE_ARMED &&
	      (int32_t)(now_s - s->start_s) < 0) ?
		     s->start_s :
		     s->end_s;
	d = (int32_t)(at - now_s) > 0 ? at - now_s : 1;
	return d > ADAPTIVE_CHARGE_MAX_STEP_S ? ADAPTIVE_CHARGE_MAX_STEP_S : d;
}

#endif /* __CROS_EC_REDRIX_ADAPTIVE_CHARGE_POLICY_H */
