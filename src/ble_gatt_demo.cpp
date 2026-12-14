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
extern "C" {
#include <nrfx_qspi.h>
#include <hal/nrf_qspi.h>
}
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

static paddle_session_file_t g_sf;
static paddle_session_recorder_manager_t g_mgr;
static bool g_recorder_ok = false;
static uint32_t g_samples = 0;
static uint32_t g_lastEventCount = 0;
static volatile bool g_cmdStartRequested = false;
static volatile uint64_t g_pendingStartUnixMs = 0; // phone wall-clock at START
static volatile bool g_cmdStopRequested = false;
static volatile bool g_publishRequested = false; // chunk/status prepare deferred to loop
static volatile bool g_sessionActive = false;

// --- Persistent session mirror on onboard QSPI flash (P25Q16H, 2MB).
// The framed session image streams to a 1536KB region via sector cache
// as it grows (sector-erase on demand), so an unsynced session survives
// reset/power loss. Region is invalidated ONLY after phone commit+delete.
static const uint32_t kQspiRegionAddr = 0x000000u;
static const uint32_t kQspiRegionSize = 1536u * 1024u;
static const uint32_t kQspiSectorSize = 4096u;
static bool g_persistOk = false;
static uint8_t g_qspiBounce[256] __attribute__((aligned(4)));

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

// Most recent mic peak incl. the in-progress 100ms window. The completed-
// window value alone races with candidate timing (tap lands after the
// candidate check but before the window closes) and misses real hits.
static inline uint16_t micPeakRecent() {
  uint16_t a = g_micWindowPeak;
  uint16_t b = g_micLastPeak;
  return a > b ? a : b;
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
}

void disconnect_callback(uint16_t conn_handle, uint8_t reason) {
  (void)conn_handle;
  g_connected = false;
  paddle_ble_gatt_set_connected(false);
  (void)reason;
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
  memset(g_readBuf, 0, sizeof(g_readBuf));
  size_t out_len = 0;
  auto st = paddle_ble_gatt_handle_read(PADDLE_BLE_UUID_CHAR_SESSION_INDEX, offset, g_readBuf, sizeof(g_readBuf), &out_len);
  if (st == PADDLE_BLE_GATT_STATUS_OK && out_len > 0) {
    chr->write(g_readBuf, out_len);
  } else {
    // Always reply to avoid GATT read errors (e.g. Android GATT_ERROR 133).
    uint8_t empty[14] = {0};
    chr->write(empty, sizeof(empty));
  }
}

static bool qspiInit() {
  nrfx_qspi_config_t config;
  memset(&config, 0, sizeof(config));
  config.xip_offset = 0;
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
  config.phy_if.sck_freq = NRF_QSPI_FREQ_32MDIV16; // 2MHz (slowest available)
  config.irq_priority = 6;
  return nrfx_qspi_init(&config, NULL, NULL) == NRFX_SUCCESS;
}

// In blocking mode the driver returns once data is SENT; the flash may
// still be programming/erasing internally and silently ignores the next
// command. Poll WIP after every write/erase.
static void qspiWaitIdle() {
  const uint32_t start = millis();
  while (nrfx_qspi_mem_busy_check() == NRFX_ERROR_BUSY) {
    if (millis() - start > 500) break;
  }
}

static bool qspiEraseSector(uint32_t addr) {
  bool ok = nrfx_qspi_erase(NRF_QSPI_ERASE_LEN_4KB, addr) == NRFX_SUCCESS;
  qspiWaitIdle();
  return ok;
}

static bool qspiWriteAt(uint32_t pos, const uint8_t *data, uint32_t len) {
  while (len > 0) {
    uint32_t pageOff = (kQspiRegionAddr + pos) % 256u;
    uint32_t chunk = 256u - pageOff;
    if (chunk > len) chunk = len;
    memcpy(g_qspiBounce, data, chunk);
    nrfx_err_t werr = nrfx_qspi_write(g_qspiBounce, chunk, kQspiRegionAddr + pos);
    if (werr != NRFX_SUCCESS) {
      Serial.print("QSPI_WRITE_FAIL pos="); Serial.print(pos);
      Serial.print(" len="); Serial.print(chunk);
      Serial.print(" err="); Serial.println((int)werr);
      return false;
    }
    qspiWaitIdle();
    { // read-back verify (storage integrity)
      uint8_t back[4];
      (void)back;
      static uint8_t vbuf[256] __attribute__((aligned(4)));
      if (nrfx_qspi_read(vbuf, chunk, kQspiRegionAddr + pos) == NRFX_SUCCESS &&
          memcmp(vbuf, g_qspiBounce, chunk) != 0) {
        Serial.print("QSPI_VERIFY_FAIL pos="); Serial.print(pos);
        Serial.print(" len="); Serial.println(chunk);
        return false;
      }
    }
    pos += chunk; data += chunk; len -= chunk;
  }
  return true;
}

