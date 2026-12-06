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
	/* screen_pct: what the session shows (offset_pct is obsolete, ignored) */
	EC_REDRIX_AUTO_KBLIGHT_SCREEN = 2,
	/* a pointer or touch event the EC does not see counts as a key */
	EC_REDRIX_AUTO_KBLIGHT_POKE = 3,
	/*
	 * enabled: a move of the laptop may light the keyboard again after the idle
	 * delay (motion relight). The session sends 0 while the user's screen is off
	 * or the option is off. On after an EC reset: the session sends it again.
	 */
	EC_REDRIX_AUTO_KBLIGHT_MOTION = 4,
	/*
	 * level: the user's ABSOLUTE keyboard level, 0..AUTO_KBLIGHT_LEVELS - 1 (the
	 * slider's notch), or AUTO_KBLIGHT_LEVEL_NONE to give the decision back to
	 * the policy. Answers with ec_response_redrix_auto_kblight_level. Refused
	 * (EC_RES_UNAVAILABLE) while the mode is off. An EC without this op answers
	 * EC_RES_INVALID_PARAM: the session falls back to the offset of its slider.
	 */
	EC_REDRIX_AUTO_KBLIGHT_LEVEL_SET = 5,
	/* Same answer, nothing changed: the level the slider should show. */
	EC_REDRIX_AUTO_KBLIGHT_LEVEL_GET = 6,
};

struct ec_params_redrix_auto_kblight {
	uint8_t op; /* enum ec_redrix_auto_kblight_op */
	uint8_t enabled; /* SET: the EC owns the keyboard backlight in S0 */
	uint8_t idle_s; /* SET: 0, never off for idleness */
	int8_t offset_pct; /* obsolete: kept for the layout, ignored since the absolute level */
	uint8_t screen_pct; /* SCREEN: 0..100, or AUTO_KBLIGHT_SCREEN_UNKNOWN */
	uint8_t level; /* LEVEL_SET */
	uint8_t reserved[2];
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

/* Flags of ec_response_redrix_auto_kblight_level. */
#define EC_REDRIX_AUTO_KBLIGHT_FLAG_CHOICE 0x01 /* the level is the user's */
#define EC_REDRIX_AUTO_KBLIGHT_FLAG_ACTIVE 0x02 /* the EC owns the light now */

struct ec_response_redrix_auto_kblight_level {
	/* What the slider shows: the user's level, else the policy's (idle and tablet mode do not count). */
	uint8_t level;
	uint8_t flags;
	uint8_t reserved[2];
} __ec_align4;

#endif /* __CROS_EC_REDRIX_AUTO_KBLIGHT_H */
