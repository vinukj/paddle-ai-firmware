#include <Arduino.h>
#include <Adafruit_TinyUSB.h>

void printChipInfo() {
  Serial.println("==========================================");
  Serial.println("   Seeed XIAO nRF52840 Sense - Chip Info  ");
  Serial.println("==========================================");
  
  Serial.print("CPU Freq: ");
  Serial.print(F_CPU / 1000000);
  Serial.println(" MHz (ARM Cortex-M4F)");

  Serial.println("Flash Size: 1MB internal + 2MB QSPI Flash");
  Serial.println("RAM Size: 256 KB");

  uint32_t id0 = NRF_FICR->DEVICEID[0];
  uint32_t id1 = NRF_FICR->DEVICEID[1];
  Serial.print("Device ID (FICR): 0x");
  Serial.print(id0, HEX);
  Serial.print(" 0x");
  Serial.println(id1, HEX);

  Serial.print("MAC Address: ");
  uint32_t addr0 = NRF_FICR->DEVICEADDR[0];
  uint32_t addr1 = NRF_FICR->DEVICEADDR[1] | 0xC000;
  Serial.print((addr1 >> 8) & 0xFF, HEX); Serial.print(":");
  Serial.print(addr1 & 0xFF, HEX); Serial.print(":");
  Serial.print((addr0 >> 24) & 0xFF, HEX); Serial.print(":");
  Serial.print((addr0 >> 16) & 0xFF, HEX); Serial.print(":");
  Serial.print((addr0 >> 8) & 0xFF, HEX); Serial.print(":");
  Serial.println(addr0 & 0xFF, HEX);

  Serial.println("Onboard Sensors:");
  Serial.println("  - PDM Digital Microphone (Audio)");
  Serial.println("  - 6-axis IMU (LSM6DS3TR-C)");
  Serial.println("==========================================");
}

void setup() {
  pinMode(LED_BUILTIN, OUTPUT);
  Serial.begin(115200);

  // Wait for host to open port (up to 5s)
  uint32_t timeout = millis() + 5000;
  while (!Serial && millis() < timeout) {
    digitalWrite(LED_BUILTIN, LOW);
    delay(100);
    digitalWrite(LED_BUILTIN, HIGH);
    delay(100);
  }

  printChipInfo();
}

void loop() {
  digitalWrite(LED_BUILTIN, LOW);
  delay(500);
  digitalWrite(LED_BUILTIN, HIGH);
  delay(500);
  
  static uint32_t lastPrint = 0;
  if (millis() - lastPrint >= 5000) {
    lastPrint = millis();
    Serial.print("Heartbeat [uptime ms]: ");
    Serial.println(millis());
  }
}
