/*
 * DRAFT / SPIKE — XIAO nRF52840 Sense QSPI flash read-only probe (Adafruit_SPIFlash).
 *
 * Purpose (Phase 0): verify onboard QSPI flash is reachable (P25Q16H expected).
 * READ-ONLY: reads JEDEC ID, capacity, and a small data block. NO erase/write.
 *
 * Build/flash:
 *   pio run -e seeed_xiao_nrf52840_sense_qspi_spike_adafruit -t upload
 *   pio device monitor -b 115200
 *
 * Status: DRAFT/TBD — not a storage/journal implementation.
 */

#include <Arduino.h>
#include <Adafruit_TinyUSB.h> // needed for Serial/USB CDC on this core
#include <Adafruit_SPIFlash.h>

Adafruit_FlashTransport_QSPI flashTransport;
Adafruit_SPIFlash flash(&flashTransport);

static void print_hex_byte(uint8_t b) {
  if (b < 16) Serial.print('0');
  Serial.print(b, HEX);
}

static void print_hex_buf(const uint8_t *buf, size_t len) {
  for (size_t i = 0; i < len; ++i) {
    print_hex_byte(buf[i]);
    if (i + 1 < len) Serial.print(' ');
  }
}

static void run_probe() {
  Serial.println("BOOT:QSPI_SPIKE_ADAFRUIT_READ_ONLY");
  Serial.println("policy=no_erase_no_write_read_only");
  Serial.flush();

  Serial.println("flash_begin: calling...");
  Serial.flush();
  bool ok = flash.begin();
  Serial.print("flash_begin=");
  Serial.println(ok ? "true" : "false");
  Serial.flush();
  if (!ok) {
    Serial.println("QSPI_BEGIN_FAILED");
    return;
  }

  uint32_t jedec = flash.getJEDECID();
  Serial.print("jedec_id=0x");
  Serial.println(jedec, HEX);

  uint32_t size = flash.size();
  Serial.print("size_bytes=");
  Serial.println(size);
  Serial.print("size_mb=");
  Serial.println((double)size / (1024.0 * 1024.0), 3);

  uint16_t page = flash.pageSize();
  uint16_t numPages = flash.numPages();
  Serial.print("page_size=");
  Serial.println(page);
  Serial.print("num_pages=");
  Serial.println(numPages);

  uint8_t buf[16];
  memset(buf, 0, sizeof(buf));
  bool r = flash.readBuffer(0x000000u, buf, sizeof(buf));
  Serial.print("read0_ok=");
  Serial.println(r ? "true" : "false");
  Serial.print("read0_16B=");
  print_hex_buf(buf, sizeof(buf));
  Serial.println();

  Serial.println("QSPI_SPIKE_DONE");
}

void setup() {
  pinMode(LED_BUILTIN, OUTPUT);
  digitalWrite(LED_BUILTIN, LOW);
  Serial.begin(115200);
  const uint32_t start = millis();
  while (!Serial && (millis() - start) < 4000) {
    delay(10);
  }
  Serial.println("SETUP:QSPI_SPIKE_READY");
  Serial.flush();
}

void loop() {
  digitalWrite(LED_BUILTIN, HIGH);
  run_probe();
  Serial.println("---");
  digitalWrite(LED_BUILTIN, LOW);
  delay(5000);
}
