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

struct motion_wake_state {
	int32_t prev[3];
	uint32_t last_ms;
	/* Time spent below CONFIG_MOTION_WAKE_QUIET_MG since the last jolt. */
	uint32_t still_ms;
	uint16_t delta_mg[MOTION_WAKE_WINDOW];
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
 * @param now_ms	Time of the sample, in milliseconds (wraps, which is fine).
 * @param posture_ok	False resets the detector and never wakes (see
 *			motion_wake_posture_ok()).
 *
 * @return true once, when the base has been moved clearly after being still
 *	   for long enough. The detector then needs a new still period.
 */
bool motion_wake_update(struct motion_wake_state *st, const int *xyz,
			int range_g, uint32_t now_ms, bool posture_ok);

/**
 * Whether the machine is in a position where a movement means "picked up to be
 * used": lid open, not in tablet mode (hinge at 360 or tent: the lid Hall
 * sensor can read "open" there, in a bag or on a table) and, when the lid angle
 * is reliable, below CONFIG_MOTION_WAKE_MAX_ANGLE degrees (the keyboard wake
 * angle logic of the EC, lid_angle.c, uses the same notion).
 */
bool motion_wake_posture_ok(bool lid_open, bool tablet_mode, int lid_angle);

/** Called by the motion sense task with each new sample of the base accel. */
struct motion_sensor_t;
void motion_wake_sensor_data(const struct motion_sensor_t *sensor);

#ifdef __cplusplus
}
#endif

#endif /* __CROS_EC_MOTION_WAKE_H */