static bool qspiReadAt(uint32_t pos, uint8_t *out, uint32_t len) {
  while (len > 0) {
    uint32_t chunk = len > 256u ? 256u : len;
    if (nrfx_qspi_read(g_qspiBounce, chunk, kQspiRegionAddr + pos) != NRFX_SUCCESS) return false;
    memcpy(out, g_qspiBounce, chunk);
    pos += chunk; out += chunk; len -= chunk;
  }
  return true;
}

// --- Streaming sector cache: session frames append through io_write into
// a 4KB sector cache; sectors flush (erase+program) when full, on stop,
// and every 2s. Power loss loses at most the unflushed sector tail, which
// frame CRC recovery discards; committed checkpoints in prior sectors hold.
typedef struct {
  bool loaded;
  bool dirty;
  bool fresh; // next sector load fills 0xFF (new session) instead of flash
  uint32_t sector;
  uint8_t cache[4096] __attribute__((aligned(4)));
} QspiSectorCache;
static QspiSectorCache g_qcache;

static bool qspiCacheFlush() {
  if (!g_qcache.loaded || !g_qcache.dirty) return true;
  const uint32_t base = g_qcache.sector * kQspiSectorSize;
  // Program + full-sector readback verify with retry: page-program
  // completion signalling on this chip/driver proved unreliable
  // (bytes read back erased/zero after a seemingly-good write).
  for (int attempt = 0; attempt < 3; ++attempt) {
    if (!qspiEraseSector(kQspiRegionAddr + base)) continue;
    if (!qspiWriteAt(base, g_qcache.cache, kQspiSectorSize)) continue;
    bool match = true;
    for (uint32_t off = 0; off < kQspiSectorSize && match; off += 256u) {
      static uint8_t vbuf[256] __attribute__((aligned(4)));
      if (nrfx_qspi_read(vbuf, 256, kQspiRegionAddr + base + off) != NRFX_SUCCESS ||
          memcmp(vbuf, g_qcache.cache + off, 256) != 0) {
        match = false;
      }
    }
    if (match) {
      g_qcache.dirty = false;
      return true;
    }
    Serial.print("QSPI_FLUSH_RETRY sector=");
    Serial.print(g_qcache.sector);
    Serial.print(" attempt=");
    Serial.println(attempt);
  }
  Serial.print("QSPI_FLUSH_FAIL sector=");
  Serial.println(g_qcache.sector);
  return false;
}

static bool qspiIoRead(void *ctx, uint32_t off, uint8_t *out, uint32_t len) {
  (void)ctx;
  while (len > 0) {
    uint32_t sec = off / kQspiSectorSize;
    uint32_t secoff = off % kQspiSectorSize;
    uint32_t chunk = kQspiSectorSize - secoff;
    if (chunk > len) chunk = len;
    if (g_qcache.loaded && g_qcache.sector == sec) {
      memcpy(out, g_qcache.cache + secoff, chunk);
    } else if (!qspiReadAt(sec * kQspiSectorSize + secoff, out, chunk)) {
      return false;
    }
    off += chunk; out += chunk; len -= chunk;
  }
  return true;
}

static bool qspiIoWrite(void *ctx, uint32_t off, const uint8_t *data, uint32_t len) {
  (void)ctx;
  while (len > 0) {
    uint32_t sec = off / kQspiSectorSize;
    uint32_t secoff = off % kQspiSectorSize;
    uint32_t chunk = kQspiSectorSize - secoff;
    if (chunk > len) chunk = len;
    if (!g_qcache.loaded || g_qcache.sector != sec) {
      if (g_qcache.loaded && g_qcache.dirty && !qspiCacheFlush()) return false;
      if (g_qcache.fresh) {
        memset(g_qcache.cache, 0xFF, sizeof(g_qcache.cache));
      } else if (!qspiReadAt(sec * kQspiSectorSize, g_qcache.cache, kQspiSectorSize)) {
        return false;
      }
      g_qcache.loaded = true;
      g_qcache.sector = sec;
      g_qcache.dirty = false;
      g_qcache.fresh = false;
    }
    memcpy(g_qcache.cache + secoff, data, chunk);
    g_qcache.dirty = true;
    off += chunk; data += chunk; len -= chunk;
  }
  return true;
}

