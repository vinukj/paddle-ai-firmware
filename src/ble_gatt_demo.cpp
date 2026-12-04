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

extern "C" {
#include "firmware/ble/ble_service.h"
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
  if (g_connected && (now - last >= 50)) { // 20Hz notify
    last = now;
    int16_t ax = (int16_t)(imu.readFloatAccelX() * 1000.0f);
    int16_t ay = (int16_t)(imu.readFloatAccelY() * 1000.0f);
    int16_t az = (int16_t)(imu.readFloatAccelZ() * 1000.0f);
    int16_t gx = (int16_t)(imu.readFloatGyroX() * 1000.0f);
    int16_t gy = (int16_t)(imu.readFloatGyroY() * 1000.0f);
    int16_t gz = (int16_t)(imu.readFloatGyroZ() * 1000.0f);
    uint8_t p[20] = {0};
    put_u32_le(p + 0, now);
    put_i16_le(p + 4, ax);
    put_i16_le(p + 6, ay);
    put_i16_le(p + 8, az);
    put_i16_le(p + 10, gx);
    put_i16_le(p + 12, gy);
    put_i16_le(p + 14, gz);
    put_u16_le(p + 16, g_seq++);
    // bytes 18-19 reserved
    chrDataChunk.notify(p, sizeof(p));
  }
  delay(2);
}
