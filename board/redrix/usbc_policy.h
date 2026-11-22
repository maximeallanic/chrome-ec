/* Copyright 2026 The ChromiumOS Authors
 * Use of this source code is governed by a BSD-style license that can be
 * found in the LICENSE file.
 *
 * USB-C policy of Redrix beyond what the upstream stack does, without any EC
 * dependency so that it can be tested on the host (test/redrix_usbc_policy.c).
 * Three settings, all RAM only (an EC reset forgets them, the session sends
 * them again) and all off by default, so that nothing changes until the host
 * asks:
 *
 * 1. Preferred charge port. When a dock and a charger are both plugged, the
 *    charge manager takes the supplier of the highest priority (PD before
 *    Type-C current before BC1.2), then the one that offers the most power,
 *    then the port that already charges. The preferred port gets a bonus on
 *    the power it offers, so it wins that last comparison (equal priority)
 *    when it offers at least a minimum power: a weak dock does not beat a
 *    strong charger. The priority of the suppliers is not touched.
 *
 * 2. One port that powers a device while the machine is off (S5/G3). The
 *    port toggles between source and sink (DRP, the phone is powered, a
 *    charger charges the machine) instead of the sink-only state of S5. On
 *    AC always; on battery only while the charge is at least a minimum, and
 *    only for as long as a device really draws VBUS the EC does not hibernate
 *    after CONFIG_HIBERNATE_DELAY_SEC (10 min): with nothing plugged it
 *    hibernates as before.
 *
 * 3. A limit on the current offered to a device on a port: 500, 900 or 1500
 *    mA at 5 V, in the Source_Capabilities of a PD partner and in the Rp of a
 *    non-PD one. 0 gives the upstream behaviour back (1.5 A, 3 A to the one
 *    port that asks for it).
 */

#ifndef __CROS_EC_REDRIX_USBC_POLICY_H
#define __CROS_EC_REDRIX_USBC_POLICY_H

#include <stdbool.h>
#include <stdint.h>

#define USBC_POLICY_PORTS 2
#define USBC_POLICY_NO_PORT (-1)

/* Power the preferred port must offer to be preferred (mW). */
#define USBC_POLICY_DEFAULT_MIN_POWER_MW 45000
/* Charge the machine must keep to power a device off its battery (%). */
#define USBC_POLICY_DEFAULT_S5_MIN_PERCENT 30
/*
 * Added to the power (in uW, as the charge manager counts it: mA * mV) of the
 * preferred port: more than any charger (100 W = 1e8 uW), less than the room
 * left in an int.
 */
#define USBC_POLICY_PREFERRED_BONUS_UW 500000000

struct usbc_policy {
	int8_t preferred_port; /* USBC_POLICY_NO_PORT or 0..1 */
	uint8_t s5_min_percent;
	int8_t s5_port; /* USBC_POLICY_NO_PORT or 0..1 */
	uint8_t reserved;
	uint32_t preferred_min_power_mw;
	uint16_t limit_ma[USBC_POLICY_PORTS]; /* 0: no limit */
};

static inline bool usbc_policy_port_ok(int port)
{
	return port == USBC_POLICY_NO_PORT ||
	       (port >= 0 && port < USBC_POLICY_PORTS);
}

static inline void usbc_policy_reset(struct usbc_policy *p)
{
	p->preferred_port = USBC_POLICY_NO_PORT;
	p->s5_port = USBC_POLICY_NO_PORT;
	p->s5_min_percent = USBC_POLICY_DEFAULT_S5_MIN_PERCENT;
	p->reserved = 0;
	p->preferred_min_power_mw = USBC_POLICY_DEFAULT_MIN_POWER_MW;
	p->limit_ma[0] = p->limit_ma[1] = 0;
}

/* Bonus (uW) the charge manager adds to what @port offers (@power_uw). */
static inline int usbc_policy_bonus_uw(const struct usbc_policy *p, int port,
				       int power_uw)
{
	if (port != p->preferred_port || p->preferred_port < 0)
		return 0;
	/* power_uw / 1000 = mW: mA * mV is uW. */
	if (power_uw / 1000 < (int)p->preferred_min_power_mw)
		return 0;
	return USBC_POLICY_PREFERRED_BONUS_UW;
}

/* May @port source power while the machine is off? */
static inline bool usbc_policy_s5_allowed(const struct usbc_policy *p, int port,
					  bool ac, int percent)
{
	if (port < 0 || port != p->s5_port)
		return false;
	return ac || percent >= (int)p->s5_min_percent;
}

/* Hold the EC awake: a device is powered off the battery and still may be. */
static inline bool usbc_policy_hibernate_hold(const struct usbc_policy *p,
					      bool ac, int percent,
					      bool sourcing)
{
	return sourcing && p->s5_port >= 0 &&
	       usbc_policy_s5_allowed(p, p->s5_port, ac, percent);
}

/* A limit the stack can express: 0 (none) or one of 500, 900, 1500 mA. */
static inline bool usbc_policy_limit_ok(unsigned int ma)
{
	return ma == 0 || ma == 500 || ma == 900 || ma == 1500;
}

#endif /* __CROS_EC_REDRIX_USBC_POLICY_H */
