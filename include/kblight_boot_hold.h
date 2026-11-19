/* Copyright 2026 The ChromiumOS Authors
 * Use of this source code is governed by a BSD-style license that can be
 * found in the LICENSE file.
 *
 * Keyboard backlight boot hold: when the AP is powered from off, the EC keeps
 * the keyboard dark until the firmware says its boot logo is on the screen
 * (a set request from the host: the ACPI write or the host command that the
 * payload sends at the very moment it starts to fade the panel in), so that
 * the screen and the keyboard come on together. A boot that never gets to the
 * logo releases the hold by itself after CONFIG_KBLIGHT_BOOT_HOLD_MS.
 *
 * Pure rule, so that it can be tested on the host.
 */

#ifndef __CROS_EC_KBLIGHT_BOOT_HOLD_H
#define __CROS_EC_KBLIGHT_BOOT_HOLD_H

#include <stdbool.h>

/*
 * Whether the keyboard backlight may be lit by the EC on its own (resume,
 * lid opening, end of the hold): the hold is over, the lid is open and the
 * host has asked for a level.
 */
static inline bool kblight_boot_hold_may_light(bool hold_active, bool lid_open,
					       int percent)
{
	return !hold_active && lid_open && percent > 0;
}

#endif /* __CROS_EC_KBLIGHT_BOOT_HOLD_H */
