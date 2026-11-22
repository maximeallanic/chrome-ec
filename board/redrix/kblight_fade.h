/* Copyright 2026 The ChromiumOS Authors
 * Use of this source code is governed by a BSD-style license that can be
 * found in the LICENSE file.
 *
 * What the lid fade (lid_fade.c) asks of the keyboard backlight fade.
 */

#ifndef __CROS_EC_REDRIX_KBLIGHT_FADE_H
#define __CROS_EC_REDRIX_KBLIGHT_FADE_H

#include <stdbool.h>

/*
 * Dim the level asked for by a lid fade factor (lid_fade.h). The level
 * follows it at once, or in the usual fade when `fade` is set.
 */
void kblight_fade_set_lid_factor(int factor, bool fade);

/*
 * Let the backlight be lit while the AP is suspended (the S3 window of the
 * lid fade), or stop it; deep sleep is held off while it is lit so.
 */
void kblight_fade_allow_suspended(bool allow);

/*
 * The automatic backlight (auto_kblight.c) sets the level, in percent, and
 * the level the host asks for is ignored until it gives the backlight back
 * with a negative value (the last level the host asked for returns).
 */
void kblight_fade_set_auto(int percent);

#endif /* __CROS_EC_REDRIX_KBLIGHT_FADE_H */
