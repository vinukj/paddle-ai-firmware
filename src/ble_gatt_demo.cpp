/*
 * DRAFT / DEMO — XIAO nRF52840 Sense paddle BLE GATT service (Bluefruit).
 *
 * Purpose (Phase 2 prep): expose draft paddle GATT service/characteristics
 * backed by firmware BLE stub handlers. DRAFT UUIDs/layouts - NOT protocol-final.
 *
 * Build/flash:
 *   pio run -e seeed_xiao_nrf52840_sense_ble_gatt_demo -t upload
 *   pio device monitor -b 115200
 *
 * Status: DRAFT/TBD — no real session source wired, no secure pairing.
 */

#include <Arduino.h>
#include <Adafruit_TinyUSB.h>
#include <bluefruit.h>

extern "C" {
#include "firmware/ble/ble_service.h"
}

namespace {

BLEService service(PADDLE_BLE_UUID_SERVICE_PADDLE);
BLECharacteristic chrDeviceInfo(PADDLE_BLE_UUID_CHAR_DEVICE_INFO);
BLECharacteristic chrSessionIndex(PADDLE_BLE_UUID_CHAR_SESSION_INDEX);
BLECharacteristic chrTransferCtrl(PADDLE_BLE_UUID_CHAR_TRANSFER_CONTROL);
BLECharacteristic chrDataChunk(PADDLE_BLE_UUID_CHAR_DATA_CHUNK);
BLECharacteristic chrStatusError(PADDLE_BLE_UUID_CHAR_STATUS_ERROR);

volatile bool g_connected = false;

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
  (void)conn_hdl;
  (void)request;
  uint8_t buf[PADDLE_BLE_DEVICE_INFO_SERIALIZED_MAX];
  size_t out_len = 0;
  auto st = paddle_ble_gatt_handle_read(PADDLE_BLE_UUID_CHAR_DEVICE_INFO, 0, buf, sizeof(buf), &out_len);
  if (st == PADDLE_BLE_GATT_STATUS_OK) chr->write(buf, out_len);
  else Serial.println("read_device_info: handler error");
}

void read_session_index(uint16_t conn_hdl, BLECharacteristic *chr, ble_gatts_evt_read_t *request) {
  (void)conn_hdl;
  uint16_t offset = request ? request->offset : 0;
  uint8_t buf[PADDLE_BLE_SESSION_INDEX_PAGE_SERIALIZED_MAX];
  size_t out_len = 0;
  auto st = paddle_ble_gatt_handle_read(PADDLE_BLE_UUID_CHAR_SESSION_INDEX, offset, buf, sizeof(buf), &out_len);
  if (st == PADDLE_BLE_GATT_STATUS_OK) chr->write(buf, out_len);
  else Serial.println("read_session_index: handler error");
}

void read_status_error(uint16_t conn_hdl, BLECharacteristic *chr, ble_gatts_evt_read_t *request) {
  (void)conn_hdl;
  (void)request;
  uint8_t buf[64];
  size_t out_len = 0;
  auto st = paddle_ble_gatt_handle_read(PADDLE_BLE_UUID_CHAR_STATUS_ERROR, 0, buf, sizeof(buf), &out_len);
  if (st == PADDLE_BLE_GATT_STATUS_OK) chr->write(buf, out_len);
  else Serial.println("read_status_error: handler error");
}

void write_transfer_ctrl(uint16_t conn_hdl, BLECharacteristic *chr, uint8_t *data, uint16_t len) {
  (void)conn_hdl;
  (void)chr;
  auto st = paddle_ble_gatt_handle_write(PADDLE_BLE_UUID_CHAR_TRANSFER_CONTROL, data, len);
  Serial.print("transfer_ctrl_write len=");
  Serial.print(len);
  Serial.print(" st=");
  Serial.println((int)st);
}

void startAdv() {
  Bluefruit.Advertising.stop();
  Bluefruit.Advertising.addFlags(BLE_GAP_ADV_FLAGS_LE_ONLY_GENERAL_DISC_MODE);
  Bluefruit.Advertising.addTxPower();
  Bluefruit.Advertising.addService(service);
  Bluefruit.ScanResponse.addName();
  Bluefruit.Advertising.restartOnDisconnect(true);
  Bluefruit.Advertising.setInterval(32, 244);
  Bluefruit.Advertising.setFastTimeout(30);
  Bluefruit.Advertising.start(0);
}

} // namespace

void setup() {
  Serial.begin(115200);
  const uint32_t start = millis();
  while (!Serial && (millis() - start) < 4000) {
    delay(10);
  }
  Serial.println("BOOT:BLE_GATT_DEMO_DRAFT");

  paddle_ble_init();
  paddle_ble_gatt_service_init();
  paddle_ble_start_advertising();

  Bluefruit.configPrphBandwidth(BANDWIDTH_MAX);
  Bluefruit.begin();
  Bluefruit.setTxPower(4);
  Bluefruit.setName("PaddleDraft");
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

  chrDataChunk.setProperties(CHR_PROPS_NOTIFY);
  chrDataChunk.setPermission(SECMODE_NO_ACCESS, SECMODE_NO_ACCESS);
  chrDataChunk.setMaxLen(244);
  chrDataChunk.begin();

  chrStatusError.setProperties(CHR_PROPS_READ | CHR_PROPS_NOTIFY);
  chrStatusError.setPermission(SECMODE_OPEN, SECMODE_NO_ACCESS);
  chrStatusError.setMaxLen(64);
  chrStatusError.setReadAuthorizeCallback(read_status_error);
  chrStatusError.begin();

  startAdv();
  Serial.println("ADV_STARTED name=PaddleDraft service=paddle-draft");
}

void loop() {
  static uint32_t last = 0;
  paddle_ble_poll();
  paddle_ble_gatt_poll();
  const uint32_t now = millis();
  if (now - last >= 5000) {
    last = now;
    Serial.print("HEARTBEAT ms=");
    Serial.print(now);
    Serial.print(" connected=");
    Serial.println(g_connected ? "1" : "0");
  }
  delay(10);
}
