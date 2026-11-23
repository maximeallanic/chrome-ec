/* Copyright 2021 The ChromiumOS Authors
 * Use of this source code is governed by a BSD-style license that can be
 * found in the LICENSE file.
 */

/* Redrix board configuration */

#ifndef __CROS_EC_BOARD_H
#define __CROS_EC_BOARD_H

#include "compile_time_macros.h"

/* Baseboard features */
#include "baseboard.h"

/* Increase tx buffer size. */
#undef CONFIG_UART_TX_BUF_SIZE
#define CONFIG_UART_TX_BUF_SIZE 8192

/*
 * This will happen automatically on NPCX9 ES2 and later. Do not remove
 * until we can confirm all earlier chips are out of service.
 */
#define CONFIG_HIBERNATE_PSL_VCC1_RST_WAKEUP

/*
 * Hibernate the EC 10 minutes after shutdown on battery instead of 1 hour (the
 * default): it then draws almost nothing. It wakes on the PSL inputs (AC,
 * power button, lid), as after any hibernation, and the charge band of the
 * sustainer is restored by charger_init() at that reset.
 */
#undef CONFIG_HIBERNATE_DELAY_SEC
#define CONFIG_HIBERNATE_DELAY_SEC 600

/*
 * Display charge = real charge. The defaults (full factor 97, host shutdown 4)
 * are Chrome OS powerd's convention: display = (real - 4) / 93, which made the
 * 75-80 band below hold the battery at 74-78 % as the ACPI battery of Linux
 * shows it. Nothing here depends on them: the EC shuts down on the real
 * charge (BATTERY_LEVEL_SHUTDOWN, 3 %), "full" is the real charge >= 90 % with
 * no current wanted by the battery (calc_is_full()); the display charge only
 * feeds the sustainer, battery_near_full() (charge LED) and EC_CMD_DISPLAY_SOC,
 * and the host shutdown percentage only the BATTERY_CRITICAL host event, which
 * now comes at 0 % instead of 4 %.
 */
#undef CONFIG_BATT_HOST_FULL_FACTOR
#define CONFIG_BATT_HOST_FULL_FACTOR 100
#undef CONFIG_BATT_HOST_SHUTDOWN_PERCENTAGE
#define CONFIG_BATT_HOST_SHUTDOWN_PERCENTAGE 0

/*
 * Hold the battery between 75 and 80 % (real charge) from every EC reset on (the sustainer
 * is RAM only): a machine switched off on AC no longer charges to 100 %.
 */
#define CONFIG_BATTERY_SUSTAINER_DEFAULT_LOWER 75
#define CONFIG_BATTERY_SUSTAINER_DEFAULT_UPPER 80

/*
 * Image size. The RW section is nearly full and the EC console only has an
 * output side on this machine (console_log): no UART or CCD cable, so nothing
 * types a command. Keep the commands, drop the argument and help strings.
 */
#undef CONFIG_CONSOLE_CMDHELP

/*
 * A failed ASSERT() panics with its file and line (panicinfo, console_log), as
 * before, without the text of the expression.
 */
#define CONFIG_DEBUG_ASSERT_BRIEF

/* Keyboard debug commands (8042 state, typematic, scan state, key presses). */
#undef CONFIG_CMD_KEYBOARD

/*
 * USB-C dump and test commands (pe, pdcable, tcpci_dump, ppc_dump, mfallow,
 * typec). The PD state machines, the pd console command and the host
 * commands do not depend on them.
 */
#undef CONFIG_CMD_USB_PD_PE
#undef CONFIG_CMD_USB_PD_CABLE
#undef CONFIG_CMD_TCPC_DUMP
#undef CONFIG_CMD_PPC_DUMP
#undef CONFIG_CMD_MFALLOW
#undef CONFIG_CMD_TYPEC

/*
 * Raw access commands: memory read/write and dump, I2C transfers and scan,
 * flash hash, CBI, shared memory, busy wait. The host commands behind
 * ectool (I2C_PASSTHRU, VBOOT_HASH, GET/SET_CROS_BOARD_INFO, ...) stay.
 */
#undef CONFIG_CMD_MD
#undef CONFIG_CMD_RW
#undef CONFIG_CMD_I2C_XFER
#undef CONFIG_CMD_I2C_SCAN
#undef CONFIG_CMD_HASH
#undef CONFIG_CMD_CBI
#undef CONFIG_CMD_SHMEM
#undef CONFIG_CMD_WAITMS

