/* Copyright 2026 The ChromiumOS Authors
 * Use of this source code is governed by a BSD-style license that can be
 * found in the LICENSE file.
 *
 * EC journal of Redrix, without any EC dependency so that it can be tested on
 * the host (test/redrix_ec_journal.c).
 *
 * What upstream already keeps is one panic record (EC_CMD_GET_PANIC_INFO), the
 * reset flags of the current boot (EC_CMD_GET_UPTIME_INFO) and a console tail
 * frozen at a panic (CONFIG_PANIC_LOG). Each is overwritten by the next event.
 * The journal adds what the AP needs to tell two resets apart: a short history
 * of every EC boot (reset flags, how long the previous boot lived, the state
 * of the AP and of the lid when it died), of every panic, and of every suspend
 * and resume (the host events that woke the AP).
 *
 * Two rings of fixed size entries (EC_JOURNAL_ENTRY_WORDS words) live in the
 * noinit end of RAM, which a reset, a watchdog, a panic and a sysjump keep and
 * a power loss does not: a ring is valid only when its checksum matches, and
 * is emptied otherwise. A heartbeat, rewritten every second, says when the
 * EC was last seen alive.
 */

#ifndef __CROS_EC_REDRIX_EC_JOURNAL_H
#define __CROS_EC_REDRIX_EC_JOURNAL_H

#include "common.h"
#include "ec_commands.h"
#include "panic_defs.h"

#include <stdbool.h>
#include <stdint.h>

#define EC_JOURNAL_ENTRY_WORDS 8
#define EC_JOURNAL_MAGIC 0x4a524e4c /* "JRNL" */
#define EC_JOURNAL_HEARTBEAT_MAGIC 0x4a484254 /* "JHBT" */

/* Rings, by the id the host command takes. */
enum ec_journal_ring_id {
	EC_JOURNAL_RING_RESET = 0, /* BOOT and PANIC entries */
	EC_JOURNAL_RING_WAKE = 1, /* SUSPEND and WAKE entries */
	EC_JOURNAL_RING_COUNT
};
#define EC_JOURNAL_RESET_ENTRIES 8
#define EC_JOURNAL_WAKE_ENTRIES 16

/*
 * Word 0 of every entry: type | aux << 8 | (index & 0xffff) << 16. Words 1..7
 * by type:
 *   BOOT     aux flags; 1 uptime (0), 2 EC_RESET_FLAG_* of this boot, 3 how
 *            long the previous boot lived (ms), 4 boot count, 5 state of the
 *            previous boot's last heartbeat (see below), 6 image copy
 *   PANIC    aux IPSR; 1 how long the boot that panicked lived (ms, from its
 *            last heartbeat; EC_JOURNAL_LIFE_UNKNOWN for a panic that predates
 *            the journal), 2 PC of the frame, 3 its LR, 4 CFSR, 5 PSP,
 *            6 R4, 7 R5 (R4 and R5 hold the reason of a software watchdog).
 *            Written by the boot that finds it, right after that boot's BOOT.
 *   SUSPEND  aux state flags; 1 uptime, 2 host events (low), 3 (high),
 *            4 boot count
 *   WAKE     the same as SUSPEND, read when the AP resumes
 */
enum ec_journal_type {
	EC_JOURNAL_BOOT = 1,
	EC_JOURNAL_PANIC = 2,
	EC_JOURNAL_SUSPEND = 3,
	EC_JOURNAL_WAKE = 4,
	EC_JOURNAL_CODE_FLIP = 5,
	EC_JOURNAL_MPU_FAULT = 6,
};

/*
 * CODE_FLIP (RESET ring, code_guard.c): aux 0; 1 uptime (ms), 2 address of
 * the word (of the block when it was not one bit), 3 word before, 4 word
 * after, 5 bit | BIT(8) if 0 -> 1 | BIT(9) if exactly one bit (else 0),
 * 6 flips since boot.
 *
 * MPU_FAULT (RESET ring, right after the PANIC it belongs to; code_ram_trap.c):
 * aux IPSR; 1 MMFAR, 2 PC of the frame (the writer), 3 its LR, 4 CFSR,
 * 5 PSP, 6 HFSR, 7 SHCSR.
 */

/* BOOT aux flags. */
#define EC_JOURNAL_BOOT_NEW_JOURNAL BIT(0) /* rings were empty or invalid */
#define EC_JOURNAL_BOOT_NO_HEARTBEAT BIT(1) /* previous boot unknown */

/* State byte of the heartbeat and aux of SUSPEND and WAKE. */
#define EC_JOURNAL_STATE_AP_ON BIT(0) /* S0 */
#define EC_JOURNAL_STATE_AP_SUSPEND BIT(1) /* S3 */
#define EC_JOURNAL_STATE_LID_OPEN BIT(2)

