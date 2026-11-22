/* Copyright 2026 The ChromiumOS Authors
 * Use of this source code is governed by a BSD-style license that can be
 * found in the LICENSE file.
 *
 * USB-C policy of Redrix: preferred charge port, one port that powers a
 * device while the machine is off, a limit on what a device is offered. The
 * decisions are in usbc_policy.h; the stack asks for them through the
 * overridable hooks the upstream code gives (board_charge_port_bonus_uw,
 * board_dpm_source_limit_ma, board_system_is_idle) and the host command only
 * records the settings.
 */

#include "battery.h"
#include "charge_manager.h"
#include "charge_state.h"
#include "chipset.h"
#include "common.h"
#include "console.h"
#include "extpower.h"
#include "hooks.h"
#include "host_command.h"
#include "timer.h"
#include "usb_pd.h"
#include "usbc_policy.h"
#include "usbc_power.h"
#include "usbc_ppc.h"
#include "util.h"

#define CPRINTS(format, args...) cprints(CC_USBPD, "usbc: " format, ##args)

/* While a device is powered with the machine off, look at the battery this often. */
#define S5_CHECK_S 30

static struct usbc_policy policy = {
	.preferred_port = USBC_POLICY_NO_PORT,
	.s5_port = USBC_POLICY_NO_PORT,
	.s5_min_percent = USBC_POLICY_DEFAULT_S5_MIN_PERCENT,
	.preferred_min_power_mw = USBC_POLICY_DEFAULT_MIN_POWER_MW,
};
/* The S5 port is toggling between source and sink now. */
static bool s5_active;

int board_charge_port_bonus_uw(int port, int power_uw)
{
	return usbc_policy_bonus_uw(&policy, port, power_uw);
}

int board_dpm_source_limit_ma(int port)
{
	return port >= 0 && port < USBC_POLICY_PORTS ? policy.limit_ma[port] : 0;
}

static void s5_update(void);
DECLARE_DEFERRED(s5_update);

/*
 * With the chipset off the stack makes every port a sink (pd_chipset_shutdown,
 * upstream). The S5 port toggles instead while the policy allows it, and goes
 * back to sink-only when it does not any more. The stack puts every port in
 * its suspend state again at the next startup, which ends this.
 */
static void s5_update(void)
{
	bool want;

	if (!chipset_in_or_transitioning_to_state(CHIPSET_STATE_ANY_OFF)) {
		s5_active = false;
		return;
	}
	want = usbc_policy_s5_allowed(&policy, policy.s5_port,
				      extpower_is_present(),
				      charge_get_percent());
	if (want != s5_active) {
		CPRINTS("C%d %s while off", policy.s5_port,
			want ? "powers a device" : "sink only");
		pd_set_dual_role(policy.s5_port,
				 want ? PD_DRP_TOGGLE_ON : PD_DRP_FORCE_SINK);
		s5_active = want;
	}
	if (s5_active)
		hook_call_deferred(&s5_update_data, S5_CHECK_S * SECOND);
}

/* After the stack's own shutdown hook (HOOK_PRIO_DEFAULT) has made the ports sinks. */
DECLARE_HOOK(HOOK_CHIPSET_SHUTDOWN, s5_update, HOOK_PRIO_DEFAULT + 1);
DECLARE_HOOK(HOOK_CHIPSET_STARTUP, s5_update, HOOK_PRIO_DEFAULT);
DECLARE_HOOK(HOOK_AC_CHANGE, s5_update, HOOK_PRIO_DEFAULT);

/*
 * G3 on battery: the EC hibernates 600 s after the shutdown (power/common.c).
 * That would cut a device it powers: while one draws VBUS and the battery is
 * above the minimum, look again in a minute instead. With nothing plugged,
 * or the battery low, it hibernates as before. (Upstream's own version only
 * adds the smart discharge zones, which the host never sets here.)
 */
