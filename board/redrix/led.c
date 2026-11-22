/* Copyright 2021 The ChromiumOS Authors
 * Use of this source code is governed by a BSD-style license that can be
 * found in the LICENSE file.
 *
 * Power and battery LED control for Redrix. The policy lives in led_policy.h.
 */

#include "battery.h"
#include "charge_manager.h"
#include "charge_state.h"
#include "chipset.h"
#include "ec_commands.h"
#include "extpower.h"
#include "gpio.h"
#include "hooks.h"
#include "host_command.h"
#include "led_common.h"
#include "led_notify.h"
#include "led_policy.h"
#include "pwm.h"
#include "task.h"
#include "timer.h"

#include <stdint.h>

#define BAT_LED_ON 0
#define BAT_LED_OFF 1

const enum ec_led_id supported_led_ids[] = { EC_LED_ID_LEFT_LED,
					     EC_LED_ID_RIGHT_LED,
					     EC_LED_ID_POWER_LED };

const int supported_led_ids_count = ARRAY_SIZE(supported_led_ids);

enum led_color {
	LED_OFF = 0,
	LED_AMBER,
	LED_WHITE,
	LED_COLOR_COUNT /* Number of colors, not a color itself */
};

enum led_port { LEFT_PORT = 0, RIGHT_PORT };

static void led_set_color_battery(int port, enum led_color color)
{
	enum gpio_signal amber_led, white_led;

	amber_led = (port == RIGHT_PORT ? GPIO_C1_CHARGE_LED_AMBER_L :
					  GPIO_C0_CHARGE_LED_AMBER_L);
	white_led = (port == RIGHT_PORT ? GPIO_C1_CHARGE_LED_WHITE_L :
					  GPIO_C0_CHARGE_LED_WHITE_L);

	switch (color) {
	case LED_WHITE:
		gpio_set_level(white_led, BAT_LED_ON);
		gpio_set_level(amber_led, BAT_LED_OFF);
		break;
	case LED_AMBER:
		gpio_set_level(white_led, BAT_LED_OFF);
		gpio_set_level(amber_led, BAT_LED_ON);
		break;
	case LED_OFF:
		gpio_set_level(white_led, BAT_LED_OFF);
		gpio_set_level(amber_led, BAT_LED_OFF);
		break;
	default:
		break;
	}
}

/* Level the host last set (ectool led power ...), -1 if it never did. */
static int power_level_manual = -1;

static void led_set_power_level(int level)
{
	pwm_set_raw_duty(PWM_CH_PWR_LED, led_policy_power_duty(level));
}

void led_get_brightness_range(enum ec_led_id led_id, uint8_t *brightness_range)
{
	switch (led_id) {
	case EC_LED_ID_LEFT_LED:
		brightness_range[EC_LED_COLOR_WHITE] = 1;
		brightness_range[EC_LED_COLOR_AMBER] = 1;
		break;
	case EC_LED_ID_RIGHT_LED:
		brightness_range[EC_LED_COLOR_WHITE] = 1;
		brightness_range[EC_LED_COLOR_AMBER] = 1;
		break;
	case EC_LED_ID_POWER_LED:
		brightness_range[EC_LED_COLOR_WHITE] = 1;
		break;
	default:
		break;
	}
}

