/* Copyright 2026 The ChromiumOS Authors
 * Use of this source code is governed by a BSD-style license that can be
 * found in the LICENSE file.
 *
 * Host command of the pending-notification LED blip (led_policy.h says what
 * it does). Vendor command 0x3E60. RAM only: an EC reset forgets it.
 */

#ifndef __CROS_EC_REDRIX_LED_NOTIFY_H
#define __CROS_EC_REDRIX_LED_NOTIFY_H

#include "ec_commands.h"

/* DECLARE_PRIVATE_HOST_COMMAND takes the offset from EC_CMD_BOARD_SPECIFIC_BASE. */
#define EC_CMD_REDRIX_LED_NOTIFY 0x60
#define EC_CMD_REDRIX_LED_NOTIFY_VALUE \
	EC_PRIVATE_HOST_COMMAND_VALUE(EC_CMD_REDRIX_LED_NOTIFY)

enum ec_redrix_led_notify_op {
	EC_REDRIX_LED_NOTIFY_GET = 0,
	/* A notification is pending for ttl_s seconds (1..3600): send again to keep it. */
	EC_REDRIX_LED_NOTIFY_SET = 1,
	EC_REDRIX_LED_NOTIFY_CLEAR = 2,
};

struct ec_params_redrix_led_notify {
	uint8_t op; /* enum ec_redrix_led_notify_op */
	uint8_t reserved;
	uint16_t ttl_s; /* SET */
} __ec_align4;

struct ec_response_redrix_led_notify {
	uint8_t pending; /* 1: the blip is armed (it shows while the chipset is not in S0) */
	uint8_t reserved;
	uint16_t remaining_s; /* seconds left, 0 when not pending */
} __ec_align4;

#endif /* __CROS_EC_REDRIX_LED_NOTIFY_H */