/*
 * Sensor, battery, charger and power diagnostics that only print or spoof
 * (accel*, battfake, battmfgacc, pwr_avg, chgsup, chargen, deviceevent,
 * hcdebug, powerindebug). The sensor, battery and charge code does not
 * depend on them.
 */
#undef CONFIG_CMD_ACCELS
#undef CONFIG_CMD_ACCEL_INFO
#undef CONFIG_CMD_ACCELSPOOF
#undef CONFIG_CMD_BATTFAKE
#undef CONFIG_CMD_BATT_MFG_ACCESS
#undef CONFIG_CMD_PWR_AVG
#undef CONFIG_CMD_CHARGE_SUPPLIER_INFO
#undef CONFIG_CMD_CHARGEN
#undef CONFIG_CMD_DEVICE_EVENT
#undef CONFIG_CMD_HCDEBUG
#undef CONFIG_CMD_POWERINDEBUG

/* Chipset */
#define CONFIG_CHIPSET_RESUME_INIT_HOOK

/* Sensors */
#define CONFIG_ACCEL_BMA255 /* Lid accel */
#define CONFIG_ACCEL_BMA4XX /* 2nd source Lid accel */
#define CONFIG_ACCELGYRO_LSM6DSM /* Base accel */
#define CONFIG_ACCEL_LSM6DSM_INT_EVENT \
	TASK_EVENT_MOTION_SENSOR_INTERRUPT(BASE_ACCEL)
#define CONFIG_LID_ANGLE
#define CONFIG_LID_ANGLE_UPDATE
#define CONFIG_LID_ANGLE_SENSOR_BASE BASE_ACCEL
#define CONFIG_LID_ANGLE_SENSOR_LID LID_ACCEL

/* TCS3400 ALS */
#define CONFIG_ALS
#define ALS_COUNT 1
#define CONFIG_ALS_TCS3400
#define CONFIG_ALS_TCS3400_INT_EVENT \
	TASK_EVENT_MOTION_SENSOR_INTERRUPT(CLEAR_ALS)

/* Enable sensor fifo, must also define the _SIZE and _THRES */
#define CONFIG_ACCEL_FIFO
/* FIFO size is in power of 2. */
#define CONFIG_ACCEL_FIFO_SIZE 256
/* Depends on how fast the AP boots and typical ODRs */
#define CONFIG_ACCEL_FIFO_THRES (CONFIG_ACCEL_FIFO_SIZE / 3)

/* Sensors without hardware FIFO are in forced mode */
#define CONFIG_ACCEL_FORCE_MODE_MASK (BIT(LID_ACCEL) | BIT(CLEAR_ALS))

/* WLC pins */
#ifdef SECTION_IS_RW
#define CONFIG_PERIPHERAL_CHARGER
#define CONFIG_DEVICE_EVENT
#define CONFIG_CTN730
#define CONFIG_MKBP_EVENT_WAKEUP_MASK (BIT(EC_MKBP_EVENT_PCHG))
#endif

/*
 * Wake S3 when the base of the open laptop is moved after 30 s of stillness
 * (common/motion_wake.c). The LSM6DSM base accelerometer is already sampled in
 * S3. Needs EC_HOST_EVENT_BODY_DETECT_CHANGE in the coreboot S3 wake mask.
 */
#ifdef SECTION_IS_RW
#define CONFIG_MOTION_WAKE
#define CONFIG_MOTION_WAKE_SENSOR BASE_ACCEL
#endif

/*
 * EC journal (board/redrix/ec_journal.c, docs/54 item 5), RW only: the noinit end
 * of RAM it lives in may not be used by RO. CONFIG_PANIC_LOG keeps the console
 * tail of a panic, CONFIG_CMD_AP_RESET_LOG the AP's recent resets, both
 * returned by upstream host commands. CONFIG_PRESERVE_LOGS is not set: it
 * links its data at the base of RAM, where the stock RO's bss is wiped.
 */
#ifdef SECTION_IS_RW
/*
 * Adaptive charging (board/redrix/adaptive_charge.c, docs/54 item 4): the
 * session asks the EC to lift the 75-80 % band for a window before the usual
 * time of unplugging. RW only: charge_state.c is shared with RO.
 */
#define CONFIG_REDRIX_ADAPTIVE_CHARGE
/*
 * Automatic keyboard backlight decided in the EC (board/redrix/auto_kblight.c,
 * docs/54 item 1). Off until the host enables it.
 */
