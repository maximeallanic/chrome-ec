/* Copyright 2026 The ChromiumOS Authors
 * Use of this source code is governed by a BSD-style license that can be
 * found in the LICENSE file.
 *
 * Test the Redrix EC journal rules (board/redrix/ec_journal.h).
 */

#include "../board/redrix/ec_journal.h"
#include "test_util.h"
#include "util.h"

#define N 4

BUILD_ASSERT(sizeof(struct ec_response_redrix_journal) == 28);
BUILD_ASSERT(EC_JOURNAL_ENTRY_WORDS * sizeof(uint32_t) == 32);

static struct ec_journal_hdr hdr;
static uint32_t words[N * EC_JOURNAL_ENTRY_WORDS];

static void fill(uint32_t *p, uint32_t v)
{
	int i;

	for (i = 0; i < EC_JOURNAL_ENTRY_WORDS - 1; i++)
		p[i] = v + i;
}

static int test_empty_and_corrupt(void)
{
	/* Garbage, as the RAM of a cold start. */
	memset(&hdr, 0xa5, sizeof(hdr));
	memset(words, 0xa5, sizeof(words));
	TEST_ASSERT(!ec_journal_valid(&hdr, words, N));

	ec_journal_empty(&hdr, words, N);
	TEST_ASSERT(ec_journal_valid(&hdr, words, N));
	TEST_EQ(hdr.head, 0u, "%u");
	TEST_EQ(ec_journal_first(&hdr, N), 0u, "%u");

	words[5] ^= 1; /* one flipped bit anywhere */
	TEST_ASSERT(!ec_journal_valid(&hdr, words, N));
	words[5] ^= 1;
	TEST_ASSERT(ec_journal_valid(&hdr, words, N));
	hdr.head++;
	TEST_ASSERT(!ec_journal_valid(&hdr, words, N));
	return EC_SUCCESS;
}

static int test_push_and_wrap(void)
{
	uint32_t p[EC_JOURNAL_ENTRY_WORDS - 1];
	const uint32_t *e;
	uint32_t i;

	ec_journal_empty(&hdr, words, N);
	for (i = 0; i < 6; i++) {
		fill(p, 100 * i);
		ec_journal_push(&hdr, words, N, EC_JOURNAL_BOOT, 0x10 + i, p);
		TEST_ASSERT(ec_journal_valid(&hdr, words, N));
	}
	TEST_EQ(hdr.head, 6u, "%u");
	/* Capacity 4: entries 2..5 remain, 0 and 1 were dropped. */
	TEST_EQ(ec_journal_first(&hdr, N), 2u, "%u");
	e = ec_journal_at(words, N, 2);
	TEST_EQ(e[0], (uint32_t)EC_JOURNAL_BOOT | (0x12u << 8) | (2u << 16),
		"%08x");
	TEST_EQ(e[1], 200u, "%u");
	TEST_EQ(e[7], 206u, "%u");
	e = ec_journal_at(words, N, 5);
	TEST_EQ(e[0] >> 16, 5u, "%u");
	TEST_EQ(e[1], 500u, "%u");
	return EC_SUCCESS;
}

static int test_heartbeat(void)
{
	struct ec_journal_heartbeat b;

	memset(&b, 0x5a, sizeof(b));
	TEST_ASSERT(!ec_journal_hb_valid(&b));
	ec_journal_hb_set(&b, 12345, EC_JOURNAL_STATE_AP_SUSPEND, 7);
	TEST_ASSERT(ec_journal_hb_valid(&b));
	b.alive_ms++;
	TEST_ASSERT(!ec_journal_hb_valid(&b));
	return EC_SUCCESS;
}

static int test_boot_payload(void)
{
	struct ec_journal_heartbeat b;
	uint32_t p[EC_JOURNAL_ENTRY_WORDS - 1];
	uint8_t aux;

	ec_journal_hb_set(&b, 600000, EC_JOURNAL_STATE_AP_ON |
					      EC_JOURNAL_STATE_LID_OPEN, 3);
	aux = ec_journal_boot_payload(p, EC_RESET_FLAG_WATCHDOG, &b, true,
				      false, 4, 1);
	TEST_EQ(aux, 0, "%d");
	TEST_EQ(p[1], (uint32_t)EC_RESET_FLAG_WATCHDOG, "%u");
	TEST_EQ(p[2], 600000u, "%u"); /* the previous boot's life */
	TEST_EQ(p[3], 4u, "%u");
	TEST_EQ(p[4], (uint32_t)(EC_JOURNAL_STATE_AP_ON |
				 EC_JOURNAL_STATE_LID_OPEN), "%u");
	TEST_EQ(p[5], 1u, "%u");

	/* No usable heartbeat or a new journal: said in the flags. */
	aux = ec_journal_boot_payload(p, EC_RESET_FLAG_POWER_ON, &b, false,
				      true, 1, 1);
	TEST_EQ(aux, EC_JOURNAL_BOOT_NO_HEARTBEAT | EC_JOURNAL_BOOT_NEW_JOURNAL,
		"%d");
	TEST_EQ(p[2], 0u, "%u");
	return EC_SUCCESS;
}

