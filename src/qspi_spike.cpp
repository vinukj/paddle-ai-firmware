/*
 * DRAFT / SPIKE — XIAO nRF52840 Sense QSPI flash read-only probe.
 *
 * Purpose (Phase 0): verify onboard QSPI flash is reachable (P25Q16H expected).
 * READ-ONLY: reads JEDEC ID, status register, and a small data block.
 * NO erase/write/program operations.
 *
 * Build/flash:
 *   pio run -e seeed_xiao_nrf52840_sense_qspi_spike -t upload
 *   pio device monitor -b 115200
 *
 * Status: DRAFT/TBD — not a storage/journal implementation.
 */

#include <Arduino.h>
#include <Adafruit_TinyUSB.h> // needed for Serial/USB CDC on this core

extern "C" {
#include <nrfx_qspi.h>
#include <hal/nrf_qspi.h>
}

namespace {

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

static const char *nrfx_err_name(nrfx_err_t err) {
  switch (err) {
    case NRFX_SUCCESS: return "NRFX_SUCCESS";
    case NRFX_ERROR_BUSY: return "NRFX_ERROR_BUSY";
    case NRFX_ERROR_TIMEOUT: return "NRFX_ERROR_TIMEOUT";
    case NRFX_ERROR_INVALID_STATE: return "NRFX_ERROR_INVALID_STATE";
    case NRFX_ERROR_INVALID_PARAM: return "NRFX_ERROR_INVALID_PARAM";
    case NRFX_ERROR_INVALID_ADDR: return "NRFX_ERROR_INVALID_ADDR";
    default: return "NRFX_ERROR_OTHER";
  }
}

static void run_probe() {
  Serial.println("BOOT:QSPI_SPIKE_READ_ONLY");
  Serial.println("policy=no_erase_no_write_read_only");

  nrfx_qspi_config_t config;
  memset(&config, 0, sizeof(config));
  config.xip_offset = 0;
  // Convert Arduino pin indices to nRF GPIO numbers for nrfx_qspi.
  config.pins.sck_pin = g_ADigitalPinMap[PIN_QSPI_SCK];
  config.pins.csn_pin = g_ADigitalPinMap[PIN_QSPI_CS];
  config.pins.io0_pin = g_ADigitalPinMap[PIN_QSPI_IO0];
  config.pins.io1_pin = g_ADigitalPinMap[PIN_QSPI_IO1];
  config.pins.io2_pin = g_ADigitalPinMap[PIN_QSPI_IO2];
  config.pins.io3_pin = g_ADigitalPinMap[PIN_QSPI_IO3];
  config.prot_if.readoc = NRF_QSPI_READOC_FASTREAD;
  config.prot_if.writeoc = NRF_QSPI_WRITEOC_PP;
  config.prot_if.addrmode = NRF_QSPI_ADDRMODE_24BIT;
  config.prot_if.dpmconfig = false;
  config.phy_if.sck_delay = 5;
  config.phy_if.dpmen = false;
  config.phy_if.spi_mode = NRF_QSPI_MODE_0;
  config.phy_if.sck_freq = NRF_QSPI_FREQ_32MDIV16; // 2MHz safe default
  config.irq_priority = 6; // lowest app priority on nRF52, DRAFT

  Serial.println("qspi_init: calling nrfx_qspi_init...");
  Serial.flush();
  nrfx_err_t err = nrfx_qspi_init(&config, NULL, NULL);
  Serial.print("qspi_init=");
  Serial.print(nrfx_err_name(err));
  Serial.print(" (");
  Serial.print((int)err);
  Serial.println(")");

  if (err != NRFX_SUCCESS) {
    Serial.println("QSPI_INIT_FAILED");
    nrfx_qspi_uninit();
    return;
  }

  // JEDEC ID (RDID 0x9F): opcode + 3 bytes
  nrf_qspi_cinstr_conf_t cinstr = NRFX_QSPI_DEFAULT_CINSTR(0x9F, NRF_QSPI_CINSTR_LEN_4B);
  uint8_t rdid[3] = {0, 0, 0};
  err = nrfx_qspi_cinstr_xfer(&cinstr, NULL, rdid);
  Serial.print("rdid_err=");
  Serial.println(nrfx_err_name(err));
  Serial.print("rdid=");
  print_hex_buf(rdid, sizeof(rdid));
  Serial.println();

  // Status register (RDSR 0x05): opcode + 1 byte
  cinstr = NRFX_QSPI_DEFAULT_CINSTR(0x05, NRF_QSPI_CINSTR_LEN_2B);
  uint8_t sr1 = 0;
  err = nrfx_qspi_cinstr_xfer(&cinstr, NULL, &sr1);
  Serial.print("rdsr_err=");
  Serial.println(nrfx_err_name(err));
  Serial.print("status_sr1=0x");
  print_hex_byte(sr1);
  Serial.println();

  // Read status register 2 (0x35) if supported (common on P25Q).
  cinstr = NRFX_QSPI_DEFAULT_CINSTR(0x35, NRF_QSPI_CINSTR_LEN_2B);
  uint8_t sr2 = 0;
  err = nrfx_qspi_cinstr_xfer(&cinstr, NULL, &sr2);
  Serial.print("rdsr2_err=");
  Serial.println(nrfx_err_name(err));
  Serial.print("status_sr2=0x");
  print_hex_byte(sr2);
  Serial.println();

  // Read a small aligned buffer from address 0 (read-only).
  static uint8_t __attribute__((aligned(4))) buf[16];
  memset(buf, 0, sizeof(buf));
  err = nrfx_qspi_read(buf, sizeof(buf), 0x000000u);
  Serial.print("read0_err=");
  Serial.println(nrfx_err_name(err));
  Serial.print("read0_16B=");
  print_hex_buf(buf, sizeof(buf));
  Serial.println();

  nrfx_qspi_uninit();
  Serial.println("qspi_uninit=done");
  Serial.println("QSPI_SPIKE_DONE");
}

}  // namespace

void setup() {
  Serial.begin(115200);
  const uint32_t start = millis();
  while (!Serial && (millis() - start) < 4000) {
    delay(10);
  }
}

void loop() {
  run_probe();
  Serial.println("---");
  delay(5000);
}
