/* Copyright 2026 The ChromiumOS Authors
 * Use of this source code is governed by a BSD-style license that can be
 * found in the LICENSE file.
 *
 * Host command of the adaptive charging (adaptive_charge_policy.h says what
 * it does). Vendor command 0x3E20.
 */

#ifndef __CROS_EC_REDRIX_ADAPTIVE_CHARGE_H
#define __CROS_EC_REDRIX_ADAPTIVE_CHARGE_H

#include "ec_commands.h"

/* DECLARE_PRIVATE_HOST_COMMAND takes the offset from EC_CMD_BOARD_SPECIFIC_BASE. */
#define EC_CMD_REDRIX_ADAPTIVE_CHARGE 0x20
#define EC_CMD_REDRIX_ADAPTIVE_CHARGE_VALUE \
	EC_PRIVATE_HOST_COMMAND_VALUE(EC_CMD_REDRIX_ADAPTIVE_CHARGE)

enum ec_redrix_adaptive_charge_op {
	EC_REDRIX_ADAPTIVE_CHARGE_GET = 0,
	/* Lift the band in start_in_s seconds, put it back hold_s after. */
	EC_REDRIX_ADAPTIVE_CHARGE_SET = 1,
	EC_REDRIX_ADAPTIVE_CHARGE_CANCEL = 2,
};

struct ec_params_redrix_adaptive_charge {
	uint8_t op; /* enum ec_redrix_adaptive_charge_op */
	uint8_t reserved[3];
	uint32_t start_in_s;
	uint32_t hold_s;
} __ec_align4;

struct ec_response_redrix_adaptive_charge {
	uint8_t phase; /* enum adaptive_charge_phase */
	uint8_t reserved[3];
	uint32_t start_in_s; /* 0 once the window has started */
	uint32_t end_in_s; /* 0 when idle */
} __ec_align4;

#endif /* __CROS_EC_REDRIX_ADAPTIVE_CHARGE_H */
