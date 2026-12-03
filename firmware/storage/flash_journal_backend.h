#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "journal.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * DRAFT / NOT VERIFIED — flash-backed journal backend interface.
 *
 * Intent: adapt the Phase 1 journal semantics (append-only, CRC/checkpoint
 * placeholders TBD, recovery scan, overflow flag, never overwrite committed
 * data) to an onboard QSPI flash region on XIAO nRF52840 Sense.
 *
 * This is a skeleton for Phase 0/1 work. It does NOT claim a working flash
 * implementation. Real behavior must be validated per docs/hardware/flash-spike.md
 * and docs/paddle.md §3, §5.
 *
 * Design notes (TBD / to confirm during spike):
 * - Flash is erase-before-program in most NOR devices; append-only journal
 *   layout must account for sector erase boundaries and write granularity.
 * - Commit/checkpoint semantics must define when data is considered durable
 *   (after program? after sync? after checkpoint record?). TBD.
 * - Recovery scan must tolerate incomplete/torn writes and power loss.
 * - CRC parameters are placeholders until protocol/schema are frozen.
 */

typedef struct {
    /**
     * Absolute flash start address for the journal region (byte address).
     * TBD: 0-based chip address vs partition offset; must be erase-aligned.
     */
    uint32_t region_addr;

    /**
     * Usable bytes reserved for journal region (before applying runtime margin
     * policy, or after — TBD). Must be measured/derived on hardware.
     */
    uint32_t region_size_bytes;

    /**
     * Smallest erase unit to use (bytes). TBD from QSPI geometry.
     * Journal formatting/compaction policy depends on this.
     */
    uint32_t erase_unit_bytes;

    /**
     * Program/write alignment/granularity (bytes). TBD.
     */
    uint32_t write_align_bytes;

    /**
     * Reserved safety margin in bytes or percent policy is TBD.
     * For planning, docs/paddle.md §5 requires >=15-20% reserve.
     */
    uint32_t reserved_margin_bytes;
} paddle_flash_journal_config_t;

typedef struct {
    uint32_t schema_version;
    uint32_t event_count;
    uint32_t next_sequence;
    uint32_t usable_bytes;
    uint32_t used_bytes;
    bool overflowed;
    bool dirty;
    bool recovered_from_power_loss; /* TBD: set when scan detects/truncates tail */
} paddle_flash_journal_info_t;

/**
 * Configure backend (does not touch flash).
 * TODO(phase0): validate config against measured QSPI info/alignment.
 */
paddle_journal_status_t paddle_flash_journal_configure(const paddle_flash_journal_config_t *cfg);

/**
 * Initialize flash backend and perform recovery scan.
 * DRAFT: performs linear scan over qspi_flash; rebuilds committed/write cursors;
 * detects incomplete/corrupt tail. NOT hardware-verified; sync/barrier policy TBD.
 */
paddle_journal_status_t paddle_flash_journal_init(void);

/**
 * Append an encoded event record. Record becomes logically committed only per
 * checkpoint policy (TBD) — but bytes already written must never be overwritten
 * in a way that loses previously committed records.
 * DRAFT: append-only write cursor, overflow flag, CRC placeholder. Erase/program
 * constraints and durability barriers TBD.
 */
paddle_journal_status_t paddle_flash_journal_append_event(const uint8_t *record, size_t len);

/**
 * Persist checkpoint metadata and make prior appends durable per policy (TBD).
 * DRAFT: writes checkpoint frame with CRC placeholder and calls qspi sync. Final
 * checkpoint format, CRC params, and sync/barrier behavior TBD.
 */
paddle_journal_status_t paddle_flash_journal_checkpoint(void);

/**
 * Get current backend info (for diagnostics / future BLE session index).
 * DRAFT: reports runtime counters; recovered_from_power_loss indicates tail discard.
 */
paddle_journal_status_t paddle_flash_journal_get_info(paddle_flash_journal_info_t *out);

/**
 * Format/erase journal region.
 * DANGEROUS: destroys local data; intended for explicit provisioning/debug only.
 * DRAFT: erases region in erase units via qspi. Authorization/confirmation and
 * sync-state checks are REQUIRED before any real use; never call from normal sync
 * path without explicit user intent.
 */
paddle_journal_status_t paddle_flash_journal_format(void);

#ifdef __cplusplus
}
#endif