# -*- makefile -*-
# Copyright 2021 The ChromiumOS Authors
# Use of this source code is governed by a BSD-style license that can be
# found in the LICENSE file.
#
# Redrix board specific files build
#

CHIP:=npcx
CHIP_FAMILY:=npcx9
CHIP_VARIANT:=npcx9m3f
BASEBOARD:=brya

board-y=
board-$(CONFIG_REDRIX_ADAPTIVE_CHARGE)+=adaptive_charge.o
board-$(CONFIG_REDRIX_AUTO_KBLIGHT)+=auto_kblight.o
board-y+=battery.o
board-y+=board.o
board-y+=cbi_ssfc.o
board-$(CONFIG_REDRIX_EC_JOURNAL)+=code_guard.o
board-$(CONFIG_REDRIX_CODE_RAM_TRAP)+=code_ram_trap.o
board-y+=charger.o
board-y+=fans.o
board-$(CONFIG_REDRIX_EC_JOURNAL)+=ec_journal.o
board-y+=fw_config.o
board-y+=i2c.o
board-y+=kblight_fade.o
board-y+=lid_fade.o
board-y+=keyboard.o
board-y+=led.o
board-y+=pwm.o
board-y+=sensors.o
board-y+=thermal.o
board-y+=usbc_config.o
board-y+=usbc_power.o