#define CONFIG_REDRIX_AUTO_KBLIGHT
#define CONFIG_REDRIX_EC_JOURNAL
/* RW image in code RAM read only for the CPU (code_ram_trap.c): diagnosis of the bit flip at 0x1009d0ab */
#define CONFIG_REDRIX_CODE_RAM_TRAP
/*
 * Defective cell of the code RAM (docs/54, section "Case de code RAM defectueuse"): bit 2 of the
 * byte at 0x1009d0ab (offset 0x1d0ab of the RW image) is seen going from 0 to 1 by itself, on every
 * image, whatever is stored there. Nothing the EC executes or reads may be stored on it: 80 bytes
 * (the 16-byte row of the word and two rows on each side, in case the defect is wider than one
 * cell) are reserved at the offset 0x1d080 (0x1009d080 to 0x1009d0cf) and hold a word that traps if
 * executed (UDF.W #0 = 0xa000f7f0). Its bit 26 is 0, so a flip of the cell stays visible to
 * code_guard.c, which keeps signing the hole. build-ec.sh refuses an image where anything else
 * lies there (post-install/firmware/ec-badcell.py check).
 */
#define CONFIG_CODE_RAM_HOLE
#define CONFIG_CODE_RAM_HOLE_OFFSET 0x1d080
#define CONFIG_CODE_RAM_HOLE_SIZE 80
#define CONFIG_CODE_RAM_HOLE_FILL 0xa000f7f0
#define CONFIG_PANIC_LOG
#define CONFIG_PRESERVED_RING_BUF /* the panic log is built on it */
#define CONFIG_CMD_AP_RESET_LOG
#endif

/* USB Type A Features */
#define USB_PORT_COUNT 1
#define CONFIG_USB_PORT_POWER_DUMB

#undef CONFIG_CHARGER_INPUT_CURRENT_DERATE_PCT
#define CONFIG_CHARGER_INPUT_CURRENT_DERATE_PCT 6

/* USB Type C and USB PD defines */
#define CONFIG_USB_PD_REQUIRE_AP_MODE_ENTRY

#define CONFIG_IO_EXPANDER
#define CONFIG_IO_EXPANDER_NCT38XX
#define CONFIG_IO_EXPANDER_PORT_COUNT 2

#define CONFIG_USB_PD_FRS_PPC

#define CONFIG_USBC_RETIMER_INTEL_BB
/* A port that is a USB device (UFP) needs the PI3USB9201 D+/D- path closed after detection (gadget mode, tablet) */
#define CONFIG_BC12_PI3USB9201_USB_PATH_AFTER_UFP_DETECT

#define CONFIG_USBC_PPC_SYV682X
#define CONFIG_USBC_PPC_NX20P3483

/* TODO: b/193452481 - measure and check these values on redrix */
#define PD_POWER_SUPPLY_TURN_ON_DELAY 30000 /* us */
#define PD_POWER_SUPPLY_TURN_OFF_DELAY 30000 /* us */
#define PD_VCONN_SWAP_DELAY 5000 /* us */

/*
 * Passive USB-C cables only support up to 60W.
 */
#define CONFIG_USB_PD_OPERATING_POWER_MW 15000
#define CONFIG_USB_PD_MAX_POWER_MW 60000
#define CONFIG_USB_PD_MAX_CURRENT_MA 3000
#define CONFIG_USB_PD_MAX_VOLTAGE_MV 20000

/*
 * Macros for GPIO signals used in common code that don't match the
 * schematic names. Signal names in gpio.inc match the schematic and are
 * then redefined here to so it's more clear which signal is being used for
 * which purpose.
 */
#define GPIO_AC_PRESENT GPIO_ACOK_OD
#define GPIO_CPU_PROCHOT GPIO_EC_PROCHOT_ODL
#define GPIO_EC_INT_L GPIO_EC_PCH_INT_ODL
#define GPIO_ENABLE_BACKLIGHT GPIO_EC_EN_EDP_BL
#define GPIO_ENTERING_RW GPIO_EC_ENTERING_RW
#define GPIO_KBD_KSO2 GPIO_EC_KSO_02_INV
#define GPIO_PACKET_MODE_EN GPIO_EC_GSC_PACKET_MODE
#define GPIO_PCH_PWRBTN_L GPIO_EC_PCH_PWR_BTN_ODL
#define GPIO_PCH_RSMRST_L GPIO_EC_PCH_RSMRST_L
#define GPIO_PCH_RTCRST GPIO_EC_PCH_RTCRST
#define GPIO_PCH_SLP_S0_L GPIO_SYS_SLP_S0IX_L
#define GPIO_PCH_SLP_S3_L GPIO_SLP_S3_L
#define GPIO_TEMP_SENSOR_POWER GPIO_SEQ_EC_DSW_PWROK

