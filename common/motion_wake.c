/* Copyright 2026 The ChromiumOS Authors
 * Use of this source code is governed by a BSD-style license that can be
 * found in the LICENSE file.
 *
 * Motion wake detector: pure algorithm, no EC services (host-testable).
 *
 * The change between two consecutive samples is measured as the sum of the
 * absolute per-axis differences, in milli-g. A sample is "quiet" when that
 * change is below CONFIG_MOTION_WAKE_QUIET_MG. After
 * CONFIG_MOTION_WAKE_STILL_MS of uninterrupted quiet samples the detector is
 * armed. Once armed, it fires when, over the last MOTION_WAKE_WINDOW changes,
 * the total is at least CONFIG_MOTION_WAKE_SUM_MG and at least
 * CONFIG_MOTION_WAKE_HITS changes are at least CONFIG_MOTION_WAKE_HIT_MG:
 * picking the laptop up or carrying it, not a single knock on the desk.
 *
 * The stillness must come right before the pick-up: the first non-quiet change
 * after arming opens a "packet" of MOTION_WAKE_PACKET samples (~1.3 s). If the
 * packet does not turn into a wake, the detector disarms and needs a new full
 * still period. Vehicle vibration, a slammed door or a shaken table therefore
 * keep it disarmed for as long as they last.
 */

#include "accelgyro.h"
#include "ec_commands.h"
#include "motion_wake.h"

/* A stalled sensor must not count as a long stillness. */
#define MOTION_WAKE_MAX_STEP_MS 1000

void motion_wake_reset(struct motion_wake_state *st)
{
	*st = (struct motion_wake_state){ 0 };
}

static uint32_t delta_mg(const struct motion_wake_state *st, const int *xyz,
			 int range_g)
{
	int64_t sum = 0;
	int i;

	for (i = 0; i < 3; i++) {
		int64_t d = (int64_t)xyz[i] - st->prev[i];

		sum += d < 0 ? -d : d;
	}
	/* One count is range_g / MOTION_SCALING_FACTOR g. */
	sum = sum * range_g * 1000 / MOTION_SCALING_FACTOR;
	return sum > UINT16_MAX ? UINT16_MAX : (uint32_t)sum;
}

bool motion_wake_posture_ok(bool lid_open, bool tablet_mode, int lid_angle)
{
	if (!lid_open || tablet_mode)
		return false;
	/* An unreliable angle says nothing: the Hall sensors above decide. */
	return lid_angle == LID_ANGLE_UNRELIABLE ||
	       lid_angle < CONFIG_MOTION_WAKE_MAX_ANGLE;
}

bool motion_wake_update(struct motion_wake_state *st, const int *xyz,
			int range_g, uint32_t now_ms, bool posture_ok)
{
	uint32_t delta, step, sum = 0, hits = 0;
	int i;

	if (!posture_ok || range_g <= 0) {
		motion_wake_reset(st);
		return false;
	}

	if (!st->have_prev) {
		for (i = 0; i < 3; i++)
			st->prev[i] = xyz[i];
		st->last_ms = now_ms;
		st->have_prev = true;
		return false;
	}

	delta = delta_mg(st, xyz, range_g);
	step = now_ms - st->last_ms;
	if (step > MOTION_WAKE_MAX_STEP_MS)
		step = MOTION_WAKE_MAX_STEP_MS;
	for (i = 0; i < 3; i++)
		st->prev[i] = xyz[i];
	st->last_ms = now_ms;

	st->delta_mg[st->next] = delta;
	st->next = (st->next + 1) % MOTION_WAKE_WINDOW;

	if (delta < CONFIG_MOTION_WAKE_QUIET_MG)
		st->still_ms += step;
	else
		st->still_ms = 0;
	if (st->still_ms >= CONFIG_MOTION_WAKE_STILL_MS) {
		st->armed = true;
		st->packet = 0;
	}
	if (!st->armed)
		return false;
	/* Not quiet: a packet opens (or goes on) and must end in a wake. */
	if (st->packet || delta >= CONFIG_MOTION_WAKE_QUIET_MG)
		st->packet++;

	for (i = 0; i < MOTION_WAKE_WINDOW; i++) {
		sum += st->delta_mg[i];
		if (st->delta_mg[i] >= CONFIG_MOTION_WAKE_HIT_MG)
			hits++;
	}
	if (sum < CONFIG_MOTION_WAKE_SUM_MG || hits < CONFIG_MOTION_WAKE_HITS) {
		/* Movement that is not a pick-up: the stillness is spent. */
		if (st->packet >= MOTION_WAKE_PACKET) {
			st->armed = false;
			st->packet = 0;
		}
		return false;
	}

	/* Fire once, then wait for the next still period. */
	st->armed = false;
	st->packet = 0;
	st->still_ms = 0;
	for (i = 0; i < MOTION_WAKE_WINDOW; i++)
		st->delta_mg[i] = 0;
	return true;
}
