/* Copyright 2026 The ChromiumOS Authors
 * Use of this source code is governed by a BSD-style license that can be
 * found in the LICENSE file.
 *
 * The AC_PRESENT bit of the battery flags the host reads (EC_MEMMAP_BATT_FLAG)
 * always follows the external power state at the time it is written.
 *
 * Why: the charge task copies the state into battery_dynamic[].flags (from
 * curr->ac, a snapshot of its last pass) and battery_update() later copies
 * that byte into the memory map. When the adapter is unplugged in between,
 * extpower_handle_update() has already cleared the bit and raised
 * AC_DISCONNECTED, and the stale copy then sets it again: the AP's _PSR reads
 * "online" when it handles the event, and nothing corrects it until the next
 * BATTERY_STATUS (seen 2026-11-07, 2026-11-14, 2026-11-20 on Redrix). Pure
 * and header-only so that it is tested on the host (test/battery_ac_flag.c).
 */

#ifndef __CROS_EC_BATTERY_AC_FLAG_H
#define __CROS_EC_BATTERY_AC_FLAG_H

#include "ec_commands.h"

#include <stdint.h>

/* The flags with AC_PRESENT set from `ac`, whatever the snapshot held. */
static inline uint8_t battery_flags_with_ac(uint8_t flags, int ac)
{
	return (flags & ~EC_BATT_FLAG_AC_PRESENT) |
	       (ac ? EC_BATT_FLAG_AC_PRESENT : 0);
}

/*
 * Write the flags byte of the memory map with the power state as it is when
 * the byte is written, and again after it if the state moved meanwhile (the
 * deferred extpower function may run between the read and the store, and it
 * updates the byte itself): the last write is the one that saw the final
 * state.
 */
static inline void battery_write_flags(volatile uint8_t *dst, uint8_t flags,
				       int (*ac_now)(void))
{
	int ac;

	do {
		ac = ac_now();
		*dst = battery_flags_with_ac(flags, ac);
	} while (ac != ac_now());
}

#endif /* __CROS_EC_BATTERY_AC_FLAG_H */