static int test_panic_payload(void)
{
	struct panic_data d;
	uint32_t p[EC_JOURNAL_ENTRY_WORDS - 1];
	uint8_t aux = 0;

	memset(&d, 0, sizeof(d));
	d.arch = PANIC_ARCH_CORTEX_M;
	d.struct_version = 2;
	d.flags = PANIC_DATA_FLAG_FRAME_VALID;
	d.cm.regs[CORTEX_PANIC_REGISTER_IPSR] = 6;
	d.cm.regs[CORTEX_PANIC_REGISTER_PSP] = 0x200c8aa0;
	d.cm.regs[CORTEX_PANIC_REGISTER_R4] = 0xdead6664;
	d.cm.regs[CORTEX_PANIC_REGISTER_R5] = 0x1009d0aa;
	d.cm.frame[CORTEX_PANIC_FRAME_REGISTER_PC] = 0x1009d0aa;
	d.cm.frame[CORTEX_PANIC_FRAME_REGISTER_LR] = 0x1009e241;
	d.cm.cfsr = 0x00080000;

	TEST_ASSERT(ec_journal_panic_payload(p, &aux, &d));
	TEST_EQ(aux, 6, "%d");
	TEST_EQ(p[1], 0x1009d0aau, "%x");
	TEST_EQ(p[2], 0x1009e241u, "%x");
	TEST_EQ(p[3], 0x00080000u, "%x");
	TEST_EQ(p[4], 0x200c8aa0u, "%x");
	TEST_EQ(p[5], 0xdead6664u, "%x");
	TEST_EQ(p[6], 0x1009d0aau, "%x");

	/* Without a valid frame the PC and LR are unknown, not garbage. */
	d.flags = 0;
	TEST_ASSERT(ec_journal_panic_payload(p, &aux, &d));
	TEST_EQ(p[1], 0u, "%x");
	TEST_EQ(p[2], 0u, "%x");

	/* Not a Cortex-M record: nothing to journal. */
	d.arch = PANIC_ARCH_X86;
	TEST_ASSERT(!ec_journal_panic_payload(p, &aux, &d));
	d.arch = PANIC_ARCH_CORTEX_M;
	d.struct_version = 1;
	TEST_ASSERT(!ec_journal_panic_payload(p, &aux, &d));
	return EC_SUCCESS;
}

/* A panic found with a new journal or without a heartbeat belongs to no boot we know. */
static int test_panic_life(void)
{
	struct ec_journal_heartbeat b;

	ec_journal_hb_set(&b, 612000, EC_JOURNAL_STATE_AP_ON, 3);
	TEST_EQ(ec_journal_panic_life(&b, true, false), 612000u, "%u");
	TEST_EQ(ec_journal_panic_life(&b, true, true), EC_JOURNAL_LIFE_UNKNOWN,
		"%u");
	TEST_EQ(ec_journal_panic_life(&b, false, false),
		EC_JOURNAL_LIFE_UNKNOWN, "%u");
	TEST_EQ(ec_journal_panic_life(&b, false, true), EC_JOURNAL_LIFE_UNKNOWN,
		"%u");
	return EC_SUCCESS;
}

static int test_mpu_fault_payload(void)
{
	struct panic_data d;
	uint32_t p[EC_JOURNAL_ENTRY_WORDS - 1];
	uint8_t aux = 0;

	memset(&d, 0, sizeof(d));
	d.arch = PANIC_ARCH_CORTEX_M;
	d.struct_version = 2;
	d.flags = PANIC_DATA_FLAG_FRAME_VALID;
	d.cm.cfsr = 0x82; /* DACCVIOL, MMARVALID */
	d.cm.mfar = 0x1009d0a8;
	d.cm.hfsr = 0x40000000;
	d.cm.shcsr = 0x70000;
	d.cm.frame[CORTEX_PANIC_FRAME_REGISTER_PC] = 0x10091234;
	d.cm.frame[CORTEX_PANIC_FRAME_REGISTER_LR] = 0x10091001;
	d.cm.regs[CORTEX_PANIC_REGISTER_IPSR] = 4;
	d.cm.regs[CORTEX_PANIC_REGISTER_PSP] = 0x200c8aa0;
	TEST_ASSERT(ec_journal_mpu_fault_payload(p, &aux, &d));
	TEST_EQ(aux, 4, "%d");
	TEST_EQ(p[0], 0x1009d0a8u, "%x");
	TEST_EQ(p[1], 0x10091234u, "%x");
	TEST_EQ(p[2], 0x10091001u, "%x");
	TEST_EQ(p[3], 0x82u, "%x");
	TEST_EQ(p[4], 0x200c8aa0u, "%x");
	TEST_EQ(p[5], 0x40000000u, "%x");
	TEST_EQ(p[6], 0x70000u, "%x");

	/* A usage fault (the NOCP of the bit flip) is not a MPU fault. */
	d.cm.cfsr = 0x00080000;
	TEST_ASSERT(!ec_journal_mpu_fault_payload(p, &aux, &d));
	d.cm.cfsr = 0x82;
	d.arch = 0;
	TEST_ASSERT(!ec_journal_mpu_fault_payload(p, &aux, &d));
	return EC_SUCCESS;
}

void run_test(int argc, const char **argv)
{
	RUN_TEST(test_empty_and_corrupt);
	RUN_TEST(test_push_and_wrap);
	RUN_TEST(test_heartbeat);
	RUN_TEST(test_boot_payload);
	RUN_TEST(test_panic_payload);
	RUN_TEST(test_panic_life);
	RUN_TEST(test_mpu_fault_payload);
	test_print_result();
}
