#pragma once
// 목적지 목록 (CrowPanel 선택 화면에 보이는 놀이기구)
// - id      : 통신에 쓰는 고정 숫자 (MSG_LIST_ITEM / MSG_SELECT / NAV targetId). 바꾸지 말 것
// - key     : 저장 좌표(NVS) 이름. 목록 순서를 바꿔도 좌표가 따라감 (영문 13자 이하)
// - 좌표는 관리자 모드에서 "그 자리에 서서 버튼 길게" 로 저장
#include <stddef.h>
#include <stdint.h>

#include "guidy_protocol.h"

namespace dest {

constexpr size_t kMaxDestinations = guidy::kMaxListItems;

struct Destination {
  uint8_t id;
  char key[16];
  char name[guidy::kMaxName];  // UTF-8 한글
  uint8_t icon;                // guidy::Icon
  uint8_t beaconId;            // 0 = 비콘 없음
  bool hasCoord;
  double lat;
  double lon;
};

void begin();  // 목록 준비 + NVS 에서 저장된 좌표 불러오기
size_t count();
Destination &at(size_t i);
int indexOfId(uint8_t id);  // 없으면 -1
bool saveCoord(size_t i, double lat, double lon);
void clearCoords();
void print();

// 나침반 장착 보정값(heading offset)도 같은 NVS 공간에 저장
bool loadHeadingOffset(float &deg);
void saveHeadingOffset(float deg);

// 비콘 도착 기준 RSSI: 전체 기본값(시리얼 't-60') + 목적지별 보정값(관리자 '도착 거리' / 시리얼 'ta')
bool loadBeaconThreshold(int &dbm);
void saveBeaconThreshold(int dbm);
bool loadBeaconThreshold(size_t i, int &dbm);
void saveBeaconThreshold(size_t i, int dbm);
void clearBeaconThresholds();

// 나침반 센서 보정을 센서에 저장한 적 있는지 (최초 1회 표시용)
bool loadCompassCalibrated();
void saveCompassCalibrated();

// 가상 GPS 사용 여부
bool loadSimGps();
void saveSimGps(bool on);

}  // namespace dest
