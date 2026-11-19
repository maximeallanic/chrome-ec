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

	for (t = 12; t < 40; t++)
		TEST_EQ(charge_temp_policy_current(3000, t, &d), 3000, "%d");
	TEST_ASSERT(!d);
	return EC_SUCCESS;
}

static int test_warm_and_cool_halve(void)
{
	bool d = false;

	TEST_EQ(charge_temp_policy_current(3000, 40, &d), 1500, "%d");
	d = false;
	TEST_EQ(charge_temp_policy_current(3000, 44, &d), 1500, "%d");
	d = false;
	TEST_EQ(charge_temp_policy_current(3000, 9, &d), 1500, "%d");
	d = false;
	TEST_EQ(charge_temp_policy_current(3000, 0, &d), 1500, "%d");
	return EC_SUCCESS;
}

static int test_hysteresis(void)
{
	bool d = false;

	/* Warm: on at 40, held down to 38, released at 37. */
	TEST_EQ(charge_temp_policy_current(3000, 40, &d), 1500, "%d");
	TEST_EQ(charge_temp_policy_current(3000, 38, &d), 1500, "%d");
	TEST_EQ(charge_temp_policy_current(3000, 37, &d), 3000, "%d");
	TEST_EQ(charge_temp_policy_current(3000, 39, &d), 3000, "%d");
	/* Cool: on below 10, held up to 11, released at 12. */
	TEST_EQ(charge_temp_policy_current(3000, 9, &d), 1500, "%d");
	TEST_EQ(charge_temp_policy_current(3000, 11, &d), 1500, "%d");
	TEST_EQ(charge_temp_policy_current(3000, 12, &d), 3000, "%d");
	TEST_EQ(charge_temp_policy_current(3000, 10, &d), 3000, "%d");
	return EC_SUCCESS;
}

static int test_no_current_stays_none(void)
{
	bool d = true;

	TEST_EQ(charge_temp_policy_current(0, 42, &d), 0, "%d");
	TEST_ASSERT(!d);
	TEST_EQ(charge_temp_policy_current(-1, 42, &d), -1, "%d");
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
