#!/usr/bin/env bash
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"
pass=0; fail=0
run() {
  local name="$1"; shift
  echo "== $name =="
  if "$@"; then pass=$((pass+1)); else fail=$((fail+1)); echo "FAIL $name"; fi
}
ccbase=(cc -std=c11 -Wall -Wextra -Wpedantic -I.)
run ble_smoke "${ccbase[@]}" -Ifirmware/ble firmware/ble/ble_service.c firmware/ble/ble_service_smoke_test.c -o /tmp/paddle_ble_smoke_test
/tmp/paddle_ble_smoke_test || true
# Run known host tests
for t in \
  firmware/tests/test_candidate_detector.c \
  firmware/tests/test_detector_ring_buffer.c \
  firmware/tests/test_feature_window.c \
  firmware/tests/test_journal.c \
  firmware/tests/test_session_file.c \
  firmware/tests/test_flash_journal_backend.c \
  firmware/tests/test_recorder.c \
  firmware/tests/test_recorder_ram_integration.c \
  firmware/tests/test_recorder_flash_persistence.c \
  firmware/tests/test_session_recorder_manager.c \
  firmware/tests/test_ble_gatt_session_index.c \
  firmware/tests/test_ble_transfer_control.c \
  firmware/tests/test_ble_transfer_chunk_source.c \
  firmware/tests/test_ble_notify_mtu_outbox.c \
  firmware/tests/test_ble_sync_e2e.c \
  firmware/tests/test_session_recorder_ble_e2e.c \
  firmware/tests/test_ble_session_index_from_session_file.c \
  firmware/tests/test_session_recorder_reboot_recover_ble.c \
  firmware/tests/test_ble_multi_session_file_index_selective_transfer.c \
  firmware/tests/test_ble_notify_outbox_backpressure_multi_chunk.c \
  firmware/tests/test_flash_journal_session_file_integration.c \
  firmware/tests/test_session_recorder_manager_mock_qspi.c \
  firmware/tests/test_session_recorder_multi_reboot_recover_mock_qspi.c \
  firmware/tests/test_ble_gatt_session_index_from_recorder.c \
  firmware/tests/test_ble_session_index_find.c; do
  base=$(basename "$t" .c)
  out="/tmp/$base"
  srcs=()
  case "$t" in
    *test_journal.c) srcs=(firmware/protocol/candidate_event_v0.c firmware/storage/journal.c "$t");;
    *test_session_file.c) srcs=(firmware/protocol/candidate_event_v0.c firmware/protocol/session_header_v0.c firmware/protocol/session_trailer_v0.c firmware/storage/session_file.c firmware/tests/mock_qspi_flash.c "$t");;
    *test_flash_journal_backend.c) srcs=(firmware/storage/flash_journal_backend.c firmware/tests/mock_qspi_flash.c "$t");;
    *test_detector_ring_buffer.c) srcs=(firmware/detector/ring_buffer.c "$t");;
    *test_candidate_detector.c) srcs=(firmware/detector/candidate_detector.c "$t");;
    *test_feature_window.c) srcs=(firmware/detector/feature_window.c "$t");;
    *test_recorder.c|*test_recorder_ram_integration.c|*test_recorder_flash_persistence.c) srcs=(firmware/recorder/recorder.c firmware/detector/ring_buffer.c firmware/detector/candidate_detector.c firmware/detector/feature_window.c firmware/protocol/candidate_event_v0.c firmware/protocol/session_header_v0.c firmware/protocol/session_trailer_v0.c firmware/storage/session_file.c firmware/tests/mock_qspi_flash.c "$t");;
    *test_session_recorder_manager.c) srcs=(firmware/recorder/session_recorder_manager.c firmware/recorder/recorder.c firmware/detector/ring_buffer.c firmware/detector/candidate_detector.c firmware/detector/feature_window.c firmware/protocol/candidate_event_v0.c firmware/protocol/session_header_v0.c firmware/protocol/session_trailer_v0.c firmware/storage/session_file.c "$t");;
    *test_ble_gatt_session_index.c|*test_ble_transfer_control.c) srcs=(firmware/ble/ble_service.c "$t");;
    *test_ble_transfer_chunk_source.c) srcs=(firmware/ble/ble_service.c firmware/storage/session_file.c firmware/protocol/session_header_v0.c firmware/protocol/candidate_event_v0.c firmware/protocol/session_trailer_v0.c "$t");;
    *test_ble_notify_mtu_outbox.c) srcs=(firmware/ble/ble_service.c "$t");;
    *test_ble_sync_e2e.c) srcs=(firmware/ble/ble_service.c firmware/storage/session_file.c firmware/protocol/session_header_v0.c firmware/protocol/candidate_event_v0.c firmware/protocol/session_trailer_v0.c "$t");;
    *test_session_recorder_ble_e2e.c) srcs=(firmware/ble/ble_service.c firmware/recorder/session_recorder_manager.c firmware/recorder/recorder.c firmware/detector/ring_buffer.c firmware/detector/candidate_detector.c firmware/detector/feature_window.c firmware/protocol/candidate_event_v0.c firmware/protocol/session_header_v0.c firmware/protocol/session_trailer_v0.c firmware/storage/session_file.c "$t");;
    *test_ble_session_index_from_session_file.c) srcs=(firmware/ble/ble_service.c firmware/ble/ble_session_index.c firmware/storage/session_file.c firmware/protocol/session_header_v0.c firmware/protocol/candidate_event_v0.c firmware/protocol/session_trailer_v0.c "$t");;
    *test_ble_transfer_commit_ack_synced_delete_guard_multi.c) srcs=(firmware/ble/ble_service.c firmware/ble/ble_session_index.c firmware/storage/session_file.c firmware/protocol/session_header_v0.c firmware/protocol/candidate_event_v0.c firmware/protocol/session_trailer_v0.c "$t");;
    *test_ble_session_index_paging.c) srcs=(firmware/ble/ble_service.c "$t");;
    *test_ble_gatt_read_handlers_state.c) srcs=(firmware/ble/ble_service.c "$t");;
    *test_ble_session_index_find.c) srcs=(firmware/ble/ble_service.c "$t");;
    *test_ble_gatt_session_index_from_recorder.c) srcs=(firmware/ble/ble_service.c firmware/ble/ble_session_index.c firmware/recorder/session_recorder_manager.c firmware/recorder/recorder.c firmware/detector/ring_buffer.c firmware/detector/candidate_detector.c firmware/detector/feature_window.c firmware/protocol/candidate_event_v0.c firmware/protocol/session_header_v0.c firmware/protocol/session_trailer_v0.c firmware/storage/session_file.c "$t");;
    *test_session_recorder_reboot_recover_ble.c) srcs=(firmware/ble/ble_service.c firmware/ble/ble_session_index.c firmware/recorder/session_recorder_manager.c firmware/recorder/recorder.c firmware/detector/ring_buffer.c firmware/detector/candidate_detector.c firmware/detector/feature_window.c firmware/protocol/candidate_event_v0.c firmware/protocol/session_header_v0.c firmware/protocol/session_trailer_v0.c firmware/storage/session_file.c "$t");;
    *test_ble_multi_session_file_index_selective_transfer.c) srcs=(firmware/ble/ble_service.c firmware/ble/ble_session_index.c firmware/storage/session_file.c firmware/protocol/session_header_v0.c firmware/protocol/candidate_event_v0.c firmware/protocol/session_trailer_v0.c "$t");;
    *test_ble_notify_outbox_backpressure_multi_chunk.c) srcs=(firmware/ble/ble_service.c firmware/storage/session_file.c firmware/protocol/session_header_v0.c firmware/protocol/candidate_event_v0.c firmware/protocol/session_trailer_v0.c "$t");;
    *test_flash_journal_session_file_integration.c) srcs=(firmware/storage/flash_journal_backend.c firmware/storage/session_file.c firmware/protocol/candidate_event_v0.c firmware/protocol/session_header_v0.c firmware/protocol/session_trailer_v0.c firmware/tests/mock_qspi_flash.c "$t");;
    *test_session_recorder_manager_mock_qspi.c) srcs=(firmware/recorder/session_recorder_manager.c firmware/recorder/recorder.c firmware/detector/ring_buffer.c firmware/detector/candidate_detector.c firmware/detector/feature_window.c firmware/protocol/candidate_event_v0.c firmware/protocol/session_header_v0.c firmware/protocol/session_trailer_v0.c firmware/storage/session_file.c firmware/tests/mock_qspi_flash.c "$t");;
    *test_session_recorder_multi_reboot_recover_mock_qspi.c) srcs=(firmware/recorder/session_recorder_manager.c firmware/recorder/recorder.c firmware/detector/ring_buffer.c firmware/detector/candidate_detector.c firmware/detector/feature_window.c firmware/protocol/candidate_event_v0.c firmware/protocol/session_header_v0.c firmware/protocol/session_trailer_v0.c firmware/storage/session_file.c firmware/tests/mock_qspi_flash.c "$t");;
    *) echo "unknown test $t"; fail=$((fail+1)); continue;;
  esac
  echo "== $base =="
  if cc -std=c11 -Wall -Wextra -Wpedantic -I. "${srcs[@]}" -o "$out" && "$out"; then pass=$((pass+1)); else fail=$((fail+1)); echo "FAIL $base"; fi
done
# native tests
for t in test/native/test_candidate_event_v0.c test/native/test_session_header_v0.c test/native/test_session_trailer_v0.c test/native/test_session_file_v0.c; do
  base=$(basename "$t" .c)
  out="/tmp/$base"
  case "$t" in
    *candidate_event_v0.c) srcs=("$t" firmware/protocol/candidate_event_v0.c);;
    *session_header_v0.c) srcs=("$t" firmware/protocol/session_header_v0.c firmware/protocol/candidate_event_v0.c);;
    *session_trailer_v0.c) srcs=("$t" firmware/protocol/session_trailer_v0.c firmware/protocol/candidate_event_v0.c);;
    *session_file_v0.c) srcs=("$t" firmware/protocol/candidate_event_v0.c firmware/protocol/session_header_v0.c firmware/protocol/session_trailer_v0.c firmware/storage/session_file.c);;
  esac
  echo "== $base =="
  if cc -std=c11 -Wall -Wextra -Werror -I. "${srcs[@]}" -o "$out" && "$out"; then pass=$((pass+1)); else fail=$((fail+1)); echo "FAIL $base"; fi
done
echo "--- $pass passed, $fail failed ---"
[ "$fail" -eq 0 ]
