#include <SparkFun_BNO08x_Arduino_Library.h>
#include <sh2.h>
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
bool saveCalibration() { return true; }

#else
// ---------- 실제 BNO085 ----------

static BNO08x bno;
static bool started = false;
static uint32_t lastEventAt = 0;
static float rawHeading = 0;
static uint8_t acc = 0;
static float offset = DEFAULT_HEADING_OFFSET_DEG;

static bool enableReports() {
  // SparkFun 라이브러리 버그 우회: 센서 값 저장 포인터가 getSensorEvent() 에서야 정해지는데,
  // setCalibrationConfig() 도중 도착한 센서 보고를 처리하면서 그 포인터(NULL)에 씀 → 재부팅 반복 (실물 2026-12-12).
  // 한 번 불러서 포인터를 먼저 잡아 둠 (읽을 보고가 없으면 아무 일도 안 함)
  bno.getSensorEvent();
  // 가속도·자이로·자력계 자동 보정을 켜 둠 (켤 때마다 센서가 계속 보정을 다듬음)
  if (!bno.setCalibrationConfig(SH2_CAL_ACCEL | SH2_CAL_GYRO | SH2_CAL_MAG))
    Serial.println("[imu] !! calibration config failed");
  // Rotation Vector = 가속도+자이로+자력계 융합, yaw 가 자북 기준
  return bno.enableRotationVector(20);  // 50Hz
}

static uint32_t lastRecoverAt = 0;
static uint32_t recoverCount = 0;

// BNO085 INT 선(GPIO4)을 연결했으면 1: INT 가 LOW 일 때만 읽음
#ifndef GUIDY_IMU_USE_INT
#define GUIDY_IMU_USE_INT 0  // 2026-12-12: INT 선을 연결하면 센서가 I2C 에서 사라짐 (핀 위치 확인 중) → 끔
#endif

#ifndef GUIDY_IMU_I2C_HZ
// 2026-12-02 에 100kHz 로 초기화가 실패했던 건 RST 처리 문제와 겹쳤던 때. 2026-12-12: 400kHz 에서 가만히 둬도
// 약 45초 뒤 I2C 읽기 오류(ESP_ERR_INVALID_STATE)가 쏟아지고 센서가 버스에서 사라짐 → 100kHz 로 시험
#define GUIDY_IMU_I2C_HZ 100000
#endif

static bool shtpOpen = false;  // 라이브러리 내부 연결이 열려 있는지

// I2C 시작 + 센서 연결
static bool connect(bool verbose) {
  Wire.end();
  Wire.begin(PIN_IMU_SDA, PIN_IMU_SCL);
  Wire.setClock(GUIDY_IMU_I2C_HZ);
#if GUIDY_IMU_USE_INT
  pinMode(PIN_IMU_INT, INPUT_PULLUP);
#endif
  // 하드웨어 리셋은 직접 함. 라이브러리에 RST 핀을 넘기면 리셋 후 10ms 만에 통신을 시도해서
  // 센서가 부팅을 못 끝낸 상태라 초기화가 항상 실패함 (실물 확인 2026-12-02: RST 를 제대로 연결하자 두 센서 모두 실패)
  // RST 는 LOW 로 짧게 당겼다가 '놓음'(입력으로 전환, 센서 보드의 풀업이 올림). HIGH 로 계속 붙잡고 있으면
  // 센서가 I2C 에 아예 대답하지 않음 (실물 2026-12-12, GPIO33: 놓아 두면 0x4B 응답, HIGH 출력이면 0개)
  if (PIN_IMU_RST >= 0) {
    pinMode(PIN_IMU_RST, OUTPUT);
    digitalWrite(PIN_IMU_RST, LOW);
    delay(10);
    pinMode(PIN_IMU_RST, INPUT);
    delay(300);  // BNO085 부팅 대기
  }
  for (uint8_t addr : {BNO_ADDR_PRIMARY, BNO_ADDR_SECONDARY}) {
    Wire.beginTransmission(addr);
    if (Wire.endTransmission() != 0) continue;  // 이 주소에 센서 없음
    // SparkFun 라이브러리 버그 우회: 내부 연결(SHTP)은 하나뿐인데 begin() 이 실패하거나 다시 불려도 닫지 않음
    // → 한 번 연 뒤로는 다시 연결이 영원히 실패함 (실물 2026-12-12: 굳은 뒤·켤 때 첫 시도 실패 뒤 계속 not found).
    // 이전에 열었으면 먼저 닫음 (센서가 대답하는 주소에 begin() 을 부르면 반드시 열림)
    if (shtpOpen) sh2_close();
    shtpOpen = true;
    // INT 핀을 라이브러리에 넘기면 읽을 때마다 INT 를 최대 500ms 기다리며 루프를 막음 → -1 로 폴링.
    if (bno.begin(addr, Wire, -1, -1)) {
      if (verbose) Serial.printf("[imu] BNO085 found at 0x%02X\n", addr);
      bool ok = enableReports();
      if (!ok) Serial.println("[imu] !! rotation vector enable failed");
      lastEventAt = millis();
      return ok;
    }
  }
  if (verbose) Serial.println("[imu] !! BNO085 not found (SDA=47 SCL=48 배선·납땜 확인)");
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
#if GUIDY_IMU_USE_INT
  // 센서가 보낼 데이터가 있을 때(INT LOW)만 읽음. 데이터가 없을 때 계속 읽으면 센서가 I2C 를 붙잡고(클럭 스트레칭)
  // ESP32 쪽 I2C 와 어긋나 센서가 굳는 사례가 많음
  if (digitalRead(PIN_IMU_INT) == HIGH) return false;
#endif
  // 한 번에 읽는 이벤트 수를 제한해서 루프가 오래 머물지 않게 함
  for (int i = 0; i < 4 && bno.getSensorEvent(); i++) {
    if (bno.getSensorEventID() != SENSOR_REPORTID_ROTATION_VECTOR) continue;
    // yaw 는 반시계 + (라디안). 나침반 heading 은 시계 + 이므로 부호를 뒤집음.
    float yawDeg = bno.getYaw() * 180.0f / static_cast<float>(M_PI);
    rawHeading = static_cast<float>(guidy::wrap360(-yawDeg));
    acc = bno.getQuatAccuracy();
    lastEventAt = millis();
    fresh = true;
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
bool saveCalibration() { return ok() && bno.saveCalibration(); }

#endif

}  // namespace imu
