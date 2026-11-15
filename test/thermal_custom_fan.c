/* Copyright 2026 The ChromiumOS Authors
 * Use of this source code is governed by a BSD-style license that can be
 * found in the LICENSE file.
 *
 * Test what the thermal engine hands to a board's custom fan control
 * (CONFIG_CUSTOM_FAN_CONTROL): a sensor that could not be read must not
 * pass for a temperature.
 */

#include "common.h"
#include "console.h"
#include "dptf.h"
#include "fan.h"
#include "hooks.h"
#include "host_command.h"
#include "temp_sensor.h"
#include "test_util.h"
#include "thermal.h"
#include "timer.h"
#include "util.h"

struct ec_thermal_config thermal_params[TEMP_SENSOR_COUNT];

/* Kelvin, or -1 for a sensor that fails to read. */
static int mock_temp[TEMP_SENSOR_COUNT];
static int seen[TEMP_SENSOR_COUNT];
static int calls;

int mock_temp_get_val(int idx, int *temp_ptr)
{
	if (mock_temp[idx] < 0)
		return EC_ERROR_UNKNOWN;
	*temp_ptr = mock_temp[idx];
	return EC_SUCCESS;
}

void chipset_force_shutdown(void)
{
}

void chipset_throttle_cpu(int throttled)
{
}

void host_throttle_cpu(int throttled)
{
}

void smi_sensor_failure_warning(void)
{
}

void board_override_fan_control(int fan, int *tmp)
{
	memcpy(seen, tmp, sizeof(seen));
	calls++;
}

static int test_failed_read_is_not_a_temperature(void)
{
	int i;

	mock_temp[0] = C_TO_K(40);
	mock_temp[1] = C_TO_K(70);
	mock_temp[2] = C_TO_K(45);
	mock_temp[3] = C_TO_K(50);
	calls = 0;
	crec_sleep(2);
	TEST_ASSERT(calls > 0);
	TEST_EQ(seen[0], 40, "%d");
	TEST_EQ(seen[2], 45, "%d");

	/*
	 * The first sensor fails: it must not show the reading of the one read
	 * before it (or stack garbage when it is the very first).
	 */
	mock_temp[0] = -1;
	calls = 0;
	crec_sleep(2);
	TEST_ASSERT(calls > 0);
	TEST_EQ(seen[0], THERMAL_TEMP_C_NOT_READ, "%d");
	mock_temp[0] = C_TO_K(40);
	mock_temp[2] = -1;
	crec_sleep(2);
	TEST_EQ(seen[2], THERMAL_TEMP_C_NOT_READ, "%d");
	for (i = 0; i < TEMP_SENSOR_COUNT; i++)
		if (i != 2)
			TEST_ASSERT(seen[i] != THERMAL_TEMP_C_NOT_READ);
	return EC_SUCCESS;
}

void run_test(int argc, const char **argv)
{
	test_reset();
	/* Hand the fans to the thermal engine. */
	dptf_set_fan_duty_target(-1);
	RUN_TEST(test_failed_read_is_not_a_temperature);
	test_print_result();
}
