#include <SparkFun_BNO08x_Arduino_Library.h>
#include <Wire.h>

#include "config.h"
#include "guidy_nav.h"
#include "pins.h"
#include "sensors.h"

#ifndef GUIDY_VIRTUAL_IMU
#define GUIDY_VIRTUAL_IMU 0
#endif
#if GUIDY_VIRTUAL_IMU && !GUIDY_DEBUG_OLED
#error "가상 IMU 는 개발용(dev) 빌드에서만 쓸 수 있음"
#endif

namespace imu {

#if GUIDY_VIRTUAL_IMU
// ---------- 가상 IMU: 센서가 연결·보정 완료된 것처럼 동작 ----------
static float virtualHeading = 0;  // 자북 기준이 아니라 "장착 보정 전 raw" 자리에 들어감
static float offset = 0;
static uint32_t lastSampleAt = 0;

bool begin() {
  virtualHeading = static_cast<float>(guidy::wrap360(-DECLINATION_DEG));  // 시작은 진북 0°
  Serial.println("[imu] VIRTUAL IMU (실제 BNO085 사용 안 함, 'h<각도>' 로 방향 지정)");
  return true;
}
bool poll() {
  // 실제 센서처럼 50Hz 로 새 샘플을 냄
  if (millis() - lastSampleAt < 20) return false;
  lastSampleAt = millis();
  return true;
}
bool ok() { return true; }
float rawHeadingDeg() { return virtualHeading; }
float magneticHeadingDeg() { return static_cast<float>(guidy::wrap360(virtualHeading + offset)); }
uint8_t accuracy() { return 3; }
void setMountOffset(float deg) { offset = static_cast<float>(guidy::wrap180(deg)); }
float mountOffset() { return offset; }
uint32_t recoveries() { return 0; }
bool isVirtual() { return true; }
void setVirtualHeading(float deg) { virtualHeading = static_cast<float>(guidy::wrap360(deg)); }

#else
// ---------- 실제 BNO085 ----------

static BNO08x bno;
static bool started = false;
static uint32_t lastEventAt = 0;
static float rawHeading = 0;
static uint8_t acc = 0;
static float offset = DEFAULT_HEADING_OFFSET_DEG;
static bool calibrationSaved = false;

static bool enableReports() {
  // Rotation Vector = 가속도+자이로+자력계 융합, yaw 가 자북 기준
  return bno.enableRotationVector(20);  // 50Hz
}

static uint32_t lastRecoverAt = 0;
static uint32_t recoverCount = 0;

#ifndef GUIDY_IMU_I2C_HZ
#define GUIDY_IMU_I2C_HZ 400000  // 100kHz 로 낮췄더니 센서 초기화가 계속 실패함 (실물 2026-12-02) → 400kHz
#endif

// I2C 시작 + 센서 연결
static bool connect(bool verbose) {
  Wire.end();
  Wire.begin(PIN_IMU_SDA, PIN_IMU_SCL);
  Wire.setClock(GUIDY_IMU_I2C_HZ);
  // 하드웨어 리셋은 직접 함. 라이브러리에 RST 핀을 넘기면 리셋 후 10ms 만에 통신을 시도해서
  // 센서가 부팅을 못 끝낸 상태라 초기화가 항상 실패함 (실물 확인 2026-12-02: RST 를 제대로 연결하자 두 센서 모두 실패)
  if (PIN_IMU_RST >= 0) {
    pinMode(PIN_IMU_RST, OUTPUT);
    digitalWrite(PIN_IMU_RST, LOW);
    delay(10);
    digitalWrite(PIN_IMU_RST, HIGH);
    delay(300);  // BNO085 부팅 대기
  }
  for (uint8_t addr : {BNO_ADDR_PRIMARY, BNO_ADDR_SECONDARY}) {
    // INT 핀을 라이브러리에 넘기면 읽을 때마다 INT 를 최대 500ms 기다리며 루프를 막음 → -1 로 폴링.
    if (bno.begin(addr, Wire, -1, -1)) {
      if (verbose) Serial.printf("[imu] BNO085 found at 0x%02X\n", addr);
      bool ok = enableReports();
      if (!ok) Serial.println("[imu] !! rotation vector enable failed");
      lastEventAt = millis();
      return ok;
    }
  }
  if (verbose) Serial.println("[imu] !! BNO085 not found (SDA=47 SCL=48 RST=6 배선·납땜 확인)");
  return false;
}

bool begin() {
  started = connect(true);
  lastRecoverAt = millis();
  return started;
}

// 센서가 1초 넘게 조용하면 리셋 후 다시 연결 (처음부터 못 찾았으면 5초마다 다시 찾음)
static void recoverIfNeeded() {
  uint32_t now = millis();
  bool stalled = started && now - lastEventAt > 1000;
  bool missing = !started;
  uint32_t gap = missing ? 5000 : 2000;
  if (!(stalled || missing) || now - lastRecoverAt < gap) return;
  lastRecoverAt = now;
  recoverCount++;
  Serial.printf("[imu] %s t=%lu (last event t=%lu) -> reset & reconnect (#%lu)\n", stalled ? "stalled" : "not found",
                static_cast<unsigned long>(now), static_cast<unsigned long>(lastEventAt),
                static_cast<unsigned long>(recoverCount));
  started = connect(missing ? false : true);
  if (started) Serial.println("[imu] reconnected");
}

uint32_t recoveries() { return recoverCount; }

bool poll() {
  recoverIfNeeded();
  // 멈춘 동안에는 읽지 않음 (실패한 I2C 읽기마다 에러 로그가 쏟아지는 것 방지)
  if (!started || millis() - lastEventAt > 1000) return false;
  bool fresh = false;
  if (bno.wasReset()) {
    Serial.printf("[imu] sensor reset t=%lu, re-enabling reports\n", millis());
    enableReports();
  }
  // 한 번에 읽는 이벤트 수를 제한해서 루프가 오래 머물지 않게 함
  for (int i = 0; i < 4 && bno.getSensorEvent(); i++) {
    if (bno.getSensorEventID() != SENSOR_REPORTID_ROTATION_VECTOR) continue;
    // yaw 는 반시계 + (라디안). 나침반 heading 은 시계 + 이므로 부호를 뒤집음.
    float yawDeg = bno.getYaw() * 180.0f / static_cast<float>(M_PI);
    rawHeading = static_cast<float>(guidy::wrap360(-yawDeg));
    acc = bno.getQuatAccuracy();
    lastEventAt = millis();
    fresh = true;
    if (acc >= 3 && !calibrationSaved) {
      // 보정이 충분히 되면 BNO085 내부 플래시에 한 번 저장 → 다음 부팅 때 빨리 안정됨
      calibrationSaved = bno.saveCalibration();
      if (calibrationSaved) Serial.println("[imu] calibration saved to sensor");
    }
  }
  return fresh;
}

bool ok() { return started && millis() - lastEventAt < 500; }
float rawHeadingDeg() { return rawHeading; }
float magneticHeadingDeg() { return static_cast<float>(guidy::wrap360(rawHeading + offset)); }
uint8_t accuracy() { return ok() ? acc : 0; }
void setMountOffset(float deg) { offset = static_cast<float>(guidy::wrap180(deg)); }
float mountOffset() { return offset; }

bool isVirtual() { return false; }
void setVirtualHeading(float) {}

#endif

}  // namespace imu
