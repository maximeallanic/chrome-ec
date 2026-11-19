/* Copyright 2026 The ChromiumOS Authors
 * Use of this source code is governed by a BSD-style license that can be
 * found in the LICENSE file.
 *
 * EC journal of Redrix: storage in the noinit end of RAM, the hooks that feed
 * it, the host command that reads it and a console command that prints it.
 * The rules are in ec_journal.h.
 */

#include "chipset.h"
#include "common.h"
#include "console.h"
#include "ec_journal.h"
#include "hooks.h"
#include "host_command.h"
#include "lid_switch.h"
#include "link_defs.h"
#include "panic.h"
#include "system.h"
#include "task.h"
#include "timer.h"
#include "util.h"

/* Inside the noinit end of RAM, as upstream's panic log: stock RO never links there. */
static struct ec_journal_hdr hdr_reset __noinit_end_of_ram(hdr_reset);
static uint32_t
	words_reset[EC_JOURNAL_RESET_ENTRIES * EC_JOURNAL_ENTRY_WORDS]
		__noinit_end_of_ram(words_reset);
static struct ec_journal_hdr hdr_wake __noinit_end_of_ram(hdr_wake);
static uint32_t
	words_wake[EC_JOURNAL_WAKE_ENTRIES * EC_JOURNAL_ENTRY_WORDS]
		__noinit_end_of_ram(words_wake);
static struct ec_journal_heartbeat heartbeat
	__noinit_end_of_ram(heartbeat);

static K_MUTEX_DEFINE(journal_mutex);
static uint32_t boot_count;
static bool reset_ring_ok = true;
static bool wake_ring_ok = true;

struct ring {
	struct ec_journal_hdr *hdr;
	uint32_t *words;
	uint32_t entries;
	bool *ok;
};

static const struct ring rings[EC_JOURNAL_RING_COUNT] = {
	[EC_JOURNAL_RING_RESET] = { &hdr_reset, words_reset,
				    EC_JOURNAL_RESET_ENTRIES, &reset_ring_ok },
	[EC_JOURNAL_RING_WAKE] = { &hdr_wake, words_wake,
				   EC_JOURNAL_WAKE_ENTRIES, &wake_ring_ok },
};

#define HDR(r) ((r)->hdr)
#define WORDS(r) ((r)->words)

static void push(const struct ring *r, enum ec_journal_type type, uint8_t aux,
		 const uint32_t *payload)
{
	ec_journal_push(HDR(r), WORDS(r), r->entries, type, aux, payload);
}

void ec_journal_note(enum ec_journal_type type, uint8_t aux,
		     const uint32_t *payload)
{
	mutex_lock(&journal_mutex);
	push(&rings[EC_JOURNAL_RING_RESET], type, aux, payload);
	mutex_unlock(&journal_mutex);
}

static uint32_t state_bits(void)
{
	return (chipset_in_state(CHIPSET_STATE_ON) ? EC_JOURNAL_STATE_AP_ON :
						     0) |
	       (chipset_in_state(CHIPSET_STATE_SUSPEND) ?
			EC_JOURNAL_STATE_AP_SUSPEND :
			0) |
	       (lid_is_open() ? EC_JOURNAL_STATE_LID_OPEN : 0);
}

static void beat(void)
{
	ec_journal_hb_set(&heartbeat,
			  (uint32_t)(get_time().val / MSEC), state_bits(),
			  boot_count);
}

static void journal_init(void)
{
	struct ec_journal_heartbeat prev;
	struct panic_data *pd = panic_get_data();
	uint32_t p[EC_JOURNAL_ENTRY_WORDS - 1];
	bool prev_ok, fresh = false;
	uint8_t aux;
	int i;

	for (i = 0; i < EC_JOURNAL_RING_COUNT; i++) {
		const struct ring *r = &rings[i];

		*r->ok = ec_journal_valid(HDR(r), WORDS(r), r->entries);
		if (!*r->ok) {
			ec_journal_empty(HDR(r), WORDS(r), r->entries);
			fresh = true;
		}
	}
	prev = heartbeat;
	prev_ok = ec_journal_hb_valid(&prev);
	boot_count = prev_ok ? prev.boot_count + 1 : 1;

	aux = ec_journal_boot_payload(p, system_get_reset_flags(), &prev,
				      prev_ok, fresh, boot_count,
				      system_get_image_copy());
	push(&rings[EC_JOURNAL_RING_RESET], EC_JOURNAL_BOOT, aux, p);

	/* A panic is journaled once, whatever reads it afterwards. */
	if (pd && !(pd->flags & EC_JOURNAL_PANIC_JOURNALED) &&
	    ec_journal_panic_payload(p, &aux, pd)) {
		/* The panic ended the previous boot: word 1 is when, if known. */
		p[0] = ec_journal_panic_life(&prev, prev_ok, fresh);
		push(&rings[EC_JOURNAL_RING_RESET], EC_JOURNAL_PANIC, aux, p);
		/* A store into the read only code RAM: who and where. */
		if (ec_journal_mpu_fault_payload(p, &aux, pd))
			push(&rings[EC_JOURNAL_RING_RESET],
			     EC_JOURNAL_MPU_FAULT, aux, p);
		pd->flags |= EC_JOURNAL_PANIC_JOURNALED;
	}
	beat();
}
DECLARE_HOOK(HOOK_INIT_EARLY, journal_init, HOOK_PRIO_DEFAULT);

