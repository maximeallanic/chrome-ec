/* Copyright 2026 The ChromiumOS Authors
 * Use of this source code is governed by a BSD-style license that can be
 * found in the LICENSE file.
 *
 * Makes the RW image in code RAM read only for the CPU, whether or not the
 * flash is write protected (code_ram_trap.h). A store that reaches it ends in
 * a MemManage fault, hence a panic whose PC and LR name the writer and whose
 * MMFAR the address; the journal keeps them (EC_JOURNAL_MPU_FAULT).
 *
 * What still writes code RAM on purpose: the download of an image by a jump
 * (system_jump_to_booter, which turns the MPU off first). A DMA, the host or
 * a cell going bad are not stopped; code_guard.c reports those.
 */

#include "code_ram_trap.h"
#include "common.h"
#include "console.h"
#include "cpu.h"
#include "hooks.h"
#include "mpu.h"
#include "mpu_private.h"
#include "system.h"

extern const void *__image_size;

static void code_ram_trap(void)
{
	uint8_t srd;
	int ra, rb;

	if (!has_mpu() || !code_trap_b_srd((uint32_t)(uintptr_t)&__image_size, &srd)) {
		ccprintf("[code RAM trap: no MPU or image too large]\n");
		return;
	}
	ra = mpu_update_region(REGION_STORAGE, CONFIG_PROGRAM_MEMORY_BASE,
			       CODE_TRAP_A_SIZE_BIT,
			       MPU_ATTR_RO_NO | MPU_ATTR_INTERNAL_SRAM, 1,
			       CODE_TRAP_A_SRD);
	rb = mpu_update_region(REGION_STORAGE2,
			       CONFIG_PROGRAM_MEMORY_BASE + CODE_TRAP_B_OFFSET,
			       CODE_TRAP_B_SIZE_BIT,
			       MPU_ATTR_RO_NO | MPU_ATTR_INTERNAL_SRAM, 1, srd);
	if (ra != EC_SUCCESS || rb != EC_SUCCESS) {
		mpu_disable();
		ccprintf("[code RAM trap failed: %d %d]\n", ra, rb);
		return;
	}
	mpu_enable();
	ccprintf("[code RAM trap on, region B srd %02x]\n", srd);
}
DECLARE_HOOK(HOOK_INIT, code_ram_trap, HOOK_PRIO_FIRST);
