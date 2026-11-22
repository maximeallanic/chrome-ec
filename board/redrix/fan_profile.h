/* Copyright 2026 The ChromiumOS Authors
 * Use of this source code is governed by a BSD-style license that can be
 * found in the LICENSE file.
 *
 * Host command of the fan profiles (fan_policy.h says what they do). Vendor
 * command 0x3E40. The profile lives in RAM: an EC reset gives BALANCED back
 * and the session sends its choice again.
 */

#ifndef __CROS_EC_REDRIX_FAN_PROFILE_H
#define __CROS_EC_REDRIX_FAN_PROFILE_H

#include "ec_commands.h"

/* DECLARE_PRIVATE_HOST_COMMAND takes the offset from EC_CMD_BOARD_SPECIFIC_BASE. */
#define EC_CMD_REDRIX_FAN_PROFILE 0x40
#define EC_CMD_REDRIX_FAN_PROFILE_VALUE \
	EC_PRIVATE_HOST_COMMAND_VALUE(EC_CMD_REDRIX_FAN_PROFILE)

enum ec_redrix_fan_profile_op {
	EC_REDRIX_FAN_PROFILE_GET = 0,
	/* profile: enum fan_policy_profile (0 balanced, 1 quiet, 2 performance) */
	EC_REDRIX_FAN_PROFILE_SET = 1,
};

struct ec_params_redrix_fan_profile {
	uint8_t op; /* enum ec_redrix_fan_profile_op */
	uint8_t profile; /* SET */
	uint8_t reserved[2];
} __ec_align4;

struct ec_response_redrix_fan_profile {
	uint8_t profile; /* the profile in force */
	uint8_t level; /* current level of the fan table, 0..8 */
	uint8_t blind; /* 1: a temperature sensor is not trusted, floor on */
	uint8_t reserved;
} __ec_align4;

#endif /* __CROS_EC_REDRIX_FAN_PROFILE_H */
