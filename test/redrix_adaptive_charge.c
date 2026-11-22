/* Copyright 2026 The ChromiumOS Authors
 * Use of this source code is governed by a BSD-style license that can be
 * found in the LICENSE file.
 *
 * Test the Redrix adaptive charging policy (board/redrix/adaptive_charge_policy.h).
 */

#include "../board/redrix/adaptive_charge_policy.h"
#include "test_util.h"
#include "util.h"

static int test_idle_does_nothing(void)
{
	struct adaptive_charge s = { 0 };

	TEST_EQ(adaptive_charge_step(&s, 1000, true), ADAPTIVE_CHARGE_NOTHING, "%d");
	TEST_EQ(adaptive_charge_next_s(&s, 1000), 0, "%d");
	TEST_EQ(adaptive_charge_cancel(&s), ADAPTIVE_CHARGE_NOTHING, "%d");
	return EC_SUCCESS;
}

static int test_bounds(void)
{
	struct adaptive_charge s = { 0 };

	TEST_ASSERT(!adaptive_charge_arm(&s, 10, ADAPTIVE_CHARGE_MAX_START_S + 1, 3600));
	TEST_ASSERT(!adaptive_charge_arm(&s, 10, 0, ADAPTIVE_CHARGE_MIN_HOLD_S - 1));
	TEST_ASSERT(!adaptive_charge_arm(&s, 10, 0, ADAPTIVE_CHARGE_MAX_HOLD_S + 1));
	TEST_EQ(s.phase, ADAPTIVE_CHARGE_IDLE, "%d");
	TEST_ASSERT(adaptive_charge_arm(&s, 10, ADAPTIVE_CHARGE_MAX_START_S, ADAPTIVE_CHARGE_MAX_HOLD_S));
	TEST_ASSERT(adaptive_charge_arm(&s, 10, 0, ADAPTIVE_CHARGE_MIN_HOLD_S));
	return EC_SUCCESS;
}

static int test_lift_at_start_then_put_back_at_end(void)
{
	struct adaptive_charge s = { 0 };

	TEST_ASSERT(adaptive_charge_arm(&s, 100, 1000, 3600));
	TEST_EQ(s.phase, ADAPTIVE_CHARGE_ARMED, "%d");
	TEST_EQ(adaptive_charge_step(&s, 1099, true), ADAPTIVE_CHARGE_NOTHING, "%d");
	TEST_EQ(adaptive_charge_step(&s, 1100, true), ADAPTIVE_CHARGE_LIFT, "%d");
	TEST_EQ(s.phase, ADAPTIVE_CHARGE_BOOSTED, "%d");
	/* Not lifted twice. */
	TEST_EQ(adaptive_charge_step(&s, 1101, true), ADAPTIVE_CHARGE_NOTHING, "%d");
	TEST_EQ(adaptive_charge_step(&s, 4699, true), ADAPTIVE_CHARGE_NOTHING, "%d");
	TEST_EQ(adaptive_charge_step(&s, 4700, true), ADAPTIVE_CHARGE_PUT_BACK, "%d");
	TEST_EQ(s.phase, ADAPTIVE_CHARGE_IDLE, "%d");
	TEST_EQ(adaptive_charge_step(&s, 4701, true), ADAPTIVE_CHARGE_NOTHING, "%d");
	return EC_SUCCESS;
}

static int test_no_power_waits_then_expires(void)
{
	struct adaptive_charge s = { 0 };

	TEST_ASSERT(adaptive_charge_arm(&s, 0, 100, 1000));
	/* Window open, no power: still armed, nothing lifted. */
	TEST_EQ(adaptive_charge_step(&s, 200, false), ADAPTIVE_CHARGE_NOTHING, "%d");
	TEST_EQ(s.phase, ADAPTIVE_CHARGE_ARMED, "%d");
	/* Plugged in mid-window: lifted at once. */
	TEST_EQ(adaptive_charge_step(&s, 300, true), ADAPTIVE_CHARGE_LIFT, "%d");

	/* Never plugged in: the request ends with its window, nothing to put back. */
	TEST_ASSERT(adaptive_charge_arm(&s, 5000, 0, 100));
	s.phase = ADAPTIVE_CHARGE_ARMED;
	TEST_EQ(adaptive_charge_step(&s, 5100, false), ADAPTIVE_CHARGE_NOTHING, "%d");
	TEST_EQ(s.phase, ADAPTIVE_CHARGE_IDLE, "%d");
	return EC_SUCCESS;
}