enum critical_shutdown board_system_is_idle(uint64_t last_shutdown_time,
					    uint64_t *target, uint64_t now)
{
	if (now < *target)
		return CRITICAL_SHUTDOWN_IGNORE;
	if (s5_active &&
	    usbc_policy_hibernate_hold(&policy, extpower_is_present(),
				       charge_get_percent(),
				       ppc_is_sourcing_vbus(policy.s5_port))) {
		*target = now + 60 * SECOND;
		return CRITICAL_SHUTDOWN_IGNORE;
	}
	CPRINTS("hibernate after %d s off", (int)((now - last_shutdown_time) / SECOND));
	return CRITICAL_SHUTDOWN_HIBERNATE;
}

static void fill(struct ec_response_redrix_usbc_power *r)
{
	r->preferred_port = policy.preferred_port;
	r->s5_port = policy.s5_port;
	r->s5_min_percent = policy.s5_min_percent;
	r->s5_active = s5_active;
	r->preferred_min_power_mw = policy.preferred_min_power_mw;
	r->limit_ma[0] = policy.limit_ma[0];
	r->limit_ma[1] = policy.limit_ma[1];
	r->charge_port = charge_manager_get_active_charge_port();
	memset(r->reserved, 0, sizeof(r->reserved));
}

static enum ec_status host_usbc_power(struct host_cmd_handler_args *args)
{
	const struct ec_params_redrix_usbc_power *p = args->params;
	struct ec_response_redrix_usbc_power *r = args->response;
	int port = p->port;

	switch (p->op) {
	case EC_REDRIX_USBC_POWER_GET:
		break;
	case EC_REDRIX_USBC_POWER_SET_PREFERRED:
		if (!usbc_policy_port_ok(port))
			return EC_RES_INVALID_PARAM;
		policy.preferred_port = port;
		policy.preferred_min_power_mw =
			p->value ? p->value : USBC_POLICY_DEFAULT_MIN_POWER_MW;
		charge_manager_request_refresh();
		break;
	case EC_REDRIX_USBC_POWER_SET_S5_SOURCE:
		if (!usbc_policy_port_ok(port) || p->value > 100)
			return EC_RES_INVALID_PARAM;
		/* The port that changes first goes back to sink-only. */
		if (s5_active && policy.s5_port != port) {
			pd_set_dual_role(policy.s5_port, PD_DRP_FORCE_SINK);
			s5_active = false;
		}
		policy.s5_port = port;
		policy.s5_min_percent = p->value ?
						p->value :
						USBC_POLICY_DEFAULT_S5_MIN_PERCENT;
		hook_call_deferred(&s5_update_data, 0);
		break;
	case EC_REDRIX_USBC_POWER_SET_LIMIT:
		if (port < 0 || port >= USBC_POLICY_PORTS ||
		    !usbc_policy_limit_ok(p->value))
			return EC_RES_INVALID_PARAM;
		policy.limit_ma[port] = p->value;
		/* A partner that is already there reads the new offer. */
		if (pd_get_power_role(port) == PD_ROLE_SOURCE) {
			typec_select_src_current_limit_rp(
				port, typec_get_default_current_limit_rp(port));
			pd_dpm_request(port, DPM_REQUEST_SOURCE_CAP);
		}
		break;
	case EC_REDRIX_USBC_POWER_RESET:
		if (s5_active)
			pd_set_dual_role(policy.s5_port, PD_DRP_FORCE_SINK);
		s5_active = false;
		usbc_policy_reset(&policy);
		charge_manager_request_refresh();
		break;
	default:
		return EC_RES_INVALID_PARAM;
	}
	fill(r);
	args->response_size = sizeof(*r);
	return EC_RES_SUCCESS;
}
DECLARE_PRIVATE_HOST_COMMAND(EC_CMD_REDRIX_USBC_POWER, host_usbc_power,
			     EC_VER_MASK(0));
