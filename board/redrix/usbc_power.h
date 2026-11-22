/* Copyright 2026 The ChromiumOS Authors
 * Use of this source code is governed by a BSD-style license that can be
 * found in the LICENSE file.
 *
 * Host command of the USB-C policy (usbc_policy.h says what each setting
 * does). Vendor command 0x3E50. RAM only.
 */

#ifndef __CROS_EC_REDRIX_USBC_POWER_H
#define __CROS_EC_REDRIX_USBC_POWER_H

#include "ec_commands.h"

/* DECLARE_PRIVATE_HOST_COMMAND takes the offset from EC_CMD_BOARD_SPECIFIC_BASE. */
#define EC_CMD_REDRIX_USBC_POWER 0x50
#define EC_CMD_REDRIX_USBC_POWER_VALUE \
	EC_PRIVATE_HOST_COMMAND_VALUE(EC_CMD_REDRIX_USBC_POWER)

enum ec_redrix_usbc_power_op {
	EC_REDRIX_USBC_POWER_GET = 0,
	/* port -1/0/1, value = minimum power in mW (0: 45000) */
	EC_REDRIX_USBC_POWER_SET_PREFERRED = 1,
	/* port -1/0/1, value = minimum battery % on battery (0: 30) */
	EC_REDRIX_USBC_POWER_SET_S5_SOURCE = 2,
	/* port 0/1, value = 0, 500, 900 or 1500 mA */
	EC_REDRIX_USBC_POWER_SET_LIMIT = 3,
	/* everything back to the defaults */
	EC_REDRIX_USBC_POWER_RESET = 4,
};

struct ec_params_redrix_usbc_power {
	uint8_t op; /* enum ec_redrix_usbc_power_op */
	int8_t port;
	uint8_t reserved[2];
	uint32_t value;
} __ec_align4;

struct ec_response_redrix_usbc_power {
	int8_t preferred_port;
	int8_t s5_port;
	uint8_t s5_min_percent;
	uint8_t s5_active; /* the port is toggling to power a device while off */
	uint32_t preferred_min_power_mw;
	uint16_t limit_ma[2];
	int8_t charge_port; /* the port charging the machine, -1 none */
	uint8_t reserved[3];
} __ec_align4;

#endif /* __CROS_EC_REDRIX_USBC_POWER_H */
