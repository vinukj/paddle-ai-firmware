/*
 * DRAFT / SPIKE — XIAO nRF52840 Sense PDM mic feature-only probe.
 *
 * Purpose (Phase 0): verify PDM mic capture and compute simple audio features
 * (RMS / peak amplitude) over short windows. NO raw audio is stored or printed
 * in normal operation.
 *
 * Privacy/safety (docs/paddle.md §2, §9): do NOT store or stream raw audio by
 * default. This sketch prints only aggregate feature values.
 *
 * Build/flash:
 *   pio run -e seeed_xiao_nrf52840_sense_pdm_spike -t upload
 *   pio device monitor -b 115200
 *
 * Status: DRAFT/TBD — not calibrated, not a production feature extractor.
 */

#include <Arduino.h>
#include <Adafruit_TinyUSB.h> // needed for Serial/USB CDC on this core
#include <PDM.h>
#include <math.h>

namespace {

constexpr int kChannels = 1;
constexpr int kSampleRateHz = 16000;  // DRAFT/TBD: verify supported rate on hardware
constexpr size_t kBufferSamples = 256;
constexpr uint32_t kReportIntervalMs = 500;

int16_t g_sampleBuffer[kBufferSamples];
volatile size_t g_samplesRead = 0;
volatile bool g_bufferOverrun = false;

uint64_t g_sumSquares = 0;
uint32_t g_windowSamples = 0;
int16_t g_windowPeak = 0;
uint32_t g_windowCallbacks = 0;
uint32_t g_windowOverruns = 0;
uint32_t g_lastReportMs = 0;

void onPDMdata() {
  const int bytesAvailable = PDM.available();
  if (bytesAvailable <= 0) return;

  const size_t requested = static_cast<size_t>(bytesAvailable);
  const size_t capacityBytes = sizeof(g_sampleBuffer);
  const size_t toRead = requested > capacityBytes ? capacityBytes : requested;
  if (requested > capacityBytes) {
    g_bufferOverrun = true;
  }

  // Read into local buffer only; raw samples are not stored beyond this window.
  PDM.read(g_sampleBuffer, static_cast<int>(toRead));
  g_samplesRead = toRead / sizeof(int16_t);
}

}  // namespace

void setup() {
  Serial.begin(115200);
  const uint32_t start = millis();
  while (!Serial && (millis() - start) < 4000) {
    delay(10);
  }

  Serial.println("BOOT:PDM_SPIKE_FEATURE_ONLY");
  Serial.println("policy=no_raw_audio_storage_or_print");
  Serial.println("fields=ms,window_samples,callbacks,overruns,rms,peak");

  PDM.onReceive(onPDMdata);
  // DRAFT/TBD: gain needs calibration/noise-floor checks.
  PDM.setGain(20);

  if (!PDM.begin(kChannels, kSampleRateHz)) {
    Serial.println("PDM_BEGIN_FAILED");
    while (true) {
      delay(1000);
    }
  }

  g_lastReportMs = millis();
}

void loop() {
  size_t samples = 0;
  bool overrun = false;
  noInterrupts();
  samples = g_samplesRead;
  overrun = g_bufferOverrun;
  g_samplesRead = 0;
  g_bufferOverrun = false;
  interrupts();

  if (samples > 0) {
    // Compute aggregate features only; do not print/store raw samples.
    uint64_t sumSquares = 0;
    int16_t peak = 0;
    for (size_t i = 0; i < samples; ++i) {
      const int16_t s = g_sampleBuffer[i];
      const int16_t a = static_cast<int16_t>(s < 0 ? -s : s);
      if (a > peak) peak = a;
      sumSquares += static_cast<uint32_t>(static_cast<int32_t>(s) * static_cast<int32_t>(s));
    }

    noInterrupts();
    g_sumSquares += sumSquares;
    g_windowSamples += static_cast<uint32_t>(samples);
    if (peak > g_windowPeak) g_windowPeak = peak;
    g_windowCallbacks += 1;
    if (overrun) g_windowOverruns += 1;
    interrupts();
  }

  const uint32_t now = millis();
  if ((now - g_lastReportMs) < kReportIntervalMs) {
    delay(1);
    return;
  }

  uint64_t sumSquares = 0;
  uint32_t windowSamples = 0;
  int16_t peak = 0;
  uint32_t callbacks = 0;
  uint32_t overruns = 0;
  noInterrupts();
  sumSquares = g_sumSquares;
  windowSamples = g_windowSamples;
  peak = g_windowPeak;
  callbacks = g_windowCallbacks;
  overruns = g_windowOverruns;
  g_sumSquares = 0;
  g_windowSamples = 0;
  g_windowPeak = 0;
  g_windowCallbacks = 0;
  g_windowOverruns = 0;
  g_lastReportMs = now;
  interrupts();

  const double rms = windowSamples > 0 ? sqrt(static_cast<double>(sumSquares) / static_cast<double>(windowSamples)) : 0.0;

  Serial.print("PDM,");
  Serial.print(now);
  Serial.print(",samples=");
  Serial.print(windowSamples);
  Serial.print(",callbacks=");
  Serial.print(callbacks);
  Serial.print(",overruns=");
  Serial.print(overruns);
  Serial.print(",rms=");
  Serial.print(rms, 2);
  Serial.print(",peak=");
  Serial.println(peak);
}
