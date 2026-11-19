/* Copyright 2026 The ChromiumOS Authors
 * Use of this source code is governed by a BSD-style license that can be
 * found in the LICENSE file.
 *
 * Write protection of the RW image in code RAM through the MPU, without any
 * EC dependency so that the arithmetic can be tested on the host
 * (test/redrix_code_guard.c). See code_guard.h for why: a CPU store into code
 * RAM then ends in a MemManage fault whose frame names the writer.
 *
 * Upstream does the same only when the flash is write protected, and with a
 * single call that cannot describe CONFIG_RO_SIZE (0x3f000) in two regions.
 * Here: region A is the first 7/8 of 256 KiB (srd drops the last 32 KiB),
 * region B is 32 KiB made of 4 KiB subregions, of which only those that hold
 * the end of the image are enabled.
 */

#ifndef __CROS_EC_REDRIX_CODE_RAM_TRAP_H
#define __CROS_EC_REDRIX_CODE_RAM_TRAP_H

#include <stdbool.h>
#include <stdint.h>

#define CODE_TRAP_A_SIZE_BIT 18 /* 256 KiB, at the base of code RAM */
#define CODE_TRAP_A_SRD 0x80 /* last 32 KiB not covered by A */
#define CODE_TRAP_B_OFFSET 0x38000 /* where A stops, from the base */
#define CODE_TRAP_B_SIZE_BIT 15 /* 32 KiB */
#define CODE_TRAP_B_SUB 0x1000

/*
 * Subregion-disable mask of region B for an image of image_size bytes from
 * the base of code RAM; false if the image does not fit A + B.
 */
static inline bool code_trap_b_srd(uint32_t image_size, uint8_t *srd)
{
	uint32_t tail, n;

	if (image_size <= CODE_TRAP_B_OFFSET) {
		*srd = 0xff; /* B covers nothing */
		return true;
	}
	tail = image_size - CODE_TRAP_B_OFFSET;
	n = (tail + CODE_TRAP_B_SUB - 1) / CODE_TRAP_B_SUB;
	if (n > 8)
		return false;
	*srd = (uint8_t)(0xffu << n);
	return true;
}

#endif /* __CROS_EC_REDRIX_CODE_RAM_TRAP_H */