static int test_unplug_puts_back(void)
{
	struct adaptive_charge s = { 0 };

	TEST_ASSERT(adaptive_charge_arm(&s, 0, 0, 3600));
	TEST_EQ(adaptive_charge_step(&s, 1, true), ADAPTIVE_CHARGE_LIFT, "%d");
	TEST_EQ(adaptive_charge_step(&s, 50, false), ADAPTIVE_CHARGE_PUT_BACK, "%d");
	TEST_EQ(s.phase, ADAPTIVE_CHARGE_IDLE, "%d");
	/* Plugged in again inside the old window: nothing asked any more. */
	TEST_EQ(adaptive_charge_step(&s, 60, true), ADAPTIVE_CHARGE_NOTHING, "%d");
	return EC_SUCCESS;
}

static int test_cancel(void)
{
	struct adaptive_charge s = { 0 };

	TEST_ASSERT(adaptive_charge_arm(&s, 0, 500, 3600));
	TEST_EQ(adaptive_charge_cancel(&s), ADAPTIVE_CHARGE_NOTHING, "%d");
	TEST_EQ(adaptive_charge_step(&s, 600, true), ADAPTIVE_CHARGE_NOTHING, "%d");
	TEST_ASSERT(adaptive_charge_arm(&s, 0, 0, 3600));
	TEST_EQ(adaptive_charge_step(&s, 1, true), ADAPTIVE_CHARGE_LIFT, "%d");
	TEST_EQ(adaptive_charge_cancel(&s), ADAPTIVE_CHARGE_PUT_BACK, "%d");
	return EC_SUCCESS;
}

static int test_new_request_while_boosted_moves_the_end(void)
{
	struct adaptive_charge s = { 0 };

	TEST_ASSERT(adaptive_charge_arm(&s, 0, 0, 600));
	TEST_EQ(adaptive_charge_step(&s, 1, true), ADAPTIVE_CHARGE_LIFT, "%d");
	TEST_ASSERT(adaptive_charge_arm(&s, 500, 0, 600));
	TEST_EQ(s.phase, ADAPTIVE_CHARGE_BOOSTED, "%d");
	TEST_EQ(adaptive_charge_step(&s, 700, true), ADAPTIVE_CHARGE_NOTHING, "%d");
	TEST_EQ(adaptive_charge_step(&s, 1100, true), ADAPTIVE_CHARGE_PUT_BACK, "%d");
	return EC_SUCCESS;
}

static int test_next_wakeup(void)
{
	struct adaptive_charge s = { 0 };

	TEST_ASSERT(adaptive_charge_arm(&s, 0, 5000, 3600));
	/* Far away: capped. */
	TEST_EQ(adaptive_charge_next_s(&s, 0), ADAPTIVE_CHARGE_MAX_STEP_S, "%d");
	/* Close: exactly the start. */
	TEST_EQ(adaptive_charge_next_s(&s, 4990), 10, "%d");
	TEST_EQ(adaptive_charge_step(&s, 5000, true), ADAPTIVE_CHARGE_LIFT, "%d");
	TEST_EQ(adaptive_charge_next_s(&s, 5000), ADAPTIVE_CHARGE_MAX_STEP_S, "%d");
	TEST_EQ(adaptive_charge_next_s(&s, 8590), 10, "%d");
	/* Window open without power: waits for the end (the AC hook does the rest). */
	TEST_ASSERT(adaptive_charge_arm(&s, 20000, 0, 100));
	s.phase = ADAPTIVE_CHARGE_ARMED;
	TEST_EQ(adaptive_charge_next_s(&s, 20050), 50, "%d");
	return EC_SUCCESS;
}

void run_test(int argc, const char **argv)
{
	RUN_TEST(test_idle_does_nothing);
	RUN_TEST(test_bounds);
	RUN_TEST(test_lift_at_start_then_put_back_at_end);
	RUN_TEST(test_no_power_waits_then_expires);
	RUN_TEST(test_unplug_puts_back);
	RUN_TEST(test_cancel);
	RUN_TEST(test_new_request_while_boosted_moves_the_end);
	RUN_TEST(test_next_wakeup);
	test_print_result();
}