static const paddle_session_file_io_t g_qspiIo = {qspiIoRead, qspiIoWrite, nullptr};

// Prepare for a fresh session image (supersedes any previous one).
static void qspiWipeForNewSession() {
  g_qcache.loaded = false;
  g_qcache.dirty = false;
  g_qcache.fresh = true;
  g_qcache.sector = 0xFFFFFFFFu;
}

// Invalidate the persisted image (only after phone commit+delete).
static void qspiInvalidate() {
  g_qcache.loaded = false;
  g_qcache.dirty = false;
  g_qcache.fresh = false;
  g_qcache.sector = 0xFFFFFFFFu;
  if (g_persistOk) (void)qspiEraseSector(kQspiRegionAddr);
}

static bool qspiCacheFlushPublic() {
  return g_persistOk && qspiCacheFlush();
}

// Recover persisted session (if any) from flash via streaming reads.
static bool loadPersistedSession() {
  if (!g_persistOk) return false;
  { // DEBUG dump first 256B of flash image
    static uint8_t dumpbuf[256] __attribute__((aligned(4)));
    if (qspiReadAt(0, dumpbuf, 256)) {
      Serial.print("FLASHDUMP=");
      for (int i = 0; i < 256; ++i) { if (dumpbuf[i] < 16) Serial.print('0'); Serial.print(dumpbuf[i], HEX); }
      Serial.println();
    }
  }
  g_qcache.loaded = false;
  g_qcache.dirty = false;
  g_qcache.fresh = false;
  g_qcache.sector = 0xFFFFFFFFu;
  if (paddle_session_file_init_flash(&g_sf, &g_qspiIo, kQspiRegionSize) != PADDLE_JOURNAL_OK) return false;
  { // DEBUG byte compare direct vs io at 216
    static uint8_t db1[40] __attribute__((aligned(4)));
    static uint8_t db2[40] __attribute__((aligned(4)));
    (void)qspiReadAt(216, db1, 30);
    (void)g_qspiIo.read(g_qspiIo.ctx, 216, db2, 30);
    Serial.print("DIRECT216=");
    for (int i = 0; i < 30; ++i) { if (db1[i] < 16) Serial.print('0'); Serial.print(db1[i], HEX); }
    Serial.println();
    Serial.print("IO216=");
    for (int i = 0; i < 30; ++i) { if (db2[i] < 16) Serial.print('0'); Serial.print(db2[i], HEX); }
    Serial.println();
  }
  { // DEBUG frame scan
    uint32_t spos = 0;
    for (int i = 0; i < 8; ++i) {
      paddle_session_frame_view_t fv;
      auto fst = paddle_session_file_read_frame(&g_sf, spos, &fv);
      Serial.print("FRAME @"); Serial.print(spos);
      Serial.print(" st="); Serial.print((int)fst);
      Serial.print(" type="); Serial.print((int)fv.type);
      Serial.print(" len="); Serial.print(fv.payload_len);
      Serial.print(" seq="); Serial.println(fv.seq_or_id);
      if (fst != PADDLE_JOURNAL_OK) break;
      spos += fv.frame_size;
    }
  }
  if (paddle_session_file_recover(&g_sf) != PADDLE_JOURNAL_OK) return false;
  Serial.print("RECOVERDBG write="); Serial.print(g_sf.write_pos);
  Serial.print(" committed="); Serial.print(g_sf.committed_pos);
  Serial.print(" events="); Serial.println(g_sf.event_count);
  return g_sf.write_pos > 0;
}

// Stored-value serving (read-authorize callbacks do not reply reliably on
// this stack; plain readable values do). Prepared synchronously on every
// transfer-control write so the phone's immediately-following read is fresh.
static void publishChunkValue() {
  memset(g_readBuf, 0, sizeof(g_readBuf));
  size_t out_len = 0;
  auto st = paddle_ble_gatt_handle_read(PADDLE_BLE_UUID_CHAR_DATA_CHUNK, 0, g_readBuf, sizeof(g_readBuf), &out_len);
  if (st == PADDLE_BLE_GATT_STATUS_OK && out_len > 0) {
    chrDataChunk.write(g_readBuf, out_len);
  } else {
    uint8_t empty[12] = {0};
    chrDataChunk.write(empty, sizeof(empty));
  }
}

