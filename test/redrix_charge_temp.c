/* Copyright 2026 The ChromiumOS Authors
 * Use of this source code is governed by a BSD-style license that can be
 * found in the LICENSE file.
 *
 * Test the Redrix charge current derating (board/redrix/charge_temp_policy.h).
 */

#include "../board/redrix/charge_temp_policy.h"
#include "test_util.h"
#include "util.h"

static int test_normal_zone_untouched(void)
{
	bool d = false;
	int t;

	for (t = CHARGE_TEMP_COOL_BELOW_C + CHARGE_TEMP_HYST_C; t < CHARGE_TEMP_WARM_FROM_C; t++)
		TEST_EQ(charge_temp_policy_current(3000, t, &d), 3000, "%d");
	TEST_ASSERT(!d);
	return EC_SUCCESS;
}

static int test_warm_and_cool_halve(void)
{
	bool d = false;

	TEST_EQ(charge_temp_policy_current(3000, CHARGE_TEMP_WARM_FROM_C, &d), 1500, "%d");
	d = false;
	TEST_EQ(charge_temp_policy_current(3000, CHARGE_TEMP_WARM_FROM_C + 4, &d), 1500, "%d");
	d = false;
	TEST_EQ(charge_temp_policy_current(3000, CHARGE_TEMP_COOL_BELOW_C - 1, &d), 1500, "%d");
	d = false;
	TEST_EQ(charge_temp_policy_current(3000, 0, &d), 1500, "%d");
	return EC_SUCCESS;
}

static int test_hysteresis(void)
{
	bool d = false;

	/* Warm: on at the threshold, held down by the hysteresis, then released. */
	TEST_EQ(charge_temp_policy_current(3000, CHARGE_TEMP_WARM_FROM_C, &d), 1500, "%d");
	TEST_EQ(charge_temp_policy_current(3000, CHARGE_TEMP_WARM_FROM_C - CHARGE_TEMP_HYST_C, &d), 1500, "%d");
	TEST_EQ(charge_temp_policy_current(3000, CHARGE_TEMP_WARM_FROM_C - CHARGE_TEMP_HYST_C - 1, &d), 3000, "%d");
	TEST_EQ(charge_temp_policy_current(3000, CHARGE_TEMP_WARM_FROM_C - 1, &d), 3000, "%d");
	/* Cool: on below the threshold, held up by the hysteresis, then released. */
	TEST_EQ(charge_temp_policy_current(3000, CHARGE_TEMP_COOL_BELOW_C - 1, &d), 1500, "%d");
	TEST_EQ(charge_temp_policy_current(3000, CHARGE_TEMP_COOL_BELOW_C + CHARGE_TEMP_HYST_C - 1, &d), 1500, "%d");
	TEST_EQ(charge_temp_policy_current(3000, CHARGE_TEMP_COOL_BELOW_C + CHARGE_TEMP_HYST_C, &d), 3000, "%d");
	TEST_EQ(charge_temp_policy_current(3000, CHARGE_TEMP_COOL_BELOW_C, &d), 3000, "%d");
	return EC_SUCCESS;
}

static int test_no_current_stays_none(void)
{
	bool d = true;

	TEST_EQ(charge_temp_policy_current(0, CHARGE_TEMP_WARM_FROM_C + 2, &d), 0, "%d");
	TEST_ASSERT(!d);
	TEST_EQ(charge_temp_policy_current(-1, CHARGE_TEMP_WARM_FROM_C + 2, &d), -1, "%d");
	return EC_SUCCESS;
}

void run_test(int argc, const char **argv)
{
	RUN_TEST(test_normal_zone_untouched);
	RUN_TEST(test_warm_and_cool_halve);
	RUN_TEST(test_hysteresis);
	RUN_TEST(test_no_current_stays_none);
	test_print_result();
}
