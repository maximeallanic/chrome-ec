/* Copyright 2026 The ChromiumOS Authors
 * Use of this source code is governed by a BSD-style license that can be
 * found in the LICENSE file.
 *
 * Test that the display charge is the real charge on a board that sets
 * CONFIG_BATT_HOST_FULL_FACTOR 100 and CONFIG_BATT_HOST_SHUTDOWN_PERCENTAGE 0
 * (the Chrome OS defaults, 97 and 4, make 80 % displayed 78.4 % real).
 */

#include "battery.h"
#include "test_util.h"

static int display_for(int remain, int full)
{
	struct batt_params b = { 0 };

	b.remaining_capacity = remain;
	b.full_capacity = full;
	battery_compensate_params(&b);
	return b.display_charge;
}

static int test_display_is_real_charge(void)
{
	int pct;

	for (pct = 0; pct <= 100; pct++) {
		/* 5000 mAh: whole percents are exact. */
		if (pct == 0)
			continue; /* an empty battery is not compensated */
		TEST_EQ(display_for(pct * 50, 5000), pct * 10, "%d");
	}
	/* The sustainer band edges, in tenths of a percent. */
	TEST_EQ(display_for(3750, 5000), 750, "%d");
	TEST_EQ(display_for(4000, 5000), 800, "%d");
	/* Full: 1000 only when really full. */
	TEST_EQ(display_for(4950, 5000), 990, "%d");
	TEST_EQ(display_for(5000, 5000), 1000, "%d");
	return EC_SUCCESS;
}

void run_test(int argc, const char **argv)
{
	RUN_TEST(test_display_is_real_charge);
	test_print_result();
}
