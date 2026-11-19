/* Copyright 2026 The ChromiumOS Authors
 * Use of this source code is governed by a BSD-style license that can be
 * found in the LICENSE file.
 *
 * Charge current derating by battery temperature, without any EC dependency
 * so that it can be tested on the host (test/redrix_charge_temp.c).
 *
 * Origin of the numbers:
 *  - 0 and 45 C: the charging window of the battery vendor profile
 *    (board/redrix/battery.c, charging_min_c / charging_max_c). Outside it
 *    the charge stops (CONFIG_BATTERY_CHECK_CHARGE_TEMP_LIMITS, upstream).
 *  - JEITA guideline (April 2007), as TI's application note SLYT365 and fuel
 *    gauge guide SLUUB65B summarise it: below 10 C ("cool") the charge current
 *    is halved or lower, 10-45 C is the normal zone.
 *  - 40 C: our own margin. The vendor profile stops at 45 C; from 40 C the
 *    charge current is halved so that the pack does not heat itself up to
 *    the stop. Not a vendor figure. PENDING USER CONFIRMATION: this is the
 *    only place the threshold is defined (CHARGE_TEMP_WARM_FROM_C); the
 *    hysteresis and the test follow it.
 *  - 2 C of hysteresis around each edge, so that a reading that jitters by
 *    a degree does not switch the current back and forth.
 */

#ifndef __CROS_EC_REDRIX_CHARGE_TEMP_POLICY_H
#define __CROS_EC_REDRIX_CHARGE_TEMP_POLICY_H

#include <stdbool.h>

#define CHARGE_TEMP_COOL_BELOW_C 10
#define CHARGE_TEMP_WARM_FROM_C 40
#define CHARGE_TEMP_HYST_C 2

/*
 * Current to ask the charger for.
 *
 * @param requested_ma	current the battery asks for
 * @param temp_c	battery temperature, degrees Celsius
 * @param derated	in/out: the derating was active at the last call
 *			(keeps the hysteresis)
 */
static inline int charge_temp_policy_current(int requested_ma, int temp_c,
					     bool *derated)
{
	bool cool_on = temp_c < CHARGE_TEMP_COOL_BELOW_C;
	bool cool_hold = temp_c < CHARGE_TEMP_COOL_BELOW_C + CHARGE_TEMP_HYST_C;
	bool warm_on = temp_c >= CHARGE_TEMP_WARM_FROM_C;
	bool warm_hold = temp_c >= CHARGE_TEMP_WARM_FROM_C - CHARGE_TEMP_HYST_C;

	if (requested_ma <= 0) {
		*derated = false;
		return requested_ma;
	}
	if (*derated)
		*derated = cool_hold || warm_hold;
	else
		*derated = cool_on || warm_on;
	return *derated ? requested_ma / 2 : requested_ma;
}

#endif /* __CROS_EC_REDRIX_CHARGE_TEMP_POLICY_H */