DECLARE_HOOK(HOOK_SECOND, beat, HOOK_PRIO_LAST);

static void note_power(enum ec_journal_type type)
{
	uint32_t p[EC_JOURNAL_ENTRY_WORDS - 1] = { 0 };
	host_event_t ev = host_get_events();

	p[0] = (uint32_t)(get_time().val / MSEC);
	p[1] = (uint32_t)ev;
	p[2] = (uint32_t)(ev >> 32);
	p[3] = boot_count;
	mutex_lock(&journal_mutex);
	push(&rings[EC_JOURNAL_RING_WAKE], type, state_bits(), p);
	mutex_unlock(&journal_mutex);
}

static void journal_suspend(void)
{
	note_power(EC_JOURNAL_SUSPEND);
}
DECLARE_HOOK(HOOK_CHIPSET_SUSPEND, journal_suspend, HOOK_PRIO_LAST);

static void journal_resume(void)
{
	note_power(EC_JOURNAL_WAKE);
}
DECLARE_HOOK(HOOK_CHIPSET_RESUME, journal_resume, HOOK_PRIO_FIRST);

static enum ec_status host_journal(struct host_cmd_handler_args *args)
{
	const struct ec_params_redrix_journal *p = args->params;
	struct ec_response_redrix_journal *r = args->response;
	const struct ring *ring;
	uint32_t first, n, max, i;

	if (p->ring >= EC_JOURNAL_RING_COUNT ||
	    args->response_max < sizeof(*r))
		return EC_RES_INVALID_PARAM;
	ring = &rings[p->ring];
	max = (args->response_max - sizeof(*r)) /
	      (EC_JOURNAL_ENTRY_WORDS * sizeof(uint32_t));

	mutex_lock(&journal_mutex);
	first = MAX(p->from, ec_journal_first(HDR(ring), ring->entries));
	n = HDR(ring)->head > first ? HDR(ring)->head - first : 0;
	n = MIN(n, max);
	r->version = EC_JOURNAL_VERSION;
	r->ring = p->ring;
	r->valid = *ring->ok;
	r->entry_words = EC_JOURNAL_ENTRY_WORDS;
	r->capacity = ring->entries;
	r->count = n;
	r->head = HDR(ring)->head;
	r->first = first;
	r->uptime_ms = (uint32_t)(get_time().val / MSEC);
	r->boot_count = boot_count;
	r->reset_flags = system_get_reset_flags();
	for (i = 0; i < n; i++)
		memcpy(&r->entries[i * EC_JOURNAL_ENTRY_WORDS],
		       ec_journal_at(WORDS(ring), ring->entries, first + i),
		       EC_JOURNAL_ENTRY_WORDS * sizeof(uint32_t));
	mutex_unlock(&journal_mutex);
	args->response_size = sizeof(*r) + n * EC_JOURNAL_ENTRY_WORDS *
						   sizeof(uint32_t);
	return EC_RES_SUCCESS;
}
DECLARE_PRIVATE_HOST_COMMAND(EC_CMD_REDRIX_JOURNAL, host_journal,
			     EC_VER_MASK(0));

static int command_journal(int argc, const char **argv)
{
	int i;
	uint32_t j, w;

	ccprintf("boot %u alive %u ms\n", boot_count,
		 (uint32_t)(get_time().val / MSEC));
	for (i = 0; i < EC_JOURNAL_RING_COUNT; i++) {
		const struct ring *r = &rings[i];

		ccprintf("ring %d head %u\n", i, HDR(r)->head);
		for (j = ec_journal_first(HDR(r), r->entries); j < HDR(r)->head;
		     j++) {
			const uint32_t *e =
				ec_journal_at(WORDS(r), r->entries, j);

			for (w = 0; w < EC_JOURNAL_ENTRY_WORDS; w++)
				ccprintf(" %08x", e[w]);
			ccputs("\n");
			cflush();
		}
	}
	return EC_SUCCESS;
}
DECLARE_CONSOLE_COMMAND(journal, command_journal, "", "Print the EC journal");