static void publishStatusValue() {
  memset(g_readBuf, 0, 64);
  size_t out_len = 0;
  auto st = paddle_ble_gatt_handle_read(PADDLE_BLE_UUID_CHAR_STATUS_ERROR, 0, g_readBuf, 64, &out_len);
  if (st == PADDLE_BLE_GATT_STATUS_OK && out_len > 0) {
    chrStatusError.write(g_readBuf, out_len);
  } else {
    chrStatusError.write(g_readBuf, 4);
  }
}

static void refresh_ble_session_source() {
  // Real store-and-forward: expose committed session bytes for BLE sync.
  if (!g_recorder_ok) return;
  // Checkpoint (commit boundary) only when new events arrived; an
  // unconditional checkpoint every refresh would fill the session buffer.
  {
    paddle_session_file_info_t info;
    static uint32_t lastCkptEvents = 0xFFFFFFFFu;
    if (paddle_session_file_get_info(&g_sf, &info) == PADDLE_JOURNAL_OK &&
        info.event_count != lastCkptEvents) {
      if (paddle_session_recorder_manager_checkpoint(&g_mgr) == PADDLE_SESSION_RECORDER_OK) {
        lastCkptEvents = info.event_count;
      }
    }
  }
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
  publishStatusValue();
}

static void doStartSession() {
  // New session supersedes any previous persisted image (the app syncs and
  // deletes pending data before starting; see deleted-edge handling in loop).
  qspiWipeForNewSession();
  (void)paddle_session_recorder_manager_stop(&g_mgr);
  (void)paddle_session_file_init_flash(&g_sf, &g_qspiIo, kQspiRegionSize);
  (void)paddle_session_recorder_manager_init(&g_mgr);
  (void)paddle_session_recorder_manager_attach_session_file(&g_mgr, &g_sf);

  paddle_candidate_detector_config_t det = {};
  det.accel_threshold_mg = 2500;
  det.gyro_threshold_mdps = 250000;
  det.min_samples_above = 2;
  det.cooldown_samples = 150;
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
  cfg.session_start_unix_ms = g_pendingStartUnixMs; // copied into header by manager_start
  uint32_t t = millis();
  for (int i = 0; i < 16; ++i) cfg.header.device_session_uuid[i] = (uint8_t)(0xA0 + i);
  memcpy(&cfg.header.device_session_uuid[12], &t, sizeof(t));
  memcpy(cfg.trailer.trailer_magic, "PDST", 4);
  cfg.checkpoint_interval_samples = 0; /* checkpoints gated on new events (refresh) */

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
  (void)qspiCacheFlushPublic();
  Serial.println("CMD_STOP_SESSION");
}

