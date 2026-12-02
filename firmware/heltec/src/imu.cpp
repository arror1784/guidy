#include <SparkFun_BNO08x_Arduino_Library.h>
#include <Wire.h>

#include "config.h"
#include "guidy_nav.h"
#include "pins.h"
#include "sensors.h"

namespace imu {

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

bool begin() {
  Wire.begin(PIN_IMU_SDA, PIN_IMU_SCL);
  Wire.setClock(400000);
  for (uint8_t addr : {BNO_ADDR_PRIMARY, BNO_ADDR_SECONDARY}) {
    // INT 핀을 라이브러리에 넘기면 읽을 때마다 INT 를 최대 500ms 기다리며 루프를 막음 → -1 로 폴링.
    // (INT 선은 배선해 둬도 무방, 쓰지 않을 뿐)
    if (bno.begin(addr, Wire, -1, PIN_IMU_RST)) {
      Serial.printf("[imu] BNO085 found at 0x%02X\n", addr);
      started = enableReports();
      if (!started) Serial.println("[imu] !! rotation vector enable failed");
      return started;
    }
  }
  Serial.println("[imu] !! BNO085 not found (SDA=47 SCL=48 INT=4 배선 확인)");
  return false;
}

bool poll() {
  if (!started) return false;
  bool fresh = false;
  if (bno.wasReset()) {
    Serial.println("[imu] sensor reset, re-enabling reports");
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

}  // namespace imu
