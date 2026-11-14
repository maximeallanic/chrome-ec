/* Copyright 2026 The ChromiumOS Authors
 * Use of this source code is governed by a BSD-style license that can be
 * found in the LICENSE file.
 *
 * Motion wake: glue between the motion sense task and the host event that
 * wakes the AP (algorithm in motion_wake.c).
 *
 * The event is EC_HOST_EVENT_BODY_DETECT_CHANGE. It only wakes the AP if the
 * firmware put it in the S3 (or S0ix) wake mask, and it is cleared by the EC
 * itself when the AP suspends and when it resumes: it is never reported to the
 * OS as a body detection change, and a stale one cannot wake the next sleep.
 */

#include "accelgyro.h"
#include "common.h"
#include "console.h"
#include "ec_commands.h"
#include "hooks.h"
#include "host_command.h"
#include "lid_switch.h"
#include "motion_lid.h"
#include "motion_sense.h"
#include "motion_wake.h"
#include "tablet_mode.h"
#include "timer.h"
#include "util.h"

#define MOTION_WAKE_EVENT EC_HOST_EVENT_MASK(EC_HOST_EVENT_BODY_DETECT_CHANGE)

static struct motion_wake_state state;
static bool suspended;
static int enabled = 1;

void motion_wake_sensor_data(const struct motion_sensor_t *sensor)
{
	if (!suspended || !enabled)
		return;
	if (!motion_wake_update(&state, sensor->xyz,
				sensor->current_range, get_time().val / MSEC,
				motion_wake_posture_ok(lid_is_open(),
						       tablet_get_mode(),
						       motion_lid_get_angle())))
		return;
	/*
	 * Runs on the MOTIONSENSE task, whose stack is VENTI_TASK_STACK_SIZE
	 * (928 bytes). No print of our own: host_set_events() already logs the
	 * event, so this path adds one frame (host_set_events, 32 bytes) to a
	 * chain the task already has through cprints(). Worst case measured on
	 * the RW ELF (post-install/firmware/ec-stack-depth.py): 492 bytes for
	 * motion_sense_task with this feature, 484 without; this path alone is
	 * about 452.
	 */
	host_set_single_event(EC_HOST_EVENT_BODY_DETECT_CHANGE);
}

static void motion_wake_suspend(void)
{
	motion_wake_reset(&state);
	host_clear_events(MOTION_WAKE_EVENT);
	suspended = true;
}
DECLARE_HOOK(HOOK_CHIPSET_SUSPEND, motion_wake_suspend, HOOK_PRIO_DEFAULT);

static void motion_wake_resume(void)
{
	suspended = false;
	host_clear_events(MOTION_WAKE_EVENT);
}
DECLARE_HOOK(HOOK_CHIPSET_RESUME, motion_wake_resume, HOOK_PRIO_DEFAULT);

static int command_motion_wake(int argc, const char **argv)
{
	if (argc > 1 && !parse_bool(argv[1], &enabled))
		return EC_ERROR_PARAM1;
	ccprintf("motion wake %sabled, %s, still %u ms of %u, armed %d\n",
		 enabled ? "en" : "dis", suspended ? "suspended" : "awake",
		 (unsigned int)state.still_ms, CONFIG_MOTION_WAKE_STILL_MS,
		 state.armed);
	return EC_SUCCESS;
}
DECLARE_CONSOLE_COMMAND(motionwake, command_motion_wake, "[on | off]",
			"Wake the AP on movement after stillness");
