/* Copyright 2026 The ChromiumOS Authors
 * Use of this source code is governed by a BSD-style license that can be
 * found in the LICENSE file.
 *
 * Test the Redrix USB-C policy (board/redrix/usbc_policy.h).
 */

#include "../board/redrix/usbc_policy.h"
#include "test_util.h"
#include "util.h"

static struct usbc_policy fresh(void)
{
	struct usbc_policy p;

	usbc_policy_reset(&p);
	return p;
}

#define UW(mv, ma) ((mv) * (ma))

static int test_defaults_change_nothing(void)
{
	struct usbc_policy p = fresh();
	int port, percent;

	for (port = 0; port < USBC_POLICY_PORTS; port++) {
		TEST_EQ(usbc_policy_bonus_uw(&p, port, UW(20000, 3000)), 0, "%d");
		TEST_EQ(p.limit_ma[port], 0, "%d");
		for (percent = 0; percent <= 100; percent += 10) {
			TEST_ASSERT(!usbc_policy_s5_allowed(&p, port, true, percent));
			TEST_ASSERT(!usbc_policy_s5_allowed(&p, port, false, percent));
			TEST_ASSERT(!usbc_policy_hibernate_hold(&p, true, percent, true));
		}
	}
	/* A port that does not exist is not a port. */
	TEST_ASSERT(!usbc_policy_s5_allowed(&p, -1, true, 100));
	return EC_SUCCESS;
}

static int test_preferred_port_wins_only_with_enough_power(void)
{
	struct usbc_policy p = fresh();

	p.preferred_port = 1;
	/* A 65 W dock on the preferred port beats a 100 W charger. */
	TEST_ASSERT(usbc_policy_bonus_uw(&p, 1, UW(20000, 3250)) +
			    UW(20000, 3250) >
		    UW(20000, 5000));
	/* A 15 W dock does not: under the minimum, no bonus. */
	TEST_EQ(usbc_policy_bonus_uw(&p, 1, UW(5000, 3000)), 0, "%d");
	/* Just at the minimum (45 W) it does. */
	TEST_ASSERT(usbc_policy_bonus_uw(&p, 1, UW(15000, 3000)) > 0);
	TEST_EQ(usbc_policy_bonus_uw(&p, 1, UW(15000, 2999)), 0, "%d");
	/* The other port never gets one. */
	TEST_EQ(usbc_policy_bonus_uw(&p, 0, UW(20000, 5000)), 0, "%d");
	/* The bonus fits the charge manager's int whatever the power. */
	TEST_ASSERT((int64_t)USBC_POLICY_PREFERRED_BONUS_UW + UW(20000, 5000) <
		    0x7fffffff);
	return EC_SUCCESS;
}

static int test_preferred_minimum_is_the_hosts(void)
{
	struct usbc_policy p = fresh();

	p.preferred_port = 0;
	p.preferred_min_power_mw = 10000;
	TEST_ASSERT(usbc_policy_bonus_uw(&p, 0, UW(5000, 3000)) > 0);
	p.preferred_port = USBC_POLICY_NO_PORT;
	TEST_EQ(usbc_policy_bonus_uw(&p, 0, UW(20000, 5000)), 0, "%d");
	return EC_SUCCESS;
}

static int test_s5_on_ac_always_on_battery_above_the_minimum(void)
{
	struct usbc_policy p = fresh();
	int percent;

	p.s5_port = 0;
	for (percent = 0; percent <= 100; percent++) {
		TEST_ASSERT(usbc_policy_s5_allowed(&p, 0, true, percent));
		TEST_EQ(usbc_policy_s5_allowed(&p, 0, false, percent),
			percent >= USBC_POLICY_DEFAULT_S5_MIN_PERCENT, "%d");
		/* Only the chosen port. */
		TEST_ASSERT(!usbc_policy_s5_allowed(&p, 1, true, percent));
	}
	p.s5_min_percent = 60;
	TEST_ASSERT(!usbc_policy_s5_allowed(&p, 0, false, 59));
	TEST_ASSERT(usbc_policy_s5_allowed(&p, 0, false, 60));
	return EC_SUCCESS;
}

static int test_hibernate_hold_needs_a_device_and_a_battery(void)
{
	struct usbc_policy p = fresh();

	p.s5_port = 1;
	/* Powering a device from a healthy battery: stay awake. */
	TEST_ASSERT(usbc_policy_hibernate_hold(&p, false, 50, true));
	/* Nothing plugged: hibernate as before. */
	TEST_ASSERT(!usbc_policy_hibernate_hold(&p, false, 50, false));
	/* Battery under the minimum: hibernate, the device loses its power. */
	TEST_ASSERT(!usbc_policy_hibernate_hold(&p, false, 29, true));
	/* No S5 port chosen: never holds. */
	p.s5_port = USBC_POLICY_NO_PORT;
	TEST_ASSERT(!usbc_policy_hibernate_hold(&p, false, 50, true));
	return EC_SUCCESS;
}

static int test_limits_and_ports_are_validated(void)
{
	unsigned int ma;

	for (ma = 0; ma <= 5000; ma++)
		TEST_EQ(usbc_policy_limit_ok(ma),
			ma == 0 || ma == 500 || ma == 900 || ma == 1500, "%d");
	TEST_ASSERT(usbc_policy_port_ok(USBC_POLICY_NO_PORT));
	TEST_ASSERT(usbc_policy_port_ok(0));
	TEST_ASSERT(usbc_policy_port_ok(1));
	TEST_ASSERT(!usbc_policy_port_ok(2));
	TEST_ASSERT(!usbc_policy_port_ok(-2));
	return EC_SUCCESS;
}

void run_test(int argc, const char **argv)
{
	RUN_TEST(test_defaults_change_nothing);
	RUN_TEST(test_preferred_port_wins_only_with_enough_power);
	RUN_TEST(test_preferred_minimum_is_the_hosts);
	RUN_TEST(test_s5_on_ac_always_on_battery_above_the_minimum);
	RUN_TEST(test_hibernate_hold_needs_a_device_and_a_battery);
	RUN_TEST(test_limits_and_ports_are_validated);
	test_print_result();
}
