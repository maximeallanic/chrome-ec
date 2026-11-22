/* Copyright 2026 The ChromiumOS Authors
 * Use of this source code is governed by a BSD-style license that can be
 * found in the LICENSE file.
 *
 * Host command and hooks of the automatic keyboard backlight
 * (auto_kblight_policy.h says what it does). Vendor command 0x3E30.
 */

#ifndef __CROS_EC_REDRIX_AUTO_KBLIGHT_H
#define __CROS_EC_REDRIX_AUTO_KBLIGHT_H

#include "auto_kblight_policy.h"
#include "ec_commands.h"

/* DECLARE_PRIVATE_HOST_COMMAND takes the offset from EC_CMD_BOARD_SPECIFIC_BASE. */
#define EC_CMD_REDRIX_AUTO_KBLIGHT 0x30
#define EC_CMD_REDRIX_AUTO_KBLIGHT_VALUE \
	EC_PRIVATE_HOST_COMMAND_VALUE(EC_CMD_REDRIX_AUTO_KBLIGHT)

enum ec_redrix_auto_kblight_op {
	EC_REDRIX_AUTO_KBLIGHT_GET = 0,
	/* enabled, idle_s and the tiers (a reset of the EC forgets them: sent again) */
	EC_REDRIX_AUTO_KBLIGHT_SET = 1,
	/* screen_pct and offset_pct: what the session shows, the user's offset */
	EC_REDRIX_AUTO_KBLIGHT_SCREEN = 2,
	/* a pointer or touch event the EC does not see counts as a key */
	EC_REDRIX_AUTO_KBLIGHT_POKE = 3,
	/*
	 * enabled: a move of the laptop may light the keyboard again after the idle
	 * delay (motion relight). The session sends 0 while the user's screen is off
	 * or the option is off. On after an EC reset: the session sends it again.
	 */
	EC_REDRIX_AUTO_KBLIGHT_MOTION = 4,
};

struct ec_params_redrix_auto_kblight {
	uint8_t op; /* enum ec_redrix_auto_kblight_op */
	uint8_t enabled; /* SET: the EC owns the keyboard backlight in S0 */
	uint8_t idle_s; /* SET: 0, never off for idleness */
	int8_t offset_pct; /* SCREEN: -50..50 */
	uint8_t screen_pct; /* SCREEN: 0..100, or AUTO_KBLIGHT_SCREEN_UNKNOWN */
	uint8_t reserved[3];
	struct auto_kblight_tier tiers[AUTO_KBLIGHT_TIERS]; /* SET */
} __ec_align4;

struct ec_response_redrix_auto_kblight {
	uint8_t enabled;
	uint8_t tier; /* index of the tier now */
	uint8_t screen_target_pct; /* what the tier asks of the screen */
	uint8_t kb_target_pct; /* what the keyboard is asked now */
	uint16_t lux;
	uint8_t motion; /* the motion relight is allowed (op MOTION) */
	uint8_t motion_count; /* keyboard relit by a move since the reset, wraps */
} __ec_align4;

#endif /* __CROS_EC_REDRIX_AUTO_KBLIGHT_H */
