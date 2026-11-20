/* Copyright 2026 The ChromiumOS Authors
 * Use of this source code is governed by a BSD-style license that can be
 * found in the LICENSE file.
 *
 * The AC_PRESENT bit of the memory mapped battery flags follows the external
 * power state at write time (include/battery_ac_flag.h), including when the
 * charge task's snapshot is stale: the unplug that stayed "online" in UPower.
 */

#include "battery_ac_flag.h"
#include "test_util.h"
#include "util.h"

/* The state of the adapter, as extpower_is_present() would say. */
static int ac_state;
/* Reads of the state before it flips (-1: never). */
static int flip_after_reads = -1;
static int reads;

static int ac_now(void)
{
	if (flip_after_reads >= 0 && reads++ == flip_after_reads)
		ac_state = !ac_state;
	return ac_state;
}

static void reset(int ac)
{
	ac_state = ac;
	flip_after_reads = -1;
	reads = 0;
}

#define OTHER_BITS (EC_BATT_FLAG_BATT_PRESENT | EC_BATT_FLAG_DISCHARGING)

static int test_other_bits_untouched(void)
{
	volatile uint8_t mm = 0;

	reset(1);
	battery_write_flags(&mm, OTHER_BITS, ac_now);
	TEST_EQ(mm, OTHER_BITS | EC_BATT_FLAG_AC_PRESENT, "%x");
	reset(0);
	battery_write_flags(&mm, OTHER_BITS | EC_BATT_FLAG_AC_PRESENT, ac_now);
	TEST_EQ(mm, OTHER_BITS, "%x");
	return EC_SUCCESS;
}

/* The bug: the snapshot says AC present, the adapter is already gone. */
static int test_stale_snapshot_does_not_set_ac(void)
{
	volatile uint8_t mm = 0;
	uint8_t stale = OTHER_BITS | EC_BATT_FLAG_AC_PRESENT; /* curr->ac = 1 */

	reset(0); /* extpower_handle_update() cleared it and raised the event */
	battery_write_flags(&mm, stale, ac_now);
	TEST_ASSERT(!(mm & EC_BATT_FLAG_AC_PRESENT));
	/* And the other way: the adapter is in, the snapshot is old. */
	reset(1);
	battery_write_flags(&mm, OTHER_BITS, ac_now);
	TEST_ASSERT(mm & EC_BATT_FLAG_AC_PRESENT);
	return EC_SUCCESS;
}

/* The unplug lands between the read and the store. */
static int test_change_during_the_write(void)
{
	volatile uint8_t mm = 0;

	reset(1);
	flip_after_reads = 0; /* the first read says 1, the check after says 0 */
	battery_write_flags(&mm, OTHER_BITS | EC_BATT_FLAG_AC_PRESENT, ac_now);
	TEST_ASSERT(!ac_state);
	TEST_ASSERT(!(mm & EC_BATT_FLAG_AC_PRESENT));
	TEST_EQ(mm & OTHER_BITS, OTHER_BITS, "%x");

	reset(0);
	flip_after_reads = 0;
	battery_write_flags(&mm, OTHER_BITS, ac_now);
	TEST_ASSERT(ac_state);
	TEST_ASSERT(mm & EC_BATT_FLAG_AC_PRESENT);
	return EC_SUCCESS;
}

void run_test(int argc, const char **argv)
{
	RUN_TEST(test_other_bits_untouched);
	RUN_TEST(test_stale_snapshot_does_not_set_ac);
	RUN_TEST(test_change_during_the_write);
	test_print_result();
}