int led_set_brightness(enum ec_led_id led_id, const uint8_t *brightness)
{
	switch (led_id) {
	case EC_LED_ID_LEFT_LED:
		if (brightness[EC_LED_COLOR_WHITE] != 0)
			led_set_color_battery(LEFT_PORT, LED_WHITE);
		else if (brightness[EC_LED_COLOR_AMBER] != 0)
			led_set_color_battery(LEFT_PORT, LED_AMBER);
		else
			led_set_color_battery(LEFT_PORT, LED_OFF);
		break;
	case EC_LED_ID_RIGHT_LED:
		if (brightness[EC_LED_COLOR_WHITE] != 0)
			led_set_color_battery(RIGHT_PORT, LED_WHITE);
		else if (brightness[EC_LED_COLOR_AMBER] != 0)
			led_set_color_battery(RIGHT_PORT, LED_AMBER);
		else
			led_set_color_battery(RIGHT_PORT, LED_OFF);
		break;
	case EC_LED_ID_POWER_LED:
		if (brightness[EC_LED_COLOR_WHITE] != 0)
			power_level_manual = LED_POLICY_LEVEL_MAX;
		else
			power_level_manual = 0;
		/*
		 * The LED task outranks the host command task and runs as soon
		 * as it is woken, before the caller drops the automatic control
		 * (EC_CMD_LED_CONTROL does it after this function): do it here
		 * so that the task sees a manual LED, then show the level now
		 * instead of at the next tick.
		 */
		led_auto_control(EC_LED_ID_POWER_LED, 0);
		task_wake(TASK_ID_LED);
		break;
	default:
		return EC_ERROR_PARAM1;
	}

	return EC_SUCCESS;
}

/*
 * Show @color on the active charge port, every other port off; with no
 * active port (-1), all off. With @all_ports, every port shows @color.
 */
static void set_port_colors(enum led_color color, bool all_ports)
{
	int port = charge_manager_get_active_charge_port();

	if (led_auto_control_is_enabled(EC_LED_ID_RIGHT_LED))
		led_set_color_battery(RIGHT_PORT,
				      (all_ports || port == RIGHT_PORT) ?
					      color :
					      LED_OFF);
	if (led_auto_control_is_enabled(EC_LED_ID_LEFT_LED))
		led_set_color_battery(LEFT_PORT,
				      (all_ports || port == LEFT_PORT) ?
					      color :
					      LED_OFF);
}

/* End of the pending notification, in seconds of EC time, 0 if none. */
static uint32_t notify_until_s;

static uint32_t now_s(void)
{
	return (uint32_t)(get_time().val / SECOND);
}

static void led_set_battery(void)
{
	static unsigned int battery_ticks;
	struct led_policy_battery r;
	bool notify = led_policy_notify_pending(notify_until_s, now_s()) &&
		      !chipset_in_or_transitioning_to_state(CHIPSET_STATE_ON);

	r = led_policy_battery_notify(led_pwr_get_state(), extpower_is_present(),
				      charge_get_percent(), battery_ticks++,
				      notify);
	switch (r.color) {
	case LED_POLICY_OFF:
		set_port_colors(LED_OFF, r.all_ports);
		break;
	case LED_POLICY_AMBER:
		set_port_colors(LED_AMBER, r.all_ports);
		break;
	case LED_POLICY_WHITE:
		set_port_colors(LED_WHITE, r.all_ports);
		break;
	default:
		/* Charger not settled: leave the LEDs as they are. */
		break;
	}
}

/*
 * Mode of the chipset state it is in or heading to: HOOK_CHIPSET_RESUME and
 * _SUSPEND run in POWER_S3S0 and POWER_S0S3, where chipset_in_state() still
 * answers for neither S0 nor S3, which would dip the LED at every resume and
 * suspend and delay its fade.
 */
static enum led_policy_power_mode power_mode(void)
{
	if (chipset_in_or_transitioning_to_state(CHIPSET_STATE_ON))
		return LED_POLICY_POWER_ON;
	if (chipset_in_or_transitioning_to_state(CHIPSET_STATE_ANY_SUSPEND))
		return LED_POLICY_POWER_SUSPEND;
	return LED_POLICY_POWER_OFF;
}

/* State of the power LED, seeded by led_pwm_init(). */
static int power_level;
static uint16_t duty_written;
static bool duty_is_written;

/*
 * Step the power LED toward its target. Returns true while the level is still
 * fading: the LED task then comes back after LED_POLICY_POWER_TICK_MS. Once
 * the level is reached the power LED asks for nothing, in suspend included:
 * its level there is steady, so the sleeping EC is neither woken nor made to
 * rewrite the PWM duty for it.
 */
