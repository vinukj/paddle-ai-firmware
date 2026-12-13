/*
 * REAL (DRAFT firmware/protocol) — XIAO nRF52840 Sense BLE IMU stream.
 *
 * Advertises paddle draft service and streams real IMU samples via BLE notify.
 * Also keeps draft device-info/session-index/status read handlers.
 *
 * Build/flash:
 *   pio run -e seeed_xiao_nrf52840_sense_ble_gatt_demo -t upload
 */

#include <Arduino.h>
#include <Adafruit_TinyUSB.h>
#include <bluefruit.h>
#include <LSM6DS3.h>
#include <Wire.h>
#include <string.h>
#include <PDM.h>
#include <math.h>

extern "C" {
#include "firmware/ble/ble_service.h"
#include "firmware/recorder/session_recorder_manager.h"
#include "firmware/storage/session_file.h"
}

namespace {

BLEService service(PADDLE_BLE_UUID_SERVICE_PADDLE);
BLECharacteristic chrDeviceInfo(PADDLE_BLE_UUID_CHAR_DEVICE_INFO);
BLECharacteristic chrSessionIndex(PADDLE_BLE_UUID_CHAR_SESSION_INDEX);
BLECharacteristic chrTransferCtrl(PADDLE_BLE_UUID_CHAR_TRANSFER_CONTROL);
BLECharacteristic chrDataChunk(PADDLE_BLE_UUID_CHAR_DATA_CHUNK); // session-file transfer chunk (sync)
BLECharacteristic chrLiveStream(PADDLE_BLE_UUID_CHAR_LIVE_STREAM); // live IMU/event telemetry (non-sync)
BLECharacteristic chrStatusError(PADDLE_BLE_UUID_CHAR_STATUS_ERROR);

LSM6DS3 imu(I2C_MODE, 0x6A);
volatile bool g_connected = false;
uint16_t g_seq = 0;

static uint8_t g_session_buf[16 * 1024];
static paddle_session_file_t g_sf;
static paddle_session_recorder_manager_t g_mgr;
static bool g_recorder_ok = false;
static uint32_t g_samples = 0;
static uint32_t g_lastEventCount = 0;
static volatile bool g_cmdStartRequested = false;
static volatile bool g_cmdStopRequested = false;
static volatile bool g_sessionActive = false;

// --- PDM mic (impact confirmation). No raw audio stored/streamed. ---
static constexpr int kPdmChannels = 1;
static constexpr int kPdmSampleRateHz = 16000;
static constexpr size_t kPdmBufferSamples = 256;
static int16_t g_pdmBuffer[kPdmBufferSamples];
static volatile size_t g_pdmSamplesRead = 0;
static volatile uint32_t g_micWindowSumSquares = 0;
static volatile uint32_t g_micWindowSamples = 0;
static volatile uint16_t g_micWindowPeak = 0;
static volatile uint16_t g_micLastRms = 0;
static volatile uint16_t g_micLastPeak = 0;
static uint32_t g_micLastWindowMs = 0;
static bool g_pdmOk = false;
static bool g_requireImuAndSound = true; // setting: default true (IMU impact + sound)

static void refresh_ble_session_source();

static void onPDMdata() {
  const int bytesAvailable = PDM.available();
  if (bytesAvailable <= 0) return;
  const size_t requested = static_cast<size_t>(bytesAvailable);
  const size_t toRead = requested > sizeof(g_pdmBuffer) ? sizeof(g_pdmBuffer) : requested;
  PDM.read(g_pdmBuffer, static_cast<int>(toRead));
  g_pdmSamplesRead = toRead / sizeof(int16_t);
}

static void consumePdmWindow() {
  size_t n = 0;
  noInterrupts();
  n = g_pdmSamplesRead;
  g_pdmSamplesRead = 0;
  interrupts();
  if (n == 0) return;
  uint64_t sumSq = 0;
  uint16_t peak = 0;
  for (size_t i = 0; i < n; i++) {
    int16_t v = g_pdmBuffer[i];
    uint16_t av = (uint16_t)(v < 0 ? -v : v);
    if (av > peak) peak = av;
    sumSq += (uint64_t)((int32_t)v * (int32_t)v);
  }
  noInterrupts();
  g_micWindowSumSquares += (uint32_t)(sumSq / n); // accumulate mean-square per callback
  g_micWindowSamples += 1; // count callbacks
  if (peak > g_micWindowPeak) g_micWindowPeak = peak;
  interrupts();

  const uint32_t now = millis();
  if (now - g_micLastWindowMs >= 100) { // 10Hz mic feature window
    uint32_t meanSq = 0;
    uint16_t peakOut = 0;
    uint32_t windows = 0;
    noInterrupts();
    windows = g_micWindowSamples;
    meanSq = windows ? (g_micWindowSumSquares / windows) : 0;
    peakOut = g_micWindowPeak;
    g_micWindowSumSquares = 0;
    g_micWindowSamples = 0;
    g_micWindowPeak = 0;
    interrupts();
    g_micLastRms = (uint16_t)min(65535.0, sqrt((double)meanSq));
    g_micLastPeak = peakOut;
    g_micLastWindowMs = now;
  }
}

static inline uint8_t micRmsU8() {
  // Scale 0..4096 RMS to 0..255 (DRAFT)
  uint32_t v = g_micLastRms;
  if (v > 4096) v = 4096;
  return (uint8_t)((v * 255) / 4096);
}



void connect_callback(uint16_t conn_handle) {
  (void)conn_handle;
  g_connected = true;
  paddle_ble_gatt_set_connected(true);
  Serial.println("BLE_CONNECTED");
}

void disconnect_callback(uint16_t conn_handle, uint8_t reason) {
  (void)conn_handle;
  g_connected = false;
  paddle_ble_gatt_set_connected(false);
  Serial.print("BLE_DISCONNECTED reason=0x");
  Serial.println(reason, HEX);
}

static uint8_t g_readBuf[512];

void read_device_info(uint16_t conn_hdl, BLECharacteristic *chr, ble_gatts_evt_read_t *request) {
  (void)conn_hdl; (void)request;
  memset(g_readBuf, 0, 64);
  size_t out_len = 0;
  auto st = paddle_ble_gatt_handle_read(PADDLE_BLE_UUID_CHAR_DEVICE_INFO, 0, g_readBuf, 64, &out_len);
  if (st == PADDLE_BLE_GATT_STATUS_OK && out_len > 0) {
    chr->write(g_readBuf, out_len);
  } else {
    chr->write(g_readBuf, 16);
  }
}

void read_session_index(uint16_t conn_hdl, BLECharacteristic *chr, ble_gatts_evt_read_t *request) {
  (void)conn_hdl;
  uint16_t offset = request ? request->offset : 0;
  Serial.print("READ_SESSION_INDEX offset="); Serial.println(offset);
  memset(g_readBuf, 0, sizeof(g_readBuf));
  size_t out_len = 0;
  auto st = paddle_ble_gatt_handle_read(PADDLE_BLE_UUID_CHAR_SESSION_INDEX, offset, g_readBuf, sizeof(g_readBuf), &out_len);
  Serial.print("READ_SESSION_INDEX st="); Serial.print((int)st); Serial.print(" len="); Serial.println((int)out_len);
  if (st == PADDLE_BLE_GATT_STATUS_OK && out_len > 0) {
    chr->write(g_readBuf, out_len);
    Serial.println("READ_SESSION_INDEX replied OK");
  } else {
    // Always reply to avoid GATT read errors (e.g. Android GATT_ERROR 133).
    uint8_t empty[14] = {0};
    chr->write(empty, sizeof(empty));
    Serial.println("READ_SESSION_INDEX replied EMPTY");
  }
}

void read_status_error(uint16_t conn_hdl, BLECharacteristic *chr, ble_gatts_evt_read_t *request) {
  (void)conn_hdl; (void)request;
  memset(g_readBuf, 0, 64);
  size_t out_len = 0;
  auto st = paddle_ble_gatt_handle_read(PADDLE_BLE_UUID_CHAR_STATUS_ERROR, 0, g_readBuf, 64, &out_len);
  if (st == PADDLE_BLE_GATT_STATUS_OK && out_len > 0) {
    chr->write(g_readBuf, out_len);
  } else {
    chr->write(g_readBuf, 4);
  }
}

static void refresh_ble_session_source() {
  // Real store-and-forward: expose committed session bytes for BLE sync.
  if (!g_recorder_ok) return;
  // Checkpoint so committed_pos includes latest events for sync.
  (void)paddle_session_recorder_manager_checkpoint(&g_mgr);
  (void)paddle_ble_session_index_upsert_from_session_file(&g_sf, false);
  (void)paddle_ble_transfer_attach_session_file_source(g_mgr.config.header.device_session_uuid, &g_sf);

  // Also publish session index as a plain readable value (more reliable than authorize callback on some stacks).
  memset(g_readBuf, 0, sizeof(g_readBuf));
  size_t out_len = 0;
  auto st = paddle_ble_gatt_handle_read(PADDLE_BLE_UUID_CHAR_SESSION_INDEX, 0, g_readBuf, sizeof(g_readBuf), &out_len);
  if (st == PADDLE_BLE_GATT_STATUS_OK && out_len > 0) {
    chrSessionIndex.write(g_readBuf, out_len);
  } else {
    uint8_t empty[14] = {0};
    chrSessionIndex.write(empty, sizeof(empty));
  }
}

static void doStartSession() {
  (void)paddle_session_recorder_manager_stop(&g_mgr);
  (void)paddle_session_file_init(&g_sf, g_session_buf, sizeof(g_session_buf));
  (void)paddle_session_recorder_manager_init(&g_mgr);
  (void)paddle_session_recorder_manager_attach_session_file(&g_mgr, &g_sf);

  paddle_candidate_detector_config_t det = {};
  det.accel_threshold_mg = 2500;
  det.gyro_threshold_mdps = 250000;
  det.min_samples_above = 2;
  det.cooldown_samples = 50;
  det.pre_trigger_samples = 40;
  det.post_trigger_samples = 80;
  paddle_session_recorder_manager_configure_detector(&g_mgr, &det);

  paddle_session_recorder_config_t cfg = {};
  memset(&cfg, 0, sizeof(cfg));
  memcpy(cfg.header.header_magic, "PDSH", 4);
  cfg.header.record_size_bytes = PADDLE_CE_V0_SIZE;
  cfg.header.imu_odr_hz = 50; /* actual loop sample rate in this demo */
  cfg.header.imu_accel_range_g = 16;
  cfg.header.imu_gyro_range_dps = 2000;
  cfg.header.accel_scale_q16 = 1u << 16; /* raw mg units */
  cfg.header.gyro_scale_q16 = 1u << 16;  /* raw mdps units */
  cfg.header.accel_rms_scale_q16 = 1u << 16;
  cfg.header.gyro_rms_scale_q16 = 1u << 16;
  cfg.header.jerk_scale_q16 = 1u << 16;
  cfg.header.attitude_delta_scale_q16 = 1u << 16;
  cfg.header.feature_algo_version = 1;
  cfg.session_start_mono_ms = millis();
  cfg.header.session_start_unix_ms = 0;
  uint32_t t = millis();
  for (int i = 0; i < 16; ++i) cfg.header.device_session_uuid[i] = (uint8_t)(0xA0 + i);
  memcpy(&cfg.header.device_session_uuid[12], &t, sizeof(t));
  memcpy(cfg.trailer.trailer_magic, "PDST", 4);
  cfg.checkpoint_interval_samples = 20; /* commit frequently for sync */

  (void)paddle_session_recorder_manager_set_config(&g_mgr, &cfg);
  auto st = paddle_session_recorder_manager_start(&g_mgr);
  g_recorder_ok = (st == PADDLE_SESSION_RECORDER_OK);
  g_sessionActive = g_recorder_ok;
  g_lastEventCount = 0;
  g_samples = 0;
  refresh_ble_session_source();
  Serial.print("CMD_START_SESSION ok="); Serial.println(g_recorder_ok ? 1 : 0);
}

static void doStopSession() {
  (void)paddle_session_recorder_manager_checkpoint(&g_mgr);
  (void)paddle_session_recorder_manager_stop(&g_mgr);
  g_sessionActive = false;
  refresh_ble_session_source();
  Serial.println("CMD_STOP_SESSION");
}

void write_transfer_ctrl(uint16_t conn_hdl, BLECharacteristic *chr, uint8_t *data, uint16_t len) {
  (void)conn_hdl; (void)chr;
  // App-level real commands (start/stop recording) carried on transfer control.
  if (len == 32 && data != NULL) {
    const uint8_t op = data[0];
    if (op == 0x10) { // START SESSION (defer to loop to avoid race/crash in BLE callback)
      g_cmdStartRequested = true;
      Serial.println("CMD_START_SESSION_REQUESTED");
      return;
    } else if (op == 0x11) { // STOP SESSION
      g_cmdStopRequested = true;
      Serial.println("CMD_STOP_SESSION_REQUESTED");
      return;
    }
  }
  paddle_ble_gatt_handle_write(PADDLE_BLE_UUID_CHAR_TRANSFER_CONTROL, data, len);
  // Ensure source/index are fresh for sync requests.
  // (kept lightweight; main refresh happens in loop)
}

void startAdv() {
  Bluefruit.Advertising.stop();
  Bluefruit.Advertising.clearData();
  Bluefruit.ScanResponse.clearData();

  // Primary adv packet must stay <=31 bytes.
  // Flags(3) + TxPower(3) = 6 bytes. Name/128-bit UUID would overflow.
  Bluefruit.Advertising.addFlags(BLE_GAP_ADV_FLAGS_LE_ONLY_GENERAL_DISC_MODE);
  Bluefruit.Advertising.addTxPower();
  // Scan response (also 31 bytes max): name "PaddleLive" (12) + 128-bit service UUID (18) = 30 bytes.
  Bluefruit.ScanResponse.addName();
  Bluefruit.ScanResponse.addService(service);

  Bluefruit.Advertising.restartOnDisconnect(true);
  Bluefruit.Advertising.setInterval(32, 244);
  Bluefruit.Advertising.setFastTimeout(30);
  Bluefruit.Advertising.start(0);
}

static inline void put_i16_le(uint8_t *p, int16_t v) { p[0] = (uint8_t)(v & 0xFF); p[1] = (uint8_t)((v >> 8) & 0xFF); }
static inline void put_u16_le(uint8_t *p, uint16_t v) { p[0] = (uint8_t)(v & 0xFF); p[1] = (uint8_t)((v >> 8) & 0xFF); }
static inline void put_u32_le(uint8_t *p, uint32_t v) { p[0]=(uint8_t)(v&0xFF); p[1]=(uint8_t)((v>>8)&0xFF); p[2]=(uint8_t)((v>>16)&0xFF); p[3]=(uint8_t)((v>>24)&0xFF); }

} // namespace

