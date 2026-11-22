/* Copyright 2026 The ChromiumOS Authors
 * Use of this source code is governed by a BSD-style license that can be
 * found in the LICENSE file.
 *
 * Adaptive charging of Redrix: lifts the battery sustain band for a window
 * the session asked for (adaptive_charge_policy.h). All decisions are taken
 * in the hook task, the host command only records the request and wakes it.
 */

#include "adaptive_charge.h"
#include "adaptive_charge_policy.h"
#include "charge_state.h"
#include "common.h"
#include "console.h"
#include "extpower.h"
#include "host_command.h"
#include "hooks.h"
#include "timer.h"
#include "util.h"

#define CPRINTS(format, args...) cprints(CC_CHARGER, "adaptive: " format, ##args)

static struct adaptive_charge state;

static uint32_t now_s(void)
{
	return (uint32_t)(get_time().val / SECOND);
}

static void adaptive_charge_run(void);
DECLARE_DEFERRED(adaptive_charge_run);

static void adaptive_charge_apply(enum adaptive_charge_action action)
{
	if (action == ADAPTIVE_CHARGE_LIFT) {
		CPRINTS("band lifted");
		charge_sustainer_release();
	} else if (action == ADAPTIVE_CHARGE_PUT_BACK) {
		CPRINTS("band put back");
		charge_sustainer_restore();
	}
}

static void adaptive_charge_run(void)
{
	uint32_t now = now_s();
	uint32_t next;

	adaptive_charge_apply(adaptive_charge_step(&state, now,
						   extpower_is_present()));
	next = adaptive_charge_next_s(&state, now);
	if (next)
		hook_call_deferred(&adaptive_charge_run_data,
				   (int)next * SECOND);
}

/* Plugged in or out: the window may open or must close. */
DECLARE_HOOK(HOOK_AC_CHANGE, adaptive_charge_run, HOOK_PRIO_DEFAULT);

static enum ec_status host_adaptive_charge(struct host_cmd_handler_args *args)
{
	const struct ec_params_redrix_adaptive_charge *p = args->params;
	struct ec_response_redrix_adaptive_charge *r = args->response;
	uint32_t now = now_s();

	switch (p->op) {
	case EC_REDRIX_ADAPTIVE_CHARGE_GET:
		break;
	case EC_REDRIX_ADAPTIVE_CHARGE_SET:
		if (!adaptive_charge_arm(&state, now, p->start_in_s, p->hold_s))
			return EC_RES_INVALID_PARAM;
		hook_call_deferred(&adaptive_charge_run_data, 0);
		break;
	case EC_REDRIX_ADAPTIVE_CHARGE_CANCEL:
		adaptive_charge_apply(adaptive_charge_cancel(&state));
		break;
	default:
		return EC_RES_INVALID_PARAM;
	}
	r->phase = state.phase;
	memset(r->reserved, 0, sizeof(r->reserved));
	r->start_in_s = state.phase != ADAPTIVE_CHARGE_IDLE &&
					(int32_t)(state.start_s - now) > 0 ?
				state.start_s - now :
				0;
	r->end_in_s = state.phase != ADAPTIVE_CHARGE_IDLE &&
				      (int32_t)(state.end_s - now) > 0 ?
			      state.end_s - now :
			      0;
	args->response_size = sizeof(*r);
	return EC_RES_SUCCESS;
}
DECLARE_PRIVATE_HOST_COMMAND(EC_CMD_REDRIX_ADAPTIVE_CHARGE,
			     host_adaptive_charge, EC_VER_MASK(0));
