#include <Arduino.h>
#include <Adafruit_TinyUSB.h>
#include <LSM6DS3.h>
#include <Wire.h>

// XIAO nRF52840 Sense onboard LSM6DS3TR-C IMU (I2C address 0x6A)
LSM6DS3 imu(I2C_MODE, 0x6A);

static bool imuOk = false;
static uint32_t sampleCount = 0;
static uint32_t lastSampleMs = 0;
static uint32_t windowSampleCount = 0;
static uint32_t windowStartMs = 0;
static float maxAbsAx = 0, maxAbsAy = 0, maxAbsAz = 0;
static float maxAbsGx = 0, maxAbsGy = 0, maxAbsGz = 0;
static uint32_t accelSatCount = 0;
static uint32_t gyroSatCount = 0;

// ASSUMED library defaults - verify on hardware before trusting for events.
// Common LSM6DS3 Arduino defaults: accel ±2g, gyro ±245 dps.
static constexpr float ASSUMED_ACCEL_FS_G = 2.0f;
static constexpr float ASSUMED_GYRO_FS_DPS = 245.0f;

void printChipInfo() {
  Serial.println("==========================================");
  Serial.println("   Seeed XIAO nRF52840 Sense - IMU Probe  ");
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
  Serial.println("==========================================");
}

void printImuStatus() {
  Serial.println("--- IMU Bring-up ---");
  Serial.println("Sensor: LSM6DS3TR-C (expected)");
  Serial.println("Interface: I2C, addr 0x6A");
  if (!imuOk) {
    Serial.println("IMU: INIT FAILED - check wiring/library/board");
    return;
  }

  uint8_t whoAmI = 0;
  uint16_t readResult = imu.readRegister(&whoAmI, LSM6DS3_ACC_GYRO_WHO_AM_I_REG);
  Serial.print("IMU: INIT OK, WHO_AM_I=0x");
  Serial.print(whoAmI, HEX);
  Serial.print(" (readResult=0x");
  Serial.print(readResult, HEX);
  Serial.println(")");
  Serial.println("Expected WHO_AM_I: 0x69 (LSM6DS3) or 0x6A (LSM6DS3-C/TR-C variant, verify datasheet)");
  Serial.println("Reading: accel(g), gyro(dps), temp(C)");
  Serial.println("Columns: ms,count,ax,ay,az,gx,gy,gz,tempC");
}

void setup() {
  pinMode(LED_BUILTIN, OUTPUT);
  Serial.begin(115200);

  uint32_t timeout = millis() + 5000;
  while (!Serial && millis() < timeout) {
    digitalWrite(LED_BUILTIN, LOW);
    delay(100);
    digitalWrite(LED_BUILTIN, HIGH);
    delay(100);
  }

  printChipInfo();

  Wire.begin();
  if (imu.begin() == 0) {
    imuOk = true;
  } else {
    imuOk = false;
  }
  printImuStatus();
}

void loop() {
  static bool ledOn = false;
  static uint32_t lastBlinkMs = 0;
  static uint32_t lastStatusMs = 0;
  uint32_t now = millis();

  if (windowStartMs == 0) windowStartMs = now;

  if (now - lastBlinkMs >= 500) {
    lastBlinkMs = now;
    ledOn = !ledOn;
    digitalWrite(LED_BUILTIN, ledOn ? LOW : HIGH); // active-low LED
  }

  if (!imuOk) {
    delay(100);
    return;
  }

  // Sample at ~20 Hz for readable serial bring-up; Phase 0 will benchmark higher ODR.
  if (now - lastSampleMs < 50) return;
  lastSampleMs = now;
  sampleCount++;
  windowSampleCount++;

  float ax = imu.readFloatAccelX();
  float ay = imu.readFloatAccelY();
  float az = imu.readFloatAccelZ();
  float gx = imu.readFloatGyroX();
  float gy = imu.readFloatGyroY();
  float gz = imu.readFloatGyroZ();
  float tempC = imu.readTempC();

  if (fabs(ax) > maxAbsAx) maxAbsAx = fabs(ax);
  if (fabs(ay) > maxAbsAy) maxAbsAy = fabs(ay);
  if (fabs(az) > maxAbsAz) maxAbsAz = fabs(az);
  if (fabs(gx) > maxAbsGx) maxAbsGx = fabs(gx);
  if (fabs(gy) > maxAbsGy) maxAbsGy = fabs(gy);
  if (fabs(gz) > maxAbsGz) maxAbsGz = fabs(gz);

  if (fabs(ax) >= ASSUMED_ACCEL_FS_G || fabs(ay) >= ASSUMED_ACCEL_FS_G || fabs(az) >= ASSUMED_ACCEL_FS_G) accelSatCount++;
  if (fabs(gx) >= ASSUMED_GYRO_FS_DPS || fabs(gy) >= ASSUMED_GYRO_FS_DPS || fabs(gz) >= ASSUMED_GYRO_FS_DPS) gyroSatCount++;

  Serial.print(now);
  Serial.print(',');
  Serial.print(sampleCount);
  Serial.print(',');
  Serial.print(ax, 4); Serial.print(',');
  Serial.print(ay, 4); Serial.print(',');
  Serial.print(az, 4); Serial.print(',');
  Serial.print(gx, 2); Serial.print(',');
  Serial.print(gy, 2); Serial.print(',');
  Serial.print(gz, 2); Serial.print(',');
  Serial.println(tempC, 2);

  if (now - lastStatusMs >= 5000) {
    uint32_t elapsed = now - windowStartMs;
    float hz = elapsed > 0 ? (windowSampleCount * 1000.0f / elapsed) : 0.0f;
    uint8_t whoAmI = 0;
    imu.readRegister(&whoAmI, LSM6DS3_ACC_GYRO_WHO_AM_I_REG);
    Serial.print("STATUS,ms="); Serial.print(now);
    Serial.print(",whoami=0x"); Serial.print(whoAmI, HEX);
    Serial.print(",samples="); Serial.print(sampleCount);
    Serial.print(",window_hz="); Serial.print(hz, 2);
    Serial.print(",maxAbsA="); Serial.print(maxAbsAx, 3); Serial.print('|'); Serial.print(maxAbsAy, 3); Serial.print('|'); Serial.print(maxAbsAz, 3);
    Serial.print(",maxAbsG="); Serial.print(maxAbsGx, 2); Serial.print('|'); Serial.print(maxAbsGy, 2); Serial.print('|'); Serial.print(maxAbsGz, 2);
    Serial.print(",satA="); Serial.print(accelSatCount);
    Serial.print(",satG="); Serial.print(gyroSatCount);
    Serial.print(",fsA="); Serial.print(ASSUMED_ACCEL_FS_G, 0);
    Serial.print("g?,fsG="); Serial.print(ASSUMED_GYRO_FS_DPS, 0);
    Serial.println("dps?");
    lastStatusMs = now;
  }
}
