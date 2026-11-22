/* Copyright 2026 The ChromiumOS Authors
 * Use of this source code is governed by a BSD-style license that can be
 * found in the LICENSE file.
 *
 * Wake the AP from suspend when the base of an open laptop is picked up after
 * a period of stillness.
 */

#ifndef __CROS_EC_MOTION_WAKE_H
#define __CROS_EC_MOTION_WAKE_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Number of consecutive sample-to-sample changes kept for the energy test. */
#define MOTION_WAKE_WINDOW 8

/* Samples after the first non-quiet change in which a wake must happen. */
#define MOTION_WAKE_PACKET (2 * MOTION_WAKE_WINDOW)

/*
 * Slow tilt: the gravity vector is kept every MOTION_WAKE_SNAPSHOT_MS and
 * compared with the oldest of MOTION_WAKE_SNAPSHOTS snapshots (~2 s ago).
 */
#define MOTION_WAKE_SNAPSHOTS 8
#define MOTION_WAKE_SNAPSHOT_MS 250

/* Samples the sensor driver may deliver at once that are kept for the task. */
#define MOTION_WAKE_QUEUE 8

struct motion_wake_state {
	int32_t prev[3];
	/* Time spent below CONFIG_MOTION_WAKE_QUIET_MG since the last jolt. */
	uint32_t still_ms;
	uint16_t delta_mg[MOTION_WAKE_WINDOW];
	/* Gravity vector (mg) every MOTION_WAKE_SNAPSHOT_MS, oldest at next. */
	int16_t snapshot_mg[MOTION_WAKE_SNAPSHOTS][3];
	uint16_t snapshot_age_ms;
	uint8_t snapshot_next;
	uint8_t snapshot_count;
	/* Consecutive samples with the vector turned away from the oldest. */
	uint8_t tilt_hold;
	uint8_t next;
	/* Samples since the first non-quiet change after arming, 0 if none. */
	uint8_t packet;
	bool have_prev;
	/* Stillness lasted CONFIG_MOTION_WAKE_STILL_MS: a wake is allowed. */
	bool armed;
};

/** Forget everything: the next sample only becomes the reference. */
void motion_wake_reset(struct motion_wake_state *st);

/**
 * Feed one accelerometer sample.
 *
 * @param st		Detector state.
 * @param xyz		Sample as the sensor driver reports it (the full
 *			scale of the sensor is MOTION_SCALING_FACTOR counts).
 * @param range_g	Current full-scale range of the sensor, in g.
 * @param step_ms	Time this sample stands for: the sensor's sample period.
 *			The detector counts samples, not the clock of the EC:
 *			the driver stamps every sample of a burst with the same
 *			interrupt time, and a stalled sensor delivers none, so
 *			it is not stillness.
 * @param posture_ok	False resets the detector and never wakes (see
 *			motion_wake_posture_ok()).
 *
 * @return true once, when the base has been moved clearly after being still
 *	   for long enough. The detector then needs a new still period.
 */
bool motion_wake_update(struct motion_wake_state *st, const int *xyz,
			int range_g, uint32_t step_ms, bool posture_ok);

/**
 * Same as motion_wake_update() with a stillness of @still_ms instead of
 * CONFIG_MOTION_WAKE_STILL_MS: the awake (S0) use of the detector, where the
 * keyboard backlight is relit by a move (board/redrix/auto_kblight.c).
 */
bool motion_wake_update_still(struct motion_wake_state *st, const int *xyz,
			      int range_g, uint32_t step_ms, bool posture_ok,
			      uint32_t still_ms);

/**
 * Whether the machine is in a position where a movement means "picked up to be
 * used": lid open, not in tablet mode (hinge at 360 or tent: the lid Hall
 * sensor can read "open" there, in a bag or on a table) and, when the lid angle
 * is reliable, below CONFIG_MOTION_WAKE_MAX_ANGLE degrees (the keyboard wake
 * angle logic of the EC, lid_angle.c, uses the same notion).
 */
bool motion_wake_posture_ok(bool lid_open, bool tablet_mode, int lid_angle);

/*
 * Samples waiting for the motion sense task. The driver delivers them from deep
 * inside its interrupt handler, where the stack has no room for the detector
 * and the host event: it only queues them (motion_wake_queue_push()), and the
 * task feeds the detector once the driver has returned.
 */
struct motion_wake_queue {
	int32_t xyz[MOTION_WAKE_QUEUE][3];
	uint8_t head;
	uint8_t count;
	/* A sample was dropped: the detector must not trust what follows. */
	bool lost;
};

/** Queue one sample; the oldest one is dropped (and `lost` set) if full. */
void motion_wake_queue_push(struct motion_wake_queue *q, const int *xyz);

/** Take the oldest sample; false when the queue is empty. */
bool motion_wake_queue_pop(struct motion_wake_queue *q, int *xyz);

void motion_wake_queue_reset(struct motion_wake_queue *q);

/** Called by the sensor driver with each sample of the base accel. */
struct motion_sensor_t;
void motion_wake_sensor_sample(const struct motion_sensor_t *sensor,
			       const int16_t *xyz);

/** Called by the motion sense task after the base accel was processed. */
void motion_wake_sensor_data(const struct motion_sensor_t *sensor);

#ifdef __cplusplus
}
#endif

#endif /* __CROS_EC_MOTION_WAKE_H */
