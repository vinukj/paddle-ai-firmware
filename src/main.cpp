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

// Phase 0 readback (verify against datasheet/library config).
static uint8_t ctrl1Xl = 0;
static uint8_t ctrl2G = 0;
static bool configReadOk = false;

// Saturation thresholds: prefer readback-derived FS; fall back to conservative defaults.
static float accelSatThresholdG = 2.0f;      // fallback until readback
static float gyroSatThresholdDps = 245.0f;   // fallback until readback

static float accelFsGFromReg(uint8_t reg) {
  switch ((reg >> 2) & 0x03) {
    case 0x0: return 2.0f;
    case 0x1: return 16.0f;
    case 0x2: return 4.0f;
    case 0x3: return 8.0f;
    default: return 2.0f;
  }
}

static float gyroFsDpsFromReg(uint8_t reg) {
  switch ((reg >> 2) & 0x03) {
    case 0x0: return 245.0f;
    case 0x1: return 500.0f;
    case 0x2: return 1000.0f;
    case 0x3: return 2000.0f;
    default: return 245.0f;
  }
}

static const char *decodeAccelOdr(uint8_t reg) {
  switch ((reg >> 4) & 0x0F) {
    case 0x0: return "power-down";
    case 0x1: return "12.5Hz?";
    case 0x2: return "26Hz?";
    case 0x3: return "52Hz";
    case 0x4: return "104Hz";
    case 0x5: return "208Hz";
    case 0x6: return "416Hz";
    case 0x7: return "833Hz";
    case 0x8: return "1.66kHz";
    case 0x9: return "3.33kHz";
    case 0xA: return "6.66kHz";
    default: return "unknown";
  }
}

static const char *decodeAccelFs(uint8_t reg) {
  switch ((reg >> 2) & 0x03) {
    case 0x0: return "2g";
    case 0x1: return "16g";
    case 0x2: return "4g";
    case 0x3: return "8g";
    default: return "unknown";
  }
}

static const char *decodeGyroOdr(uint8_t reg) {
  switch ((reg >> 4) & 0x0F) {
    case 0x0: return "power-down";
    case 0x1: return "12.5Hz?";
    case 0x2: return "26Hz?";
    case 0x3: return "52Hz";
    case 0x4: return "104Hz";
    case 0x5: return "208Hz";
    case 0x6: return "416Hz";
    case 0x7: return "833Hz";
    case 0x8: return "1.66kHz";
    default: return "unknown";
  }
}

static const char *decodeGyroFs(uint8_t reg) {
  switch ((reg >> 2) & 0x03) {
    case 0x0: return "245dps";
    case 0x1: return "500dps";
    case 0x2: return "1000dps";
    case 0x3: return "2000dps";
    default: return "unknown";
  }
}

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
  Serial.print("CTRL1_XL=0x"); Serial.print(ctrl1Xl, HEX);
  Serial.print(" accel_odr="); Serial.print(decodeAccelOdr(ctrl1Xl));
  Serial.print(" accel_fs="); Serial.print(decodeAccelFs(ctrl1Xl));
  Serial.print(" configReadOk="); Serial.println(configReadOk ? "yes" : "no");
  Serial.print("CTRL2_G=0x"); Serial.print(ctrl2G, HEX);
  Serial.print(" gyro_odr="); Serial.print(decodeGyroOdr(ctrl2G));
  Serial.print(" gyro_fs="); Serial.println(decodeGyroFs(ctrl2G));
  Serial.println("NOTE: ODR/FS decode is best-effort; verify against LSM6DS3 datasheet and library config.");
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
    uint16_t r1 = imu.readRegister(&ctrl1Xl, LSM6DS3_ACC_GYRO_CTRL1_XL);
    uint16_t r2 = imu.readRegister(&ctrl2G, LSM6DS3_ACC_GYRO_CTRL2_G);
    configReadOk = (r1 == 0 && r2 == 0);
    if (configReadOk) {
      accelSatThresholdG = accelFsGFromReg(ctrl1Xl);
      gyroSatThresholdDps = gyroFsDpsFromReg(ctrl2G);
    }
  } else {
    imuOk = false;
    configReadOk = false;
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

  if (fabs(ax) >= accelSatThresholdG || fabs(ay) >= accelSatThresholdG || fabs(az) >= accelSatThresholdG) accelSatCount++;
  if (fabs(gx) >= gyroSatThresholdDps || fabs(gy) >= gyroSatThresholdDps || fabs(gz) >= gyroSatThresholdDps) gyroSatCount++;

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
    Serial.print(",satThrA="); Serial.print(accelSatThresholdG, 0);
    Serial.print("g,satThrG="); Serial.print(gyroSatThresholdDps, 0);
    Serial.print("dps,ctrl1xl=0x"); Serial.print(ctrl1Xl, HEX);
    Serial.print(",ctrl2g=0x"); Serial.print(ctrl2G, HEX);
    Serial.print(",accel_cfg="); Serial.print(decodeAccelOdr(ctrl1Xl)); Serial.print('/'); Serial.print(decodeAccelFs(ctrl1Xl));
    Serial.print(",gyro_cfg="); Serial.print(decodeGyroOdr(ctrl2G)); Serial.print('/'); Serial.println(decodeGyroFs(ctrl2G));
    lastStatusMs = now;
  }
}
