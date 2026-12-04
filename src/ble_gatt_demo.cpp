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
BLECharacteristic chrDataChunk(PADDLE_BLE_UUID_CHAR_DATA_CHUNK); // used for live IMU notify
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

void read_device_info(uint16_t conn_hdl, BLECharacteristic *chr, ble_gatts_evt_read_t *request) {
  (void)conn_hdl; (void)request;
  uint8_t buf[PADDLE_BLE_DEVICE_INFO_SERIALIZED_MAX];
  size_t out_len = 0;
  auto st = paddle_ble_gatt_handle_read(PADDLE_BLE_UUID_CHAR_DEVICE_INFO, 0, buf, sizeof(buf), &out_len);
  if (st == PADDLE_BLE_GATT_STATUS_OK) chr->write(buf, out_len);
}

void read_session_index(uint16_t conn_hdl, BLECharacteristic *chr, ble_gatts_evt_read_t *request) {
  (void)conn_hdl;
  uint16_t offset = request ? request->offset : 0;
  uint8_t buf[PADDLE_BLE_SESSION_INDEX_PAGE_SERIALIZED_MAX];
  size_t out_len = 0;
  auto st = paddle_ble_gatt_handle_read(PADDLE_BLE_UUID_CHAR_SESSION_INDEX, offset, buf, sizeof(buf), &out_len);
  if (st == PADDLE_BLE_GATT_STATUS_OK) chr->write(buf, out_len);
}

void read_status_error(uint16_t conn_hdl, BLECharacteristic *chr, ble_gatts_evt_read_t *request) {
  (void)conn_hdl; (void)request;
  uint8_t buf[64];
  size_t out_len = 0;
  auto st = paddle_ble_gatt_handle_read(PADDLE_BLE_UUID_CHAR_STATUS_ERROR, 0, buf, sizeof(buf), &out_len);
  if (st == PADDLE_BLE_GATT_STATUS_OK) chr->write(buf, out_len);
}

void write_transfer_ctrl(uint16_t conn_hdl, BLECharacteristic *chr, uint8_t *data, uint16_t len) {
  (void)conn_hdl; (void)chr;
  paddle_ble_gatt_handle_write(PADDLE_BLE_UUID_CHAR_TRANSFER_CONTROL, data, len);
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
    cfg.header.imu_odr_hz = 416;
    cfg.header.imu_accel_range_g = 16;
    cfg.header.imu_gyro_range_dps = 2000;
    for (int i = 0; i < 16; ++i) cfg.header.device_session_uuid[i] = (uint8_t)(0xA0 + i);
    memcpy(cfg.trailer.trailer_magic, "PDST", 4);
    cfg.checkpoint_interval_samples = 200;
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
  chrSessionIndex.setReadAuthorizeCallback(read_session_index);
  chrSessionIndex.begin();

  chrTransferCtrl.setProperties(CHR_PROPS_WRITE | CHR_PROPS_NOTIFY);
  chrTransferCtrl.setPermission(SECMODE_OPEN, SECMODE_OPEN);
  chrTransferCtrl.setMaxLen(PADDLE_BLE_TRANSFER_CTRL_MAX_PAYLOAD);
  chrTransferCtrl.setWriteCallback(write_transfer_ctrl);
  chrTransferCtrl.begin();

  chrDataChunk.setProperties(CHR_PROPS_NOTIFY | CHR_PROPS_READ);
  chrDataChunk.setPermission(SECMODE_OPEN, SECMODE_NO_ACCESS);
  chrDataChunk.setMaxLen(20);
  chrDataChunk.setFixedLen(20);
  chrDataChunk.begin();

  chrStatusError.setProperties(CHR_PROPS_READ | CHR_PROPS_NOTIFY);
  chrStatusError.setPermission(SECMODE_OPEN, SECMODE_NO_ACCESS);
  chrStatusError.setMaxLen(64);
  chrStatusError.setReadAuthorizeCallback(read_status_error);
  chrStatusError.begin();

  startAdv();
  Serial.println("ADV_STARTED name=PaddleLive");
}

void loop() {
  paddle_ble_poll();
  paddle_ble_gatt_poll();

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
      paddle_imu_sample_t s = {};
      s.timestamp_us = (uint32_t)micros();
      s.accel_mg[0] = ax; s.accel_mg[1] = ay; s.accel_mg[2] = az;
      s.gyro_mdps[0] = gx; s.gyro_mdps[1] = gy; s.gyro_mdps[2] = gz;
      s.seq = g_samples++;
      (void)paddle_session_recorder_manager_feed_sample(&g_mgr, &s);
    }

    if (g_connected) {
      // Type 1: live IMU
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
      p[19] = 0;
      chrDataChunk.notify(p, sizeof(p));

      // Type 2: real event metrics when new candidate detected
      paddle_session_file_info_t info = {};
      if (g_recorder_ok && paddle_session_file_get_info(&g_sf, &info) && info.event_count != g_lastEventCount) {
        g_lastEventCount = info.event_count;
        uint8_t e[20] = {0};
        e[0] = 2;
        put_u32_le(e + 1, now);
        put_u16_le(e + 5, (uint16_t)(info.event_count & 0xFFFF));
        // rough peak metrics from current sample (real detector event count is real; peaks are live sample snapshot)
        uint16_t pax = (uint16_t)(ax < 0 ? -ax : ax);
        uint16_t pay = (uint16_t)(ay < 0 ? -ay : ay);
        uint16_t paz = (uint16_t)(az < 0 ? -az : az);
        uint16_t pgx = (uint16_t)(gx < 0 ? -gx : gx);
        uint16_t pgy = (uint16_t)(gy < 0 ? -gy : gy);
        uint16_t pgz = (uint16_t)(gz < 0 ? -gz : gz);
        put_u16_le(e + 7, pax);
        put_u16_le(e + 9, pay);
        put_u16_le(e + 11, paz);
        put_u16_le(e + 13, pgx);
        put_u16_le(e + 15, pgy);
        put_u16_le(e + 17, pgz);
        e[19] = 1; // event flag
        chrDataChunk.notify(e, sizeof(e));
        Serial.print("EVENT_DETECTED count=");
        Serial.println(info.event_count);
      }
    }
  }
  delay(2);
}
