/*
 * DRAFT / SPIKE — XIAO nRF52840 Sense BLE advert + notify probe (Bluefruit).
 *
 * Purpose (Phase 0): verify Bluefruit stack can advertise and send GATT notify
 * packets on this board/core. No IMU/PDM/flash integration.
 *
 * Build/flash:
 *   pio run -e seeed_xiao_nrf52840_sense_ble_spike -t upload
 *   pio device monitor -b 115200
 *
 * Status: DRAFT/TBD — not protocol-final, not the paddle GATT service.
 */

#include <Arduino.h>
#include <Adafruit_TinyUSB.h> // needed for Serial/USB CDC on this core
#include <bluefruit.h>

BLEService        testSvc = BLEService(0xFFF0);
BLECharacteristic testChr = BLECharacteristic(0xFFF1);

static volatile bool g_connected = false;
static uint32_t g_notifyCount = 0;

static void connect_callback(uint16_t conn_handle) {
  (void)conn_handle;
  g_connected = true;
  Serial.println("BLE_CONNECTED");
}

static void disconnect_callback(uint16_t conn_handle, uint8_t reason) {
  (void)conn_handle;
  Serial.print("BLE_DISCONNECTED reason=0x");
  Serial.println(reason, HEX);
  g_connected = false;
}

static void startAdv() {
  Bluefruit.Advertising.stop();
  Bluefruit.Advertising.addFlags(BLE_GAP_ADV_FLAGS_LE_ONLY_GENERAL_DISC_MODE);
  Bluefruit.Advertising.addTxPower();
  Bluefruit.Advertising.addService(testSvc);
  Bluefruit.ScanResponse.addName();
  Bluefruit.Advertising.restartOnDisconnect(true);
  Bluefruit.Advertising.setInterval(32, 244); // 20ms-152.5ms
  Bluefruit.Advertising.setFastTimeout(30);
  Bluefruit.Advertising.start(0); // 0 = don't stop
}

void setup() {
  pinMode(LED_BUILTIN, OUTPUT);
  for (int i=0;i<6;i++){ digitalWrite(LED_BUILTIN, HIGH); delay(80); digitalWrite(LED_BUILTIN, LOW); delay(80); }
  Serial.begin(115200);
  const uint32_t start = millis();
  while (!Serial && (millis() - start) < 4000) {
    delay(10);
  }
  Serial.println("BOOT:BLE_SPIKE_BLUEFRUIT");

  Bluefruit.configPrphBandwidth(BANDWIDTH_MAX);
  Bluefruit.begin();
  Bluefruit.setTxPower(4);
  Bluefruit.setName("PaddleBLESpike");
  Bluefruit.Periph.setConnectCallback(connect_callback);
  Bluefruit.Periph.setDisconnectCallback(disconnect_callback);

  testSvc.begin();
  testChr.setProperties(CHR_PROPS_READ | CHR_PROPS_NOTIFY);
  testChr.setPermission(SECMODE_OPEN, SECMODE_NO_ACCESS);
  testChr.setMaxLen(20);
  testChr.setFixedLen(8);
  testChr.begin();
  uint8_t initial[8] = {0};
  testChr.write(initial, sizeof(initial));

  startAdv();
  Serial.println("ADV_STARTED name=PaddleBLESpike");
}

void loop() {
  if (g_connected) {
    uint8_t payload[8] = {0};
    const uint32_t ms = millis();
    memcpy(payload, &g_notifyCount, sizeof(g_notifyCount));
    memcpy(payload + 4, &ms, sizeof(ms));
    if (testChr.notify(payload, sizeof(payload))) {
      g_notifyCount++;
      Serial.print("NOTIFY n=");
      Serial.print(g_notifyCount);
      Serial.print(" ms=");
      Serial.println(ms);
    } else {
      Serial.println("NOTIFY_FAIL");
    }
    delay(200);
  } else {
    delay(250);
  }
}