static bool led_set_power(void)
{
	uint16_t duty;
	int target;

	if (led_auto_control_is_enabled(EC_LED_ID_POWER_LED))
		target = led_policy_power_target(power_mode());
	else
		target = power_level_manual < 0 ? power_level :
						  power_level_manual;

	power_level = led_policy_power_step(power_level, target);
	duty = led_policy_power_duty(power_level);
	if (!duty_is_written || duty != duty_written) {
		pwm_set_raw_duty(PWM_CH_PWR_LED, duty);
		duty_written = duty;
		duty_is_written = true;
	}
	return power_level != target;
}

/*
 * Start the power LED where it already is. The EC can restart with the AP up
 * (jump from RO to RW, reboot_ec): coming up dark would fade the LED in
 * again. pwm_init() has just switched the PWM off, so this runs right after
 * it to keep that gap short.
 */
static void led_pwm_init(void)
{
	power_level = led_policy_power_target(power_mode());
	led_set_power_level(power_level);
	pwm_enable(PWM_CH_PWR_LED, 1);
}
DECLARE_HOOK(HOOK_INIT, led_pwm_init, HOOK_PRIO_POST_PWM);

/* The host took the LED back from the manual level: show the state now. */
void board_led_auto_control(void)
{
	task_wake(TASK_ID_LED);
}

/* A chipset transition starts a fade: wake the task instead of waiting. */
static void led_chipset_changed(void)
{
	task_wake(TASK_ID_LED);
}
DECLARE_HOOK(HOOK_CHIPSET_STARTUP, led_chipset_changed, HOOK_PRIO_DEFAULT);
DECLARE_HOOK(HOOK_CHIPSET_RESUME, led_chipset_changed, HOOK_PRIO_DEFAULT);
DECLARE_HOOK(HOOK_CHIPSET_SUSPEND, led_chipset_changed, HOOK_PRIO_DEFAULT);
DECLARE_HOOK(HOOK_CHIPSET_SHUTDOWN, led_chipset_changed, HOOK_PRIO_DEFAULT);

void led_task(void *u)
{
	uint32_t next_battery = get_time().le.lo;

	while (1) {
		uint32_t now = get_time().le.lo;
		bool fading = led_set_power();
		uint32_t wait;

		if (!time_after(next_battery, now)) {
			led_set_battery();
			next_battery = now + LED_POLICY_BATTERY_TICK_MS * MSEC;
		}

		wait = next_battery - now;
		if (fading && wait > LED_POLICY_POWER_TICK_MS * MSEC)
			wait = LED_POLICY_POWER_TICK_MS * MSEC;
		task_wait_event(wait);
	}
}

static enum ec_status host_led_notify(struct host_cmd_handler_args *args)
{
	const struct ec_params_redrix_led_notify *p = args->params;
	struct ec_response_redrix_led_notify *r = args->response;
	uint32_t now = now_s();

	switch (p->op) {
	case EC_REDRIX_LED_NOTIFY_GET:
		break;
	case EC_REDRIX_LED_NOTIFY_SET:
		if (p->ttl_s == 0 || p->ttl_s > LED_POLICY_NOTIFY_MAX_TTL_S)
			return EC_RES_INVALID_PARAM;
		/* ttl_s >= 1, so this is never the 0 of "none". */
		notify_until_s = now + p->ttl_s;
		break;
	case EC_REDRIX_LED_NOTIFY_CLEAR:
		notify_until_s = 0;
		break;
	default:
		return EC_RES_INVALID_PARAM;
	}
	r->pending = led_policy_notify_pending(notify_until_s, now);
	r->reserved = 0;
	r->remaining_s = r->pending ? notify_until_s - now : 0;
	args->response_size = sizeof(*r);
	return EC_RES_SUCCESS;
}
DECLARE_PRIVATE_HOST_COMMAND(EC_CMD_REDRIX_LED_NOTIFY, host_led_notify,
			     EC_VER_MASK(0));