void setup() {
  Serial.begin(115200);
  const uint32_t start = millis();
  while (!Serial && (millis() - start) < 4000) delay(10);
  Serial.println("BOOT:PADDLE_BLE_IMU_STREAM");

  if (imu.begin() != 0) {
    Serial.println("IMU_BEGIN_FAILED");
  } else {
    Serial.println("IMU_OK");
  }

  // PDM mic for impact confirmation (no raw audio stored/streamed)
  PDM.onReceive(onPDMdata);
  PDM.setGain(20); // DRAFT/TBD
  if (!PDM.begin(kPdmChannels, kPdmSampleRateHz)) {
    Serial.println("PDM_BEGIN_FAILED");
    g_pdmOk = false;
  } else {
    g_pdmOk = true;
    Serial.println("PDM_OK");
  }

  // Real on-device recorder (RAM-backed). DRAFT/TBD thresholds.
  if (paddle_session_file_init(&g_sf, g_session_buf, sizeof(g_session_buf)) &&
      paddle_session_recorder_manager_init(&g_mgr) &&
      paddle_session_recorder_manager_attach_session_file(&g_mgr, &g_sf) == PADDLE_SESSION_RECORDER_OK) {
    paddle_candidate_detector_config_t det = {};
    det.accel_threshold_mg = 2500;
    det.gyro_threshold_mdps = 250000;
    det.min_samples_above = 2;
    det.cooldown_samples = 50;
    det.pre_trigger_samples = 40;
    det.post_trigger_samples = 80;
    paddle_session_recorder_manager_configure_detector(&g_mgr, &det);
    paddle_session_recorder_config_t cfg = {};
    memset(&cfg, 0, sizeof(cfg));
    memcpy(cfg.header.header_magic, "PDSH", 4);
    cfg.header.record_size_bytes = PADDLE_CE_V0_SIZE;
    cfg.header.imu_odr_hz = 50; /* actual loop sample rate in this demo */
    cfg.header.imu_accel_range_g = 16;
    cfg.header.imu_gyro_range_dps = 2000;
    cfg.header.accel_scale_q16 = 1u << 16; /* raw mg units */
    cfg.header.gyro_scale_q16 = 1u << 16;  /* raw mdps units */
    cfg.header.accel_rms_scale_q16 = 1u << 16;
    cfg.header.gyro_rms_scale_q16 = 1u << 16;
    cfg.header.jerk_scale_q16 = 1u << 16;
    cfg.header.attitude_delta_scale_q16 = 1u << 16;
    cfg.header.feature_algo_version = 1; /* PADDLE_FEATURE_EXTRACTOR_VERSION_V1 */
    for (int i = 0; i < 16; ++i) cfg.header.device_session_uuid[i] = (uint8_t)(0xA0 + i);
    memcpy(cfg.trailer.trailer_magic, "PDST", 4);
    cfg.checkpoint_interval_samples = 200;
    cfg.session_start_mono_ms = millis(); /* real device monotonic counter */
    if (paddle_session_recorder_manager_set_config(&g_mgr, &cfg) == PADDLE_SESSION_RECORDER_OK &&
        paddle_session_recorder_manager_start(&g_mgr) == PADDLE_SESSION_RECORDER_OK) {
      g_recorder_ok = true;
      Serial.println("RECORDER_OK");
    } else {
      Serial.println("RECORDER_START_FAILED");
    }
  } else {
    Serial.println("RECORDER_INIT_FAILED");
  }

  paddle_ble_init();
  paddle_ble_gatt_service_init();
  paddle_ble_start_advertising();

  Bluefruit.autoConnLed(true);
  Bluefruit.configPrphBandwidth(BANDWIDTH_MAX);
  Bluefruit.begin();
  Bluefruit.setTxPower(4);
  Bluefruit.setName("PaddleLive");
  Bluefruit.Periph.setConnectCallback(connect_callback);
  Bluefruit.Periph.setDisconnectCallback(disconnect_callback);

  service.begin();

  chrDeviceInfo.setProperties(CHR_PROPS_READ);
  chrDeviceInfo.setPermission(SECMODE_OPEN, SECMODE_NO_ACCESS);
  chrDeviceInfo.setMaxLen(PADDLE_BLE_DEVICE_INFO_SERIALIZED_MAX);
  chrDeviceInfo.setReadAuthorizeCallback(read_device_info);
  chrDeviceInfo.begin();

  chrSessionIndex.setProperties(CHR_PROPS_READ | CHR_PROPS_NOTIFY);
  chrSessionIndex.setPermission(SECMODE_OPEN, SECMODE_NO_ACCESS);
  chrSessionIndex.setMaxLen(PADDLE_BLE_SESSION_INDEX_PAGE_SERIALIZED_MAX);
  // No read-authorize callback: serve stored value for reliability.
  chrSessionIndex.begin();
  {
    uint8_t empty[14] = {0}; // ver=0,total=0,offset=0,count=0,checksum=0
    chrSessionIndex.write(empty, sizeof(empty));
  }

  chrTransferCtrl.setProperties(CHR_PROPS_WRITE | CHR_PROPS_NOTIFY);
  chrTransferCtrl.setPermission(SECMODE_OPEN, SECMODE_OPEN);
  chrTransferCtrl.setMaxLen(PADDLE_BLE_TRANSFER_CTRL_MAX_PAYLOAD);
  chrTransferCtrl.setWriteCallback(write_transfer_ctrl);
  chrTransferCtrl.begin();

  chrDataChunk.setProperties(CHR_PROPS_NOTIFY | CHR_PROPS_READ);
  chrDataChunk.setPermission(SECMODE_OPEN, SECMODE_NO_ACCESS);
  chrDataChunk.setMaxLen(244);
  chrDataChunk.begin();

  chrLiveStream.setProperties(CHR_PROPS_NOTIFY);
  chrLiveStream.setPermission(SECMODE_OPEN, SECMODE_NO_ACCESS);
  chrLiveStream.setMaxLen(20);
  chrLiveStream.setFixedLen(20);
  chrLiveStream.begin();

  chrStatusError.setProperties(CHR_PROPS_READ | CHR_PROPS_NOTIFY);
  chrStatusError.setPermission(SECMODE_OPEN, SECMODE_NO_ACCESS);
  chrStatusError.setMaxLen(64);
  chrStatusError.setReadAuthorizeCallback(read_status_error);
  chrStatusError.begin();

  // Publish real session index value after chars are initialized.
  refresh_ble_session_source();

  startAdv();
  Serial.println("ADV_STARTED name=PaddleLive");
}

