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
 *
 * A gentle pick-up never makes a big change between two samples. Once armed,
 * it also fires when the gravity vector has turned away, by at least
 * CONFIG_MOTION_WAKE_TILT_MG (milli-g of difference between the two vectors,
 * about 20 degrees at 1 g), from where it was ~2 s earlier, and has stayed
 * there for CONFIG_MOTION_WAKE_TILT_HOLD samples: a knock, which is over in a
 * sample or two, does not.
 *
 * Time is counted in samples: every sample stands for the period the sensor
 * runs at (the caller's step_ms).
 */

#include "accelgyro.h"
#include "ec_commands.h"
#include "motion_wake.h"
#include "util.h"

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

/* One count is range_g / MOTION_SCALING_FACTOR g. */
static int32_t counts_to_mg(int count, int range_g)
{
	return (int64_t)count * range_g * 1000 / MOTION_SCALING_FACTOR;
}

/*
 * Keep the gravity vector every MOTION_WAKE_SNAPSHOT_MS and count the samples
 * for which it has been turned away from the oldest one (tilt_hold).
 */
static void track_tilt(struct motion_wake_state *st, const int *xyz, int range_g,
		   uint32_t step_ms)
{
	int32_t cur[3];
	uint64_t d2 = 0;
	int i;

	for (i = 0; i < 3; i++)
		cur[i] = CLAMP(counts_to_mg(xyz[i], range_g), INT16_MIN,
			       INT16_MAX);

	if (st->snapshot_count == MOTION_WAKE_SNAPSHOTS) {
		/* The slot to be overwritten next holds the oldest. */
		const int16_t *old = st->snapshot_mg[st->snapshot_next];

		for (i = 0; i < 3; i++)
			d2 += (int64_t)(cur[i] - old[i]) * (cur[i] - old[i]);
		if (d2 >= (uint64_t)CONFIG_MOTION_WAKE_TILT_MG *
				  CONFIG_MOTION_WAKE_TILT_MG) {
			if (st->tilt_hold < UINT8_MAX)
				st->tilt_hold++;
		} else {
			st->tilt_hold = 0;
		}
	}

	st->snapshot_age_ms += MIN(step_ms, UINT16_MAX - st->snapshot_age_ms);
	if (st->snapshot_age_ms >= MOTION_WAKE_SNAPSHOT_MS ||
	    st->snapshot_count == 0) {
		for (i = 0; i < 3; i++)
			st->snapshot_mg[st->snapshot_next][i] = cur[i];
		st->snapshot_next = (st->snapshot_next + 1) %
				    MOTION_WAKE_SNAPSHOTS;
		if (st->snapshot_count < MOTION_WAKE_SNAPSHOTS)
			st->snapshot_count++;
		st->snapshot_age_ms = 0;
	}
}

/* Fire once, then wait for the next still period. */
static bool motion_wake_fire(struct motion_wake_state *st)
{
	int i;

	st->armed = false;
	st->packet = 0;
	st->still_ms = 0;
	st->tilt_hold = 0;
	for (i = 0; i < MOTION_WAKE_WINDOW; i++)
		st->delta_mg[i] = 0;
	return true;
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
			int range_g, uint32_t step_ms, bool posture_ok)
{
	return motion_wake_update_still(st, xyz, range_g, step_ms, posture_ok,
					CONFIG_MOTION_WAKE_STILL_MS);
}

bool motion_wake_update_still(struct motion_wake_state *st, const int *xyz,
			      int range_g, uint32_t step_ms, bool posture_ok,
			      uint32_t still_ms)
{
	uint32_t delta, sum = 0, hits = 0;
	int i;

	if (!posture_ok || range_g <= 0) {
		motion_wake_reset(st);
		return false;
	}

	if (!st->have_prev) {
		for (i = 0; i < 3; i++)
			st->prev[i] = xyz[i];
		st->have_prev = true;
		return false;
	}

	delta = delta_mg(st, xyz, range_g);
	for (i = 0; i < 3; i++)
		st->prev[i] = xyz[i];

	st->delta_mg[st->next] = delta;
	st->next = (st->next + 1) % MOTION_WAKE_WINDOW;

	track_tilt(st, xyz, range_g, step_ms);

	/* A slow turn is not stillness either, however small each change. */
	if (delta < CONFIG_MOTION_WAKE_QUIET_MG && !st->tilt_hold)
		st->still_ms += step_ms;
	else
		st->still_ms = 0;
	if (st->still_ms >= still_ms) {
		st->armed = true;
		st->packet = 0;
	}
	if (!st->armed)
		return false;
	/* Turned over and held there: a slow pick-up. */
	if (st->tilt_hold >= CONFIG_MOTION_WAKE_TILT_HOLD)
		return motion_wake_fire(st);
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

	return motion_wake_fire(st);
}

void motion_wake_queue_reset(struct motion_wake_queue *q)
{
	*q = (struct motion_wake_queue){ 0 };
}

void motion_wake_queue_push(struct motion_wake_queue *q, const int *xyz)
{
	uint8_t tail = (q->head + q->count) % MOTION_WAKE_QUEUE;
	int i;

	if (q->count == MOTION_WAKE_QUEUE) {
		/* Overwrite the oldest. */
		q->head = (q->head + 1) % MOTION_WAKE_QUEUE;
		q->count--;
		q->lost = true;
	}
	for (i = 0; i < 3; i++)
		q->xyz[tail][i] = xyz[i];
	q->count++;
}

bool motion_wake_queue_pop(struct motion_wake_queue *q, int *xyz)
{
	int i;

	if (!q->count)
		return false;
	for (i = 0; i < 3; i++)
		xyz[i] = q->xyz[q->head][i];
	q->head = (q->head + 1) % MOTION_WAKE_QUEUE;
	q->count--;
	return true;
}
