#pragma once
// 목적지 목록. 좌표는 현장에서 "그 자리에 서서 버튼 길게 누르기"로 저장 (NVS 에 남음).
// 미리 알고 있는 좌표가 있으면 destinations.cpp 의 기본값에 넣어도 됨.
#include <stddef.h>
#include <stdint.h>

namespace dest {

struct Destination {
  uint8_t id;
  const char *name;  // CrowPanel 폰트가 영문만 지원하므로 영문으로
  uint8_t beaconId;  // 0 = 비콘 없음
  bool hasCoord;
  double lat;
  double lon;
};

void begin();  // NVS 에서 저장된 좌표 불러오기
size_t count();
Destination &at(size_t i);
bool saveCoord(size_t i, double lat, double lon);
void clearCoords();
void print();

// 나침반 장착 보정값(heading offset)도 같은 NVS 공간에 저장
bool loadHeadingOffset(float &deg);
void saveHeadingOffset(float deg);

// 비콘 도착 기준 RSSI 도 저장 (시리얼 'ta' / 't-60')
bool loadBeaconThreshold(int &dbm);
void saveBeaconThreshold(int dbm);

// 가상 GPS 사용 여부
bool loadSimGps();
void saveSimGps(bool on);

}  // namespace dest