/*
 * GPIO_EC_PCH_INT_ODL is used for MKBP events as well as a PCH wakeup
 * signal.
 */
#define GPIO_PCH_WAKE_L GPIO_EC_PCH_INT_ODL
#define GPIO_PG_EC_ALL_SYS_PWRGD GPIO_SEQ_EC_ALL_SYS_PG
#define GPIO_PG_EC_DSW_PWROK GPIO_SEQ_EC_DSW_PWROK
#define GPIO_PG_EC_RSMRST_ODL GPIO_SEQ_EC_RSMRST_ODL
#define GPIO_POWER_BUTTON_L GPIO_GSC_EC_PWR_BTN_ODL
#define GPIO_SYS_RESET_L GPIO_SYS_RST_ODL
#define GPIO_VOLUME_DOWN_L GPIO_EC_VOLDN_BTN_ODL
#define GPIO_VOLUME_UP_L GPIO_EC_VOLUP_BTN_ODL
#define GPIO_WP_L GPIO_EC_WP_ODL

#define GPIO_WLC_NRST_CONN GPIO_PEN_RST_L

/* System has back-lit keyboard */
#define CONFIG_PWM_KBLIGHT
/*
 * Register the keyboard backlight at EC init, not at chipset start-up: after
 * an EC software sync the EC jumps to RW with the AP already in S0, the
 * start-up hook never runs and the backlight would stay dark until the next
 * cold boot.
 */
#define CONFIG_KBLIGHT_HOOK_INIT
/*
 * From a cold boot the keyboard stays dark until the firmware sets its level
 * as its boot logo comes on (the screen fades in at that moment); a boot that
 * never gets there lights it at the level the OS left after this long.
 */
#define CONFIG_KBLIGHT_BOOT_HOLD_MS 10000

/*
 * PROCHOT also comes from the charger: while a USB-PD contract switches to
 * 20 V the input current is held at 125 mA and the charger asserts PROCHOT
 * for ~200 ms. Spinning the fans to 100 % then helps nothing, but a PROCHOT
 * that lasts (CPU or VR thermal limit) must still get them: boost after 500 ms
 * of continuous assertion, more than twice the glitch.
 */
#define CONFIG_THROTTLE_AP_FAN_DELAY_MS 500

/* I2C Bus Configuration */

#define I2C_PORT_SENSOR NPCX_I2C_PORT0_0

#define I2C_PORT_USB_C0_TCPC NPCX_I2C_PORT1_0
#define I2C_PORT_USB_C1_TCPC NPCX_I2C_PORT4_1

#define I2C_PORT_USB_C0_PPC NPCX_I2C_PORT2_0
#define I2C_PORT_USB_C1_PPC NPCX_I2C_PORT6_1

#define I2C_PORT_USB_C0_BC12 NPCX_I2C_PORT2_0
#define I2C_PORT_USB_C1_BC12 NPCX_I2C_PORT6_1

#define I2C_PORT_USB_C0_MUX NPCX_I2C_PORT3_0
#define I2C_PORT_USB_C1_MUX NPCX_I2C_PORT6_1

#define I2C_PORT_BATTERY NPCX_I2C_PORT5_0
#define I2C_PORT_CHARGER NPCX_I2C_PORT7_0
#define I2C_PORT_EEPROM NPCX_I2C_PORT7_0
#define I2C_PORT_WLC NPCX_I2C_PORT7_0

#define I2C_ADDR_EEPROM_FLAGS 0x50

/*
 * see b/174768555#comment22
 */
#define USBC_PORT_C0_BB_RETIMER_I2C_ADDR 0x56
#define USBC_PORT_C1_BB_RETIMER_I2C_ADDR 0x58

/* Enabling Thunderbolt-compatible mode */
#define CONFIG_USB_PD_TBT_COMPAT_MODE

/* Enabling USB4 mode */
#define CONFIG_USB_PD_USB4
#define CONFIG_USB_PD_DATA_RESET_MSG

/* Retimer */
#define CONFIG_USBC_RETIMER_FW_UPDATE

/* Thermal features */
#define CONFIG_THERMISTOR
#define CONFIG_TEMP_SENSOR
#define CONFIG_TEMP_SENSOR_POWER
#define CONFIG_STEINHART_HART_3V3_30K9_47K_4050B

