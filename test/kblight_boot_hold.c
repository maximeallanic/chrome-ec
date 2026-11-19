/* Copyright 2026 The ChromiumOS Authors
 * Use of this source code is governed by a BSD-style license that can be
 * found in the LICENSE file.
 *
 * Test the keyboard backlight boot hold rule (include/kblight_boot_hold.h).
 */

#include "kblight_boot_hold.h"
#include "test_util.h"

/* The hold keeps every EC-side light request dark. */
static int test_hold_keeps_dark(void)
{
	TEST_ASSERT(!kblight_boot_hold_may_light(true, true, 60));
	TEST_ASSERT(!kblight_boot_hold_may_light(true, true, 100));
	TEST_ASSERT(!kblight_boot_hold_may_light(true, false, 60));
	return EC_SUCCESS;
}

/* Wake from S3 and the end of the hold: lit at the level the host left. */
static int test_released_lights(void)
{
	TEST_ASSERT(kblight_boot_hold_may_light(false, true, 1));
	TEST_ASSERT(kblight_boot_hold_may_light(false, true, 95));
	return EC_SUCCESS;
}

/* Nothing to light: no level asked for, or the lid is closed. */
static int test_nothing_to_light(void)
{
	TEST_ASSERT(!kblight_boot_hold_may_light(false, true, 0));
	TEST_ASSERT(!kblight_boot_hold_may_light(false, false, 60));
	TEST_ASSERT(!kblight_boot_hold_may_light(false, false, 0));
	return EC_SUCCESS;
}

void run_test(int argc, const char **argv)
{
	RUN_TEST(test_hold_keeps_dark);
	RUN_TEST(test_released_lights);
	RUN_TEST(test_nothing_to_light);
	test_print_result();
}
