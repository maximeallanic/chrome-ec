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
 *
 * The same detector also runs while the AP is awake (S0), with a short stillness
 * (AUTO_KBLIGHT_MOTION_STILL_MS), when the automatic keyboard backlight asks for
 * it (redrix_auto_kblight_motion_wanted()): a move after the idle delay lights the
 * keyboard again. Suspend and S0 never overlap, so they share the state and the
 * queue; every change of mode starts the detector afresh. In S0 the detector does
 * not touch the host: it only calls redrix_auto_kblight_motion().
 *
 * Who runs where: the chipset hooks run on the HOOKS task, the samples come
 * from the MOTIONSENSE task. The detector and its queue belong to the
 * MOTIONSENSE task alone; a hook only raises a flag that the task consumes
 * before its next sample.
 */

#include "accelgyro.h"
#include "atomic.h"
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
#include "util.h"

#ifdef CONFIG_REDRIX_AUTO_KBLIGHT
#include "auto_kblight_policy.h"
#include "keyboard_scan.h"
#endif

#define MOTION_WAKE_EVENT EC_HOST_EVENT_MASK(EC_HOST_EVENT_BODY_DETECT_CHANGE)

/* Period assumed when the sensor does not report its rate: the S3 ec_rate. */
#define MOTION_WAKE_DEFAULT_PERIOD_MS 100

/* Owned by the MOTIONSENSE task. */
static struct motion_wake_state state;
static struct motion_wake_queue queue;

/* Written by the HOOKS task (and the console), read by MOTIONSENSE. */
static volatile bool suspended;
static atomic_t reset_requested;
static int enabled = 1;
/* Owned by the MOTIONSENSE task: what the detector was fed for last time. */
static bool listening;

/* Is the detector fed: suspended (wake the AP), or awake for the keyboard light. */
static bool is_listening(void)
{
	if (!enabled)
		return false;
#ifdef CONFIG_REDRIX_AUTO_KBLIGHT
	if (!suspended)
		return redrix_auto_kblight_motion_wanted();
#endif
	return suspended;
}

static uint32_t still_ms_now(void)
{
#ifdef CONFIG_REDRIX_AUTO_KBLIGHT
	if (!suspended)
		return AUTO_KBLIGHT_MOTION_STILL_MS;
#endif
	return CONFIG_MOTION_WAKE_STILL_MS;
}

/*
 * Called by the sensor driver, on the MOTIONSENSE task and deep inside its
 * interrupt handler: queue the sample and return, the stack has no room for
 * more.
 */
void motion_wake_sensor_sample(const struct motion_sensor_t *sensor,
			       const int16_t *xyz)
{
	int sample[3] = { xyz[0], xyz[1], xyz[2] };

	if (!is_listening())
		return;
	motion_wake_queue_push(&queue, sample);
}

/* Time one sample stands for, from the rate the sensor really runs at. */
static uint32_t sample_period_ms(const struct motion_sensor_t *sensor)
{
	int odr_mhz = sensor->drv->get_data_rate(sensor);

	if (odr_mhz <= 0)
		return MOTION_WAKE_DEFAULT_PERIOD_MS;
	return 1000000 / odr_mhz;
}

void motion_wake_sensor_data(const struct motion_sensor_t *sensor)
{
	bool now_listening = is_listening();
	int xyz[3];

	/* A change of mode (suspend, resume, the light policy) starts afresh. */
	if (atomic_clear(&reset_requested) || now_listening != listening) {
		motion_wake_reset(&state);
		motion_wake_queue_reset(&queue);
	}
	listening = now_listening;
	if (!IS_ENABLED(CONFIG_ACCEL_FIFO) && now_listening)
		motion_wake_queue_push(&queue, sensor->xyz);
	if (!now_listening) {
		motion_wake_queue_reset(&queue);
		return;
	}
	if (queue.lost) {
		/* Samples are missing: what follows is not a continuation. */
		queue.lost = false;
		motion_wake_reset(&state);
	}

	while (motion_wake_queue_pop(&queue, xyz)) {
		if (!motion_wake_update_still(
			    &state, xyz, sensor->current_range,
			    sample_period_ms(sensor),
			    motion_wake_posture_ok(lid_is_open(),
						   tablet_get_mode(),
						   motion_lid_get_angle()),
			    still_ms_now()))
			continue;
#ifdef CONFIG_REDRIX_AUTO_KBLIGHT
		if (!suspended) {
			/* Awake: the keyboard light decides, on the HOOKS task. */
			redrix_auto_kblight_motion();
			motion_wake_queue_reset(&queue);
			return;
		}
#endif
		/*
		 * Runs on the MOTIONSENSE task, whose stack is
		 * VENTI_TASK_STACK_SIZE (928 bytes). No print of our own:
		 * host_set_events() already logs the event. The samples are
		 * queued by the driver and consumed here, once it has returned,
		 * so its FIFO buffer is not on the stack. The worst chain of the
		 * task stays the one through cprints() from fifo_stage_unit():
		 * 492 bytes with this feature, as measured on the RW ELF by
		 * post-install/firmware/ec-stack-depth.py (driver calls through
		 * pointers are not followed, and motion_wake_sensor_sample() is
		 * a leaf off the same frame as that chain).
		 */
		host_set_single_event(EC_HOST_EVENT_BODY_DETECT_CHANGE);
		/* The detector disarmed itself: the rest is old news. */
		motion_wake_queue_reset(&queue);
		return;
	}
}

static void motion_wake_suspend(void)
{
	/* The task resets the detector: it may be using it right now. */
	atomic_or(&reset_requested, 1);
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