void loop() {
  paddle_ble_poll();
  paddle_ble_gatt_poll();
  if (g_pdmOk) consumePdmWindow();

  if (g_cmdStopRequested) {
    g_cmdStopRequested = false;
    doStopSession();
  }
  if (g_cmdStartRequested) {
    g_cmdStartRequested = false;
    doStartSession();
  }

  static uint32_t lastRefreshMs = 0;
  if (millis() - lastRefreshMs > 2000) {
    lastRefreshMs = millis();
    refresh_ble_session_source();
  }

  static uint32_t last = 0;
  const uint32_t now = millis();
  if (now - last >= 20) { // 50Hz sample
    last = now;
    int16_t ax = (int16_t)(imu.readFloatAccelX() * 1000.0f);
    int16_t ay = (int16_t)(imu.readFloatAccelY() * 1000.0f);
    int16_t az = (int16_t)(imu.readFloatAccelZ() * 1000.0f);
    int16_t gx = (int16_t)(imu.readFloatGyroX() * 1000.0f);
    int16_t gy = (int16_t)(imu.readFloatGyroY() * 1000.0f);
    int16_t gz = (int16_t)(imu.readFloatGyroZ() * 1000.0f);

    if (g_recorder_ok) {
      /* Real derived mic impact features (no raw audio) snapshot for recorder. */
      paddle_recorder_mic_features_t mic = {};
      mic.valid = g_pdmOk;
      mic.envelope_peak_raw = g_micLastPeak;
      mic.transient_energy_raw = g_micLastRms; /* RMS proxy as transient energy feature (DRAFT/TBD scale) */
      mic.imu_offset_ms = 0; /* TBD: requires synchronized IMU+mic transient timing */
      mic.post_transient_ringdown_raw = 0; /* TBD */
      mic.pre_event_noise_raw = 0; /* TBD */
      paddle_recorder_set_mic_features(&g_mgr.recorder, &mic);

      paddle_imu_sample_t s = {};
      s.timestamp_us = (uint32_t)micros();
      s.accel_mg[0] = ax; s.accel_mg[1] = ay; s.accel_mg[2] = az;
      s.gyro_mdps[0] = gx; s.gyro_mdps[1] = gy; s.gyro_mdps[2] = gz;
      s.seq = g_samples++;
      (void)paddle_session_recorder_manager_feed_sample(&g_mgr, &s);
    }

    if (g_connected) {
      // Type 1: live IMU + mic RMS (byte19)
      uint8_t p[20] = {0};
      p[0] = 1;
      put_u32_le(p + 1, now);
      put_i16_le(p + 5, ax);
      put_i16_le(p + 7, ay);
      put_i16_le(p + 9, az);
      put_i16_le(p + 11, gx);
      put_i16_le(p + 13, gy);
      put_i16_le(p + 15, gz);
      put_u16_le(p + 17, g_seq++);
      p[19] = micRmsU8();
      chrLiveStream.notify(p, sizeof(p));

      // Type 2: real event metrics when new candidate detected (from recorded event features).
      paddle_session_file_info_t info = {};
      if (g_recorder_ok && paddle_session_file_get_info(&g_sf, &info) && info.event_count != g_lastEventCount) {
        g_lastEventCount = info.event_count;
        const paddle_recorder_t *rec = paddle_session_recorder_manager_recorder(&g_mgr);
        const paddle_candidate_event_v0_t *ev = (rec && rec->has_last_event) ? &rec->last_event : NULL;
        const paddle_candidate_features_t *feat = (rec && rec->has_last_event) ? &rec->last_features : NULL;

        const uint16_t micPeak = g_micLastPeak;
        const uint8_t micRms = micRmsU8();
        // DRAFT contact confirmation: IMU candidate + mic transient above threshold.
        const bool micConfirmed = (micPeak >= 1200 || micRms >= 25); // DRAFT/TBD

        auto mag3_u16 = [](uint16_t a, uint16_t b, uint16_t c) -> uint16_t {
          return (uint16_t)min(65535.0, sqrt((double)a * a + (double)b * b + (double)c * c));
        };
        auto abs16 = [](int16_t v) -> uint16_t { return (v < 0) ? (uint16_t)(-(int32_t)v) : (uint16_t)v; };

        const uint16_t durMs = ev ? ev->total_event_duration_ms : 0;
        const uint16_t accelPeakMag = feat ? feat->accel_peak_mag_mg
          : mag3_u16(abs16(ax), abs16(ay), abs16(az));
        const uint16_t gyroPeakMag = feat ? feat->gyro_peak_mag_mdps
          : mag3_u16(abs16(gx), abs16(gy), abs16(gz));
        const uint16_t accelRmsMag = feat ? feat->accel_rms_mag_mg : accelPeakMag;
        const uint16_t jerk = ev ? ev->peak_jerk_proxy_raw : 0;
        const uint16_t attDeltaMag = feat ? mag3_u16(abs16(feat->attitude_delta_deg_x10[0]),
                                                     abs16(feat->attitude_delta_deg_x10[1]),
                                                     abs16(feat->attitude_delta_deg_x10[2])) : 0;
        const uint16_t qf = ev ? ev->quality_flags : 0;

        // Setting: IMU impact + sound required by default.
        if (g_requireImuAndSound && !micConfirmed) {
          Serial.print("EVENT_SUPPRESSED_NO_SOUND count=");
          Serial.println(info.event_count);
          refresh_ble_session_source();
        } else {
        uint8_t e[20] = {0};
        e[0] = 2;
        put_u16_le(e + 1, (uint16_t)(info.event_count & 0xFFFF));
        put_u16_le(e + 3, durMs);
        put_u16_le(e + 5, accelPeakMag);
        put_u16_le(e + 7, gyroPeakMag);
        put_u16_le(e + 9, accelRmsMag);
        put_u16_le(e + 11, jerk);
        put_u16_le(e + 13, attDeltaMag);
        put_u16_le(e + 15, micPeak); // real derived mic envelope peak (no raw audio)
        e[17] = micRms;               // real derived mic RMS proxy
        uint8_t flags = (uint8_t)(1 << 0); // bit0=imu hit
        if (micConfirmed) flags |= (uint8_t)(1 << 1); // bit1=mic confirmed
        if (ev && (qf & PADDLE_RECORDER_QF_FEATURE_PLACEHOLDER) == 0) flags |= (uint8_t)(1 << 2); // bit2=real extracted features
        if (qf & PADDLE_FEATURE_QF_AUDIO_UNAVAILABLE) flags |= (uint8_t)(1 << 3);
        if (qf & PADDLE_FEATURE_QF_CLIPPING_SUSPECTED) flags |= (uint8_t)(1 << 4);
        if (qf & PADDLE_FEATURE_QF_SEQ_GAP_DETECTED) flags |= (uint8_t)(1 << 5);
        if (qf & PADDLE_FEATURE_QF_WINDOW_TRUNCATED) flags |= (uint8_t)(1 << 6);
        e[18] = flags;
        e[19] = (uint8_t)(qf & 0xFF); // quality flags low byte (real)
        chrLiveStream.notify(e, sizeof(e));

        Serial.print("EVENT_DETECTED count=");
        Serial.print(info.event_count);
        if (ev) {
          Serial.print(" seq="); Serial.print((unsigned long)ev->event_sequence);
          Serial.print(" durMs="); Serial.print((unsigned)ev->total_event_duration_ms);
          Serial.print(" accelPeakMagMg="); Serial.print((unsigned)accelPeakMag);
          Serial.print(" gyroPeakMagMdps="); Serial.print((unsigned)gyroPeakMag);
          Serial.print(" accelRmsMagMg="); Serial.print((unsigned)accelRmsMag);
          Serial.print(" jerk="); Serial.print((unsigned)jerk);
          Serial.print(" attDeltaMagDegX10="); Serial.print((unsigned)attDeltaMag);
          Serial.print(" qf=0x"); Serial.print((unsigned)qf, HEX);
        }
        Serial.print(" micPeak=");
        Serial.print(micPeak);
        Serial.print(" micRms=");
        Serial.print(micRms);
        Serial.print(" micConfirmed=");
        Serial.println(micConfirmed ? 1 : 0);
        refresh_ble_session_source();
        }
      }
    }
  }
  delay(2);
}