void write_transfer_ctrl(uint16_t conn_hdl, BLECharacteristic *chr, uint8_t *data, uint16_t len) {
  (void)conn_hdl; (void)chr;
  // App-level real commands (start/stop recording) carried on transfer control.
  if (len == 32 && data != NULL) {
    const uint8_t op = data[0];
    if (op == 0x10) { // START SESSION (defer to loop to avoid race/crash in BLE callback)
      // Phone sends its wall-clock unix ms in payload bytes 4..11 (LE) so the
      // persisted session header carries a real start timestamp.
      uint64_t unixMs = 0;
      for (int i = 0; i < 8; ++i) unixMs |= (uint64_t)data[4 + i] << (8 * i);
      g_pendingStartUnixMs = unixMs;
      g_cmdStartRequested = true;
      return;
    } else if (op == 0x11) { // STOP SESSION
      g_cmdStopRequested = true;
      return;
    }
  }
  paddle_ble_gatt_handle_write(PADDLE_BLE_UUID_CHAR_TRANSFER_CONTROL, data, len);
  // Prepare fresh chunk/status values in loop (not callback): publish reads
  // the QSPI sector cache, which the loop task also mutates.
  g_publishRequested = true;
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

  // Persistent session storage (internal flash LittleFS). Session survives
  // reset/power loss until phone syncs it and requests delete (BLE op 6).
  g_persistOk = qspiInit();
  Serial.println(g_persistOk ? "PERSIST_OK" : "PERSIST_FAILED_RAM_ONLY");

  auto configureDetector = []() {
    paddle_candidate_detector_config_t det = {};
    det.accel_threshold_mg = 2500;
    det.gyro_threshold_mdps = 250000;
    det.min_samples_above = 2;
    det.cooldown_samples = 150;
    det.pre_trigger_samples = 40;
    det.post_trigger_samples = 80;
    paddle_session_recorder_manager_configure_detector(&g_mgr, &det);
  };
  auto baseConfig = [](const uint8_t uuid[16]) {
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
    memcpy(cfg.header.device_session_uuid, uuid, 16);
    memcpy(cfg.trailer.trailer_magic, "PDST", 4);
    cfg.checkpoint_interval_samples = 0; /* gated on new events */
    cfg.session_start_mono_ms = millis();
    return cfg;
  };

  const bool recovered = loadPersistedSession();
  if (recovered) {
    // Restore unsynced session from flash: syncable immediately, and a
    // mid-session (no-trailer) image resumes via RECOVERED state on feed.
    uint8_t uuid[16] = {0};
    paddle_session_header_v0_t hdr;
    uint32_t nextOff = 0;
    if (paddle_session_file_read_header(&g_sf, 0, &hdr, &nextOff) == PADDLE_JOURNAL_OK) {
      memcpy(uuid, hdr.device_session_uuid, 16);
    }
    if (paddle_session_recorder_manager_init(&g_mgr) &&
        paddle_session_recorder_manager_attach_session_file(&g_mgr, &g_sf) == PADDLE_SESSION_RECORDER_OK) {
      configureDetector();
      auto cfg = baseConfig(uuid);
      paddle_session_recorder_manager_set_config(&g_mgr, &cfg);
      auto rst = paddle_session_recorder_manager_recover(&g_mgr);
      if (rst == PADDLE_SESSION_RECORDER_OK) {
        g_recorder_ok = true;
        g_sessionActive = (paddle_session_recorder_manager_state(&g_mgr) != PADDLE_SESSION_RECORDER_STOPPED);
        paddle_session_file_info_t info;
        paddle_session_file_get_info(&g_sf, &info);
        Serial.print("PERSIST_RECOVERED events="); Serial.print(info.event_count);
        Serial.print(" committed="); Serial.print(info.committed_pos);
        Serial.print(" active="); Serial.println(g_sessionActive ? 1 : 0);
      } else {
        Serial.println("PERSIST_RECOVER_FAILED");
      }
    }
  }
  if (!g_recorder_ok) {
    if (paddle_session_file_init_flash(&g_sf, &g_qspiIo, kQspiRegionSize) == PADDLE_JOURNAL_OK &&
        paddle_session_recorder_manager_init(&g_mgr) &&
        paddle_session_recorder_manager_attach_session_file(&g_mgr, &g_sf) == PADDLE_SESSION_RECORDER_OK) {
      qspiWipeForNewSession();
      configureDetector();
      uint8_t uuid[16];
      for (int i = 0; i < 16; ++i) uuid[i] = (uint8_t)(0xA0 + i);
      auto cfg = baseConfig(uuid);
      if (paddle_session_recorder_manager_set_config(&g_mgr, &cfg) == PADDLE_SESSION_RECORDER_OK &&
          paddle_session_recorder_manager_start(&g_mgr) == PADDLE_SESSION_RECORDER_OK) {
        g_recorder_ok = true;
        g_sessionActive = true;
        Serial.println("RECORDER_OK");
      } else {
        Serial.println("RECORDER_START_FAILED");
      }
    } else {
      Serial.println("RECORDER_INIT_FAILED");
    }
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
  {
    uint8_t empty[12] = {0};
    chrDataChunk.write(empty, sizeof(empty));
  }

  chrLiveStream.setProperties(CHR_PROPS_NOTIFY);
  chrLiveStream.setPermission(SECMODE_OPEN, SECMODE_NO_ACCESS);
  chrLiveStream.setMaxLen(20);
  chrLiveStream.setFixedLen(20);
  chrLiveStream.begin();

  chrStatusError.setProperties(CHR_PROPS_READ | CHR_PROPS_NOTIFY);
  chrStatusError.setPermission(SECMODE_OPEN, SECMODE_NO_ACCESS);
  chrStatusError.setMaxLen(64);
  chrStatusError.begin();
  publishStatusValue();

  // Publish real session index value after chars are initialized.
  refresh_ble_session_source();

  startAdv();
  Serial.println("ADV_STARTED name=PaddleLive");
}

void loop() {
  paddle_ble_poll();
  paddle_ble_gatt_poll();
  if (g_pdmOk) consumePdmWindow();

  if (g_publishRequested) {
    g_publishRequested = false;
    publishChunkValue();
    publishStatusValue();
  }
  if (g_cmdStopRequested) {
    g_cmdStopRequested = false;
    doStopSession();
  }
  if (g_cmdStartRequested) {
    g_cmdStartRequested = false;
    doStartSession();
  }

  // Sector cache flushes on sector-full / stop / periodic timer below.

  static uint32_t lastRefreshMs = 0;
  if (millis() - lastRefreshMs > 2000) {
    lastRefreshMs = millis();
    // Phone committed + requested delete (BLE op 6): only now may the
    // persisted image go away, and stop re-serving the deleted session.
    paddle_ble_transfer_status_t ts;
    paddle_ble_get_transfer_status(&ts);
    static bool prevDeleted = false;
    if (ts.deleted && !prevDeleted) {
      // Only wipe when the deleted session is the one currently held;
      // a stale delete edge must not kill a just-started new session.
      const bool sameSession =
          memcmp(ts.selected_session_id, g_mgr.config.header.device_session_uuid, 16) == 0;
      if (sameSession) {
        qspiInvalidate();
        g_recorder_ok = false;
        g_sessionActive = false;
        Serial.println("PERSIST_DELETED_AFTER_SYNC");
      }
    }
    prevDeleted = ts.deleted;
    refresh_ble_session_source();
    (void)qspiCacheFlushPublic();
    { // DEBUG: watch frame-CRC bytes at 244 in flash (5 repeated reads)
      static uint8_t dbg[30] __attribute__((aligned(4)));
      for (int rep = 0; rep < 5; ++rep) {
        if (g_persistOk && qspiReadAt(240, dbg, 8)) {
          Serial.print("R244=");
          for (int i = 0; i < 8; ++i) { if (dbg[i] < 16) Serial.print('0'); Serial.print(dbg[i], HEX); }
          Serial.println();
        }
      }
      if (g_persistOk && qspiReadAt(216, dbg, 30)) {
        Serial.print("FLASH244=");
        for (int i = 26; i < 30; ++i) { if (dbg[i] < 16) Serial.print('0'); Serial.print(dbg[i], HEX); }
        Serial.print(" cache=")
        ;
        Serial.print(g_qcache.cache[244], HEX); Serial.print(g_qcache.cache[245], HEX);
        Serial.println();
      }
    }
  }

  static uint32_t last = 0;
  const uint32_t now = millis();
  if (now - last >= 20) { // 50Hz sample
    last = now;
    int16_t ax = (int16_t)(imu.readFloatAccelX() * 1000.0f);
    int16_t ay = (int16_t)(imu.readFloatAccelY() * 1000.0f);
    int16_t az = (int16_t)(imu.readFloatAccelZ() * 1000.0f);
    // Gyro in mdps needs int32: real swings reach ~2000 dps, far beyond
    // the int16 mdps range (+-32.767 dps) which saturated every swing.
    auto clampI32 = [](int32_t v, int32_t lo, int32_t hi) { return v < lo ? lo : (v > hi ? hi : v); };
    int32_t gx = clampI32((int32_t)(imu.readFloatGyroX() * 1000.0f), -2000000, 2000000);
    int32_t gy = clampI32((int32_t)(imu.readFloatGyroY() * 1000.0f), -2000000, 2000000);
    int32_t gz = clampI32((int32_t)(imu.readFloatGyroZ() * 1000.0f), -2000000, 2000000);

    // Detector diagnostics (peak-hold since last print): proves whether
    // real swings cross thresholds, and in what units the IMU reports.
    {
      static uint16_t peakAccel = 0;
      static uint32_t peakGyro = 0;
      static uint32_t lastDiagMs = 0;
      auto amax = [](int32_t v) -> uint32_t { return v < 0 ? (uint32_t)(-(int32_t)v) : (uint32_t)v; };
      uint32_t a1 = amax(ax), a2 = amax(ay), a3 = amax(az);
      uint32_t am = a1 > a2 ? (a1 > a3 ? a1 : a3) : (a2 > a3 ? a2 : a3);
      uint32_t g1 = amax(gx), g2 = amax(gy), g3 = amax(gz);
      uint32_t gm = g1 > g2 ? (g1 > g2 ? g1 : g3) : (g2 > g3 ? g2 : g3);
      if (am > peakAccel) peakAccel = (uint16_t)am;
      if (gm > peakGyro) peakGyro = gm;
      if (g_sessionActive && (now - lastDiagMs >= 1000)) {
        lastDiagMs = now;
        paddle_session_file_info_t dinfo;
        uint32_t evCount = 0;
        if (paddle_session_file_get_info(&g_sf, &dinfo) == PADDLE_JOURNAL_OK) evCount = dinfo.event_count;
        Serial.print("DIAG peakAccelMg="); Serial.print(peakAccel);
        Serial.print(" peakGyroMdps="); Serial.print(peakGyro);
        Serial.print(" fed="); Serial.print(g_samples);
        Serial.print(" events="); Serial.println(evCount);
        peakAccel = 0; peakGyro = 0;
      }
    }

    if (g_recorder_ok) {
      /* Real derived mic impact features (no raw audio) snapshot for recorder. */
      paddle_recorder_mic_features_t mic = {};
      mic.valid = g_pdmOk;
      mic.envelope_peak_raw = micPeakRecent();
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
      // Pause live type-1 flood during chunk transfer: continuous
      // notifications starve ATT read responses (Android GATT 133).
      paddle_ble_transfer_status_t tstat;
      paddle_ble_get_transfer_status(&tstat);
      const bool transferring = (tstat.sync_state == PADDLE_BLE_SYNC_TRANSFERRING);
      if (!transferring) {
      // Type 1: live IMU + mic RMS (byte19)
      uint8_t p[20] = {0};
      p[0] = 1;
      put_u32_le(p + 1, now);
      put_i16_le(p + 5, ax);
      put_i16_le(p + 7, ay);
      put_i16_le(p + 9, az);
      auto sat16 = [](int32_t v) -> int16_t { return v > 32767 ? 32767 : (v < -32768 ? -32768 : (int16_t)v); };
      put_i16_le(p + 11, sat16(gx));
      put_i16_le(p + 13, sat16(gy));
      put_i16_le(p + 15, sat16(gz));
      put_u16_le(p + 17, g_seq++);
      p[19] = micRmsU8();
      chrLiveStream.notify(p, sizeof(p));
      } // !transferring

      // Type 2: real event metrics when new candidate detected (from recorded event features).
      paddle_session_file_info_t info = {};
      if (g_recorder_ok && paddle_session_file_get_info(&g_sf, &info) == PADDLE_JOURNAL_OK && info.event_count != g_lastEventCount) {
        g_lastEventCount = info.event_count;
        const paddle_recorder_t *rec = paddle_session_recorder_manager_recorder(&g_mgr);
        const paddle_candidate_event_v0_t *ev = (rec && rec->has_last_event) ? &rec->last_event : NULL;
        const paddle_candidate_features_t *feat = (rec && rec->has_last_event) ? &rec->last_features : NULL;

        const uint16_t micPeak = micPeakRecent();
        const uint8_t micRms = micRmsU8();
        // DRAFT contact confirmation: IMU candidate + mic transient above threshold.
        const bool micConfirmed = (micPeak >= 2500); // DRAFT/TBD: sharp peak only; air-swing whoosh peaks observed <~1900, taps >2000

        auto mag3_u16 = [](uint16_t a, uint16_t b, uint16_t c) -> uint16_t {
          return (uint16_t)min(65535.0, sqrt((double)a * a + (double)b * b + (double)c * c));
        };
        auto abs16 = [](int16_t v) -> uint16_t { return (v < 0) ? (uint16_t)(-(int32_t)v) : (uint16_t)v; };

        const uint16_t durMs = ev ? ev->total_event_duration_ms : 0;
        const uint16_t accelPeakMag = feat ? feat->accel_peak_mag_mg
          : mag3_u16(abs16(ax), abs16(ay), abs16(az));
        const uint16_t gyroPeakMag = feat ? (feat->gyro_peak_mag_mdps > 0xFFFFu ? 0xFFFFu : (uint16_t)feat->gyro_peak_mag_mdps)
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
          Serial.print(info.event_count);
          Serial.print(" micPeakRecent=");
          Serial.println(micPeak);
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
        }
      }
    }
  }
  delay(2);
}