/*
 * PANIC word 1 when the panic cannot be tied to a boot of the journal: the data
 * was already in RAM when the journal started (new journal) or the previous
 * heartbeat is gone. Its time is unknown, not "the boot that found it".
 */
#define EC_JOURNAL_LIFE_UNKNOWN 0xffffffffu

/* bit 7 of struct panic_data.flags: the panic is already in the journal. */
#define EC_JOURNAL_PANIC_JOURNALED BIT(7)

/* The ring: a header and capacity * EC_JOURNAL_ENTRY_WORDS words, apart. */
struct ec_journal_hdr {
	uint32_t magic;
	uint32_t head; /* entries written since the ring was emptied */
	uint32_t checksum;
};

/* Written every second. */
struct ec_journal_heartbeat {
	uint32_t magic;
	uint32_t alive_ms;
	uint32_t state; /* EC_JOURNAL_STATE_* */
	uint32_t boot_count;
	uint32_t checksum;
};

static inline uint32_t ec_journal_sum(const struct ec_journal_hdr *h,
				      const uint32_t *words, uint32_t entries)
{
	uint32_t sum = h->magic ^ (h->head * 0x9e3779b1u);
	uint32_t i;

	for (i = 0; i < entries * EC_JOURNAL_ENTRY_WORDS; i++)
		sum = (sum << 1 | sum >> 31) ^ (words[i] + i);
	return sum;
}

static inline bool ec_journal_valid(const struct ec_journal_hdr *h,
				    const uint32_t *words, uint32_t entries)
{
	return h->magic == EC_JOURNAL_MAGIC &&
	       h->checksum == ec_journal_sum(h, words, entries);
}

static inline void ec_journal_empty(struct ec_journal_hdr *h, uint32_t *words,
				    uint32_t entries)
{
	uint32_t i;

	for (i = 0; i < entries * EC_JOURNAL_ENTRY_WORDS; i++)
		words[i] = 0;
	h->magic = EC_JOURNAL_MAGIC;
	h->head = 0;
	h->checksum = ec_journal_sum(h, words, entries);
}

/* Index of the oldest entry still in the ring. */
static inline uint32_t ec_journal_first(const struct ec_journal_hdr *h,
					uint32_t entries)
{
	return h->head > entries ? h->head - entries : 0;
}

static inline const uint32_t *ec_journal_at(const uint32_t *words,
					    uint32_t entries, uint32_t index)
{
	return words + (index % entries) * EC_JOURNAL_ENTRY_WORDS;
}

/* Append an entry (word 0 gets the type, aux and index), oldest dropped. */
static inline void ec_journal_push(struct ec_journal_hdr *h, uint32_t *words,
				   uint32_t entries, enum ec_journal_type type,
				   uint8_t aux, const uint32_t *payload)
{
	uint32_t *e = words + (h->head % entries) * EC_JOURNAL_ENTRY_WORDS;
	uint32_t i;

	e[0] = (uint32_t)type | (uint32_t)aux << 8 | (h->head & 0xffff) << 16;
	for (i = 1; i < EC_JOURNAL_ENTRY_WORDS; i++)
		e[i] = payload[i - 1];
	h->head++;
	h->checksum = ec_journal_sum(h, words, entries);
}

static inline uint32_t ec_journal_hb_sum(const struct ec_journal_heartbeat *b)
{
	return b->magic ^ (b->alive_ms * 0x9e3779b1u) ^ (b->state << 24) ^
	       (b->boot_count * 0x85ebca6bu);
}

static inline bool ec_journal_hb_valid(const struct ec_journal_heartbeat *b)
{
	return b->magic == EC_JOURNAL_HEARTBEAT_MAGIC &&
	       b->checksum == ec_journal_hb_sum(b);
}

static inline void ec_journal_hb_set(struct ec_journal_heartbeat *b,
				     uint32_t alive_ms, uint32_t state,
				     uint32_t boot_count)
{
	b->magic = EC_JOURNAL_HEARTBEAT_MAGIC;
	b->alive_ms = alive_ms;
	b->state = state;
	b->boot_count = boot_count;
	b->checksum = ec_journal_hb_sum(b);
}

/*
 * Payload (words 1..7) of the BOOT entry. The heartbeat is the one the
 * previous boot left, valid or not.
 */
