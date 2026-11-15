/* Copyright 2026 The ChromiumOS Authors
 * Use of this source code is governed by a BSD-style license that can be
 * found in the LICENSE file.
 *
 * Fan policy of Redrix, without any EC dependency so that it can be tested on
 * the host (test/redrix_fan_policy.c).
 *
 * The level climbs when the DDR and charger sensors, or the SOC sensor, are
 * over the "on" temperature of the current level, and falls when all three
 * are under its "off" temperature (3 degrees C below the "on" of the level
 * below, so that the fans do not hunt). The steps run from 48 to 69 degrees C
 * with a quiet first step (3000 rpm); PROCHOT/HIGH is at 75 and the halt at
 * 80. Only the sensors named below drive the table.
 *
 * A sensor that cannot be trusted (read error, or a reading at either end of
 * its thermistor table: an open thermistor reads 0 degrees, a short 100)
 * puts a floor under the fans: with one blind sensor the other two must not
 * be the only protection of a fan that sits stopped.
 */

#ifndef __CROS_EC_REDRIX_FAN_POLICY_H
#define __CROS_EC_REDRIX_FAN_POLICY_H

#include <stdbool.h>
#include <stdint.h>

/* Sensors the table reads, as indices into the temperature array. */
#define FAN_POLICY_DDR 0
#define FAN_POLICY_SOC 1
#define FAN_POLICY_CHARGER 2
#define FAN_POLICY_SENSORS 3

#define FAN_POLICY_FANS 2

/* Readings at or past these (degrees C) are the thermistor table's ends. */
#define FAN_POLICY_TEMP_MIN_C 0
#define FAN_POLICY_TEMP_MAX_C 100

/* Floor while a sensor is not trusted: level 4 of the tables. */
static const uint16_t fan_policy_fault_rpm[FAN_POLICY_FANS] = { 4700, 5000 };

struct fan_policy_step {
	/* Trigger point to go up from this level, per sensor. */
	int8_t on[FAN_POLICY_SENSORS];
	/* All sensors under this: down from this level. */
	int8_t off[FAN_POLICY_SENSORS];
	/* Fan 0 and fan 1 target speed at this level. */
	uint16_t rpm[FAN_POLICY_FANS];
};

#define FAN_POLICY_LEVELS 9

static const struct fan_policy_step fan_policy_clamshell[FAN_POLICY_LEVELS] = {
	{ .on = { 48, 48, 0 }, .off = { 99, 99, 99 }, .rpm = { 0, 0 } },
	{ .on = { 51, 51, 0 }, .off = { 45, 45, 99 }, .rpm = { 3000, 3100 } },
	{ .on = { 54, 54, 0 }, .off = { 48, 48, 99 }, .rpm = { 3500, 3700 } },
	{ .on = { 57, 57, 0 }, .off = { 51, 51, 99 }, .rpm = { 4100, 4400 } },
	{ .on = { 60, 60, 61 }, .off = { 54, 54, 58 }, .rpm = { 4700, 5000 } },
	{ .on = { 63, 63, 63 }, .off = { 57, 57, 59 }, .rpm = { 5300, 5600 } },
	{ .on = { 66, 66, 65 }, .off = { 60, 60, 61 }, .rpm = { 5800, 6100 } },
	{ .on = { 69, 69, 67 }, .off = { 63, 63, 63 }, .rpm = { 6400, 6700 } },
	{ .on = { 100, 100, 100 }, .off = { 66, 66, 65 },
	  .rpm = { 7000, 7300 } },
};

/*
 * Tablet mode (the case is held in the hands): as before, the DDR sensor
 * triggers 1 degree earlier and the SOC 2 degrees later than in clamshell
 * mode, and the middle steps are a little slower; the steps from level 6 up are the same.
 */
static const struct fan_policy_step fan_policy_tablet[FAN_POLICY_LEVELS] = {
	{ .on = { 47, 50, 0 }, .off = { 99, 99, 99 }, .rpm = { 0, 0 } },
	{ .on = { 50, 53, 0 }, .off = { 44, 47, 99 }, .rpm = { 3000, 3100 } },
	{ .on = { 53, 56, 0 }, .off = { 47, 50, 99 }, .rpm = { 3400, 3600 } },
	{ .on = { 56, 59, 0 }, .off = { 50, 53, 99 }, .rpm = { 3900, 4200 } },
	{ .on = { 59, 62, 61 }, .off = { 53, 56, 58 }, .rpm = { 4500, 4800 } },
	{ .on = { 62, 65, 63 }, .off = { 56, 59, 59 }, .rpm = { 5100, 5400 } },
	{ .on = { 65, 68, 65 }, .off = { 59, 62, 61 }, .rpm = { 5800, 6100 } },
	{ .on = { 68, 71, 67 }, .off = { 62, 65, 63 }, .rpm = { 6400, 6700 } },
	{ .on = { 100, 100, 100 }, .off = { 65, 68, 65 },
	  .rpm = { 7000, 7300 } },
};

struct fan_policy_state {
	int level;
	/* A sensor is not trusted: the floor is in force. */
	bool fault;
};

/**
 * Whether a reading (degrees C, or an error marker below the range) can be
 * trusted.
 */
static inline bool fan_policy_temp_ok(int temp_c)
{
	return temp_c > FAN_POLICY_TEMP_MIN_C && temp_c < FAN_POLICY_TEMP_MAX_C;
}

/**
 * Target speed of @fan (0 or 1), from the sensors' temperatures in degrees C
 * (at least FAN_POLICY_SENSORS entries, indexed as above).
 */
static inline int fan_policy_rpm(struct fan_policy_state *st, int fan,
				 bool tablet, const int *temp)
{
	const struct fan_policy_step *t =
		tablet ? fan_policy_tablet : fan_policy_clamshell;
	int i, rpm;

	st->fault = false;
	for (i = 0; i < FAN_POLICY_SENSORS; i++)
		if (!fan_policy_temp_ok(temp[i]))
			st->fault = true;

	if (st->level < 0)
		st->level = 0;
	if (st->level >= FAN_POLICY_LEVELS)
		st->level = FAN_POLICY_LEVELS - 1;

	/* Climb while the current level's trigger is passed. */
	while (st->level < FAN_POLICY_LEVELS - 1 &&
	       ((temp[FAN_POLICY_DDR] > t[st->level].on[FAN_POLICY_DDR] &&
		 temp[FAN_POLICY_CHARGER] >
			 t[st->level].on[FAN_POLICY_CHARGER]) ||
		temp[FAN_POLICY_SOC] > t[st->level].on[FAN_POLICY_SOC]))
		st->level++;
	/* Fall while every sensor is under the current level's release. */
	while (st->level > 0 &&
	       temp[FAN_POLICY_DDR] < t[st->level].off[FAN_POLICY_DDR] &&
	       temp[FAN_POLICY_CHARGER] < t[st->level].off[FAN_POLICY_CHARGER] &&
	       temp[FAN_POLICY_SOC] < t[st->level].off[FAN_POLICY_SOC])
		st->level--;

	if (fan < 0 || fan >= FAN_POLICY_FANS)
		return 0;
	rpm = t[st->level].rpm[fan];
	if (st->fault && rpm < fan_policy_fault_rpm[fan])
		rpm = fan_policy_fault_rpm[fan];
	return rpm;
}

#endif /* __CROS_EC_REDRIX_FAN_POLICY_H */