/* Fan features */
#define CONFIG_FANS FAN_CH_COUNT
#define CONFIG_CUSTOM_FAN_CONTROL
/*
 * Do not spin the fans up on every S3 resume, AP start and AP reset: the
 * default (100 %) commanded 7300 rpm until the first thermal control run, up
 * to a second later. A 0 rpm target leaves the fan stopped (fan_set_rpm_target()
 * cuts the duty, fan_smart_control() returns STOPPED at duty 0 and target 0)
 * and board_override_fan_control() sets the speed at the next HOOK_SECOND.
 */
#undef CONFIG_FAN_INIT_SPEED
#define CONFIG_FAN_INIT_SPEED 0
#define RPM_DEVIATION 1

/* Charger defines */
#define CONFIG_CHARGER_BQ25720
/*
 * b/202915015: The IDCHG current limit is set in 512 mA steps.
 * The value set here is somewhat specific to the battery pack being
 * currently used. The limit here was set based on the battery's
 * discharge current limit and what was tested to prevent the AP
 * rebooting with low charge level batteries.
 */
#define CONFIG_CHARGER_BQ25710_IDCHG_LIMIT_MA 8192
#define CONFIG_CHARGER_BQ25720_VSYS_TH2_CUSTOM
#define CONFIG_CHARGER_BQ25720_VSYS_TH2_DV 70
#define CONFIG_CHARGE_RAMP_HW
#define CONFIG_CHARGER_BQ25710_SENSE_RESISTOR 10
#define CONFIG_CHARGER_BQ25710_SENSE_RESISTOR_AC 10
#define CONFIG_CHARGER_PROFILE_OVERRIDE
/*
 * Stop charging outside the 0-45 C window of the battery vendor profile
 * (board/redrix/battery.c); charger_profile_override() halves the current
 * before the edges (charge_temp_policy.h).
 */
#define CONFIG_BATTERY_CHECK_CHARGE_TEMP_LIMITS

/*
 * Keyboard features. No CONFIG_KEYBOARD_FACTORY_TEST: the connector test
 * (EC_CMD_KEYBOARD_FACTORY_TEST) is only run on the ChromeOS factory line, and
 * the pin table of keyboard.c is compiled out with it.
 */
#define CONFIG_KEYBOARD_VIVALDI
#define CONFIG_KEYBOARD_REFRESH_ROW3

#ifndef __ASSEMBLER__

#include "gpio_signal.h" /* needed by registers.h */
#include "registers.h"
#include "usbc_config.h"

enum adc_channel {
	ADC_TEMP_SENSOR_1_DDR,
	ADC_TEMP_SENSOR_2_SOC,
	ADC_TEMP_SENSOR_3_CHARGER,
	ADC_TEMP_SENSOR_4_REGULATOR,
	ADC_CH_COUNT
};

enum temp_sensor_id {
	TEMP_SENSOR_1_DDR,
	TEMP_SENSOR_2_SOC,
	TEMP_SENSOR_3_CHARGER,
	TEMP_SENSOR_4_REGULATOR,
	TEMP_SENSOR_COUNT
};

enum sensor_id {
	LID_ACCEL = 0,
	BASE_ACCEL,
	BASE_GYRO,
	CLEAR_ALS,
	RGB_ALS,
	SENSOR_COUNT
};

enum ioex_port { IOEX_C0_NCT38XX = 0, IOEX_C1_NCT38XX, IOEX_PORT_COUNT };

enum battery_type { BATTERY_DYNAPACK_COS, BATTERY_TYPE_COUNT };

enum pwm_channel {
	PWM_CH_KBLIGHT = 0, /* PWM3 */
	PWM_CH_FAN, /* PWM5 */
	PWM_CH_FAN2, /* PWM7 */
	PWM_CH_PWR_LED, /* PWM1 */
	PWM_CH_COUNT
};

enum fan_channel { FAN_CH_0 = 0, FAN_CH_1, FAN_CH_COUNT };

enum mft_channel { MFT_CH_0 = 0, MFT_CH_1, MFT_CH_COUNT };

#ifdef CONFIG_KEYBOARD_FACTORY_TEST
extern const int keyboard_factory_scan_pins[][2];
extern const int keyboard_factory_scan_pins_used;
#endif

#endif /* !__ASSEMBLER__ */

#endif /* __CROS_EC_BOARD_H */
