/* Copyright 2021 The ChromiumOS Authors
 * Use of this source code is governed by a BSD-style license that can be
 * found in the LICENSE file.
 *
 * Fan control of Redrix. The policy (tables, hysteresis, the floor under a
 * blind sensor) lives in fan_policy.h.
 */

#include "chipset.h"
#include "common.h"
#include "console.h"
#include "fan.h"
#include "fan_policy.h"
#include "hooks.h"
#include "tablet_mode.h"
#include "temp_sensor.h"
#include "thermal.h"
#include "util.h"

/* Console output macros */
#define CPRINTS(format, args...) cprints(CC_THERMAL, format, ##args)

BUILD_ASSERT(FAN_POLICY_DDR == TEMP_SENSOR_1_DDR);
BUILD_ASSERT(FAN_POLICY_SOC == TEMP_SENSOR_2_SOC);
BUILD_ASSERT(FAN_POLICY_CHARGER == TEMP_SENSOR_3_CHARGER);
BUILD_ASSERT(FAN_POLICY_FANS == FAN_CH_COUNT);

void board_override_fan_control(int fan, int *tmp)
{
	static struct fan_policy_state state;
	bool was_blind = state.fault;
	int rpm;

	if (!chipset_in_state(CHIPSET_STATE_ON | CHIPSET_STATE_ANY_SUSPEND))
		return;

	rpm = fan_policy_rpm(&state, fan, tablet_get_mode(), tmp);
	if (state.fault != was_blind)
		CPRINTS("fan: temperature sensor %s (DDR %d SOC %d chg %d)",
			state.fault ? "not trusted, fan floor on" :
				      "back, fan floor off",
			tmp[TEMP_SENSOR_1_DDR], tmp[TEMP_SENSOR_2_SOC],
			tmp[TEMP_SENSOR_3_CHARGER]);

	fan_set_rpm_mode(FAN_CH(fan), 1);
	fan_set_rpm_target(FAN_CH(fan), rpm);
}
