/*
 * DRAFT / DEMO — XIAO nRF52840 Sense on-device recorder demo (RAM-only).
 *
 * Purpose: prove session_recorder_manager + session_file work on-device with
 * real IMU samples. RAM-backed session_file only (no QSPI flash writes).
 *
 * Build/flash:
 *   pio run -e seeed_xiao_nrf52840_sense_recorder_demo -t upload
 *   pio device monitor -b 115200
 *
 * Status: DRAFT/TBD — not protocol-final, not calibrated, no flash persistence.
 */

#include <Arduino.h>
#include <Adafruit_TinyUSB.h>
#include <LSM6DS3.h>
#include <Wire.h>
#include <string.h>

extern "C" {
#include "firmware/recorder/session_recorder_manager.h"
#include "firmware/storage/session_file.h"
}

static LSM6DS3 imu(I2C_MODE, 0x6A);
static uint8_t g_session_buf[16 * 1024];
static paddle_session_file_t g_sf;
static paddle_session_recorder_manager_t g_mgr;
static bool g_running = false;
static uint32_t g_samples = 0;
static uint32_t g_lastPrintMs = 0;

static void print_summary(const char *label) {
  paddle_session_file_info_t info;
  Serial.print("SUMMARY ");
  Serial.print(label);
  Serial.print(" samples=");
  Serial.print(g_samples);
  Serial.print(" state=");
  Serial.print((int)g_mgr.state);
  if (paddle_session_file_get_info(&g_sf, &info)) {
    Serial.print(" committed=");
    Serial.print(info.committed_pos);
    Serial.print(" events=");
    Serial.print(info.event_count);
    Serial.print(" next_seq=");
    Serial.print(info.next_sequence);
    Serial.print(" dirty=");
    Serial.print(info.dirty ? 1 : 0);
  }
  Serial.println();
}

void setup() {
  Serial.begin(115200);
  const uint32_t start = millis();
  while (!Serial && (millis() - start) < 4000) {
    delay(10);
  }
  Serial.println("BOOT:RECORDER_DEMO_RAM_ONLY");

  if (imu.begin() != 0) {
    Serial.println("IMU_BEGIN_FAILED");
    return;
  }
  Serial.println("IMU_OK");

  if (!paddle_session_file_init(&g_sf, g_session_buf, sizeof(g_session_buf))) {
    Serial.println("SESSION_FILE_INIT_FAILED");
    return;
  }
  if (!paddle_session_recorder_manager_init(&g_mgr)) {
    Serial.println("MGR_INIT_FAILED");
    return;
  }
  if (paddle_session_recorder_manager_attach_session_file(&g_mgr, &g_sf) != PADDLE_SESSION_RECORDER_OK) {
    Serial.println("MGR_ATTACH_FAILED");
    return;
  }

  paddle_candidate_detector_config_t det = {};
  det.accel_threshold_mg = 2500;   // DRAFT/TBD (~2.5g), uncalibrated
  det.gyro_threshold_mdps = 250000; // DRAFT/TBD (~250 dps), uncalibrated
  det.min_samples_above = 2;
  det.cooldown_samples = 50;
  det.pre_trigger_samples = 40;
  det.post_trigger_samples = 80;
  if (paddle_session_recorder_manager_configure_detector(&g_mgr, &det) != PADDLE_SESSION_RECORDER_OK) {
    Serial.println("MGR_DET_CFG_FAILED");
    return;
  }

  paddle_session_recorder_config_t cfg = {};
  memset(&cfg, 0, sizeof(cfg));
  memcpy(cfg.header.header_magic, "PDSH", 4);
  cfg.header.header_version = 0;
  cfg.header.schema_version = 0;
  cfg.header.protocol_version = 0;
  cfg.header.record_size_bytes = PADDLE_CE_V0_SIZE;
  cfg.header.session_start_unix_ms = 0; // DRAFT/TBD no RTC
  for (int i = 0; i < 16; ++i) cfg.header.device_session_uuid[i] = (uint8_t)(0xA0 + i);
  cfg.header.imu_odr_hz = 416;
  cfg.header.imu_accel_range_g = 16;
  cfg.header.imu_gyro_range_dps = 2000;
  memcpy(cfg.trailer.trailer_magic, "PDST", 4);
  cfg.trailer.trailer_version = 0;
  cfg.checkpoint_interval_samples = 416; // ~1s at 416Hz
  cfg.checkpoint_flags = 0;
  if (paddle_session_recorder_manager_set_config(&g_mgr, &cfg) != PADDLE_SESSION_RECORDER_OK) {
    Serial.println("MGR_SET_CFG_FAILED");
    return;
  }
  if (paddle_session_recorder_manager_start(&g_mgr) != PADDLE_SESSION_RECORDER_OK) {
    Serial.println("MGR_START_FAILED");
    return;
  }

  g_running = true;
  g_lastPrintMs = millis();
  Serial.println("RECORDER_STARTED");
  print_summary("start");
}

void loop() {
  if (!g_running) {
    delay(500);
    return;
  }

  const uint32_t now = millis();
  // Read at ~200Hz-ish paced by loop; actual ODR is IMU-config dependent.
  paddle_imu_sample_t s = {};
  s.timestamp_us = (uint32_t)micros();
  s.accel_mg[0] = (int16_t)(imu.readFloatAccelX() * 1000.0f);
  s.accel_mg[1] = (int16_t)(imu.readFloatAccelY() * 1000.0f);
  s.accel_mg[2] = (int16_t)(imu.readFloatAccelZ() * 1000.0f);
  s.gyro_mdps[0] = (int16_t)(imu.readFloatGyroX() * 1000.0f);
  s.gyro_mdps[1] = (int16_t)(imu.readFloatGyroY() * 1000.0f);
  s.gyro_mdps[2] = (int16_t)(imu.readFloatGyroZ() * 1000.0f);
  s.seq = g_samples;
  s.flags = 0;

  paddle_session_recorder_status_t st = paddle_session_recorder_manager_feed_sample(&g_mgr, &s);
  if (st == PADDLE_SESSION_RECORDER_OK) {
    g_samples++;
  } else {
    Serial.print("FEED_ERR=");
    Serial.println((int)st);
  }

  if (now - g_lastPrintMs >= 2000) {
    g_lastPrintMs = now;
    print_summary("tick");
  }

  // Stop after 30s demo window.
  if (now >= 30000) {
    auto stop = paddle_session_recorder_manager_stop(&g_mgr);
    Serial.print("MGR_STOP=");
    Serial.println((int)stop);
    print_summary("stopped");
    g_running = false;
  }

  delay(2);
}