static inline uint8_t
ec_journal_boot_payload(uint32_t *p, uint32_t reset_flags,
			const struct ec_journal_heartbeat *prev, bool prev_ok,
			bool new_journal, uint32_t boot_count, uint32_t image)
{
	uint8_t aux = (new_journal ? EC_JOURNAL_BOOT_NEW_JOURNAL : 0) |
		      (prev_ok ? 0 : EC_JOURNAL_BOOT_NO_HEARTBEAT);

	p[0] = 0;
	p[1] = reset_flags;
	p[2] = prev_ok ? prev->alive_ms : 0;
	p[3] = boot_count;
	p[4] = prev_ok ? prev->state : 0;
	p[5] = image;
	p[6] = 0;
	return aux;
}

/*
 * Payload of the PANIC entry, from the saved panic data; false when it is not
 * a Cortex-M record, in which case nothing is written.
 */
static inline bool ec_journal_panic_payload(uint32_t *p, uint8_t *aux,
					    const struct panic_data *d)
{
	bool frame = d->flags & PANIC_DATA_FLAG_FRAME_VALID;

	if (d->arch != PANIC_ARCH_CORTEX_M || d->struct_version < 2)
		return false;
	*aux = d->cm.regs[CORTEX_PANIC_REGISTER_IPSR] & 0xff;
	p[0] = 0;
	p[1] = frame ? d->cm.frame[CORTEX_PANIC_FRAME_REGISTER_PC] : 0;
	p[2] = frame ? d->cm.frame[CORTEX_PANIC_FRAME_REGISTER_LR] : 0;
	p[3] = d->cm.cfsr;
	p[4] = d->cm.regs[CORTEX_PANIC_REGISTER_PSP];
	p[5] = d->cm.regs[CORTEX_PANIC_REGISTER_R4];
	p[6] = d->cm.regs[CORTEX_PANIC_REGISTER_R5];
	return true;
}

/*
 * Payload of the MPU_FAULT entry: only for a panic with a memory management
 * fault status (CFSR bits 0..7), the one a store into the read only code RAM
 * gives. False otherwise, nothing is written.
 */
static inline bool ec_journal_mpu_fault_payload(uint32_t *p, uint8_t *aux,
						const struct panic_data *d)
{
	bool frame = d->flags & PANIC_DATA_FLAG_FRAME_VALID;

	if (d->arch != PANIC_ARCH_CORTEX_M || d->struct_version < 2 ||
	    !(d->cm.cfsr & 0xff))
		return false;
	*aux = d->cm.regs[CORTEX_PANIC_REGISTER_IPSR] & 0xff;
	p[0] = d->cm.mfar;
	p[1] = frame ? d->cm.frame[CORTEX_PANIC_FRAME_REGISTER_PC] : 0;
	p[2] = frame ? d->cm.frame[CORTEX_PANIC_FRAME_REGISTER_LR] : 0;
	p[3] = d->cm.cfsr;
	p[4] = d->cm.regs[CORTEX_PANIC_REGISTER_PSP];
	p[5] = d->cm.hfsr;
	p[6] = d->cm.shcsr;
	return true;
}

/* PANIC word 1: the previous boot's life, or unknown when it cannot be trusted. */
static inline uint32_t
ec_journal_panic_life(const struct ec_journal_heartbeat *prev, bool prev_ok,
		      bool new_journal)
{
	return prev_ok && !new_journal ? prev->alive_ms :
					 EC_JOURNAL_LIFE_UNKNOWN;
}

/* Append an entry to the reset ring from outside the journal. */
void ec_journal_note(enum ec_journal_type type, uint8_t aux,
		     const uint32_t *payload);

/* Parameters and response of EC_CMD_REDRIX_JOURNAL. */
/* DECLARE_PRIVATE_HOST_COMMAND takes the offset from EC_CMD_BOARD_SPECIFIC_BASE. */
#define EC_CMD_REDRIX_JOURNAL 0x10
#define EC_CMD_REDRIX_JOURNAL_VALUE EC_PRIVATE_HOST_COMMAND_VALUE(EC_CMD_REDRIX_JOURNAL)
#define EC_JOURNAL_VERSION 1

struct ec_params_redrix_journal {
	uint8_t ring; /* enum ec_journal_ring_id */
	uint8_t reserved[3];
	uint32_t from; /* first entry index wanted */
} __ec_align4;

struct ec_response_redrix_journal {
	uint8_t version;
	uint8_t ring;
	uint8_t valid; /* 0: the ring was invalid and has been emptied */
	uint8_t entry_words;
	uint16_t capacity; /* entries */
	uint16_t count; /* entries in this response */
	uint32_t head; /* entries written since the ring was emptied */
	uint32_t first; /* index of the first returned entry */
	uint32_t uptime_ms; /* of this boot */
	uint32_t boot_count;
	uint32_t reset_flags; /* of this boot */
	uint32_t entries[];
} __ec_align4;

#endif /* __CROS_EC_REDRIX_EC_JOURNAL_H */
