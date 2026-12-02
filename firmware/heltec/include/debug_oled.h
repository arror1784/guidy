#pragma once
// 개발용 보드 OLED 디버그 화면. GUIDY_DEBUG_OLED=0 (prod 빌드) 이면 아무것도 안 함.
#include <stdint.h>

#ifndef GUIDY_DEBUG_OLED
#define GUIDY_DEBUG_OLED 0
#endif

namespace debugoled {

struct Info {
  uint8_t selfId;
  const char *mode;       // "DEST" / "FRIEND"
  const char *target;     // 목적지/일행 이름
  bool gpsSim;
  bool gpsFix;
  uint8_t sats;
  uint32_t gpsBytes;
  uint32_t gpsInView;
  bool imuOk;
  bool imuVirtual;
  uint8_t imuAcc;
  float headingDeg;
  bool loraOk;
  bool loraTx;
  uint8_t peers;
  int16_t lastPeerRssi;   // 0 = 아직 없음
  int beaconRssi;         // 선택한 목적지 비콘의 RSSI, 신호 없으면 0
  int beaconThreshold;    // 도착 기준
  bool arrived;
  uint32_t panelFrames;
  uint32_t panelErrors;
  uint8_t batteryPct;
};

void begin();
void update(const Info &info, uint32_t now);  // 내부에서 2Hz 로 제한

}  // namespace debugoled
