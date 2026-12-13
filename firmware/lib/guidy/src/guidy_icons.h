#pragma once
// 목적지 아이콘 키. 목적지 목록(JSON/배열)의 문자열 키 <-> 화면에서 그릴 그림 번호
#include <stdint.h>
#include <string.h>

namespace guidy {

enum Icon : uint8_t {
  ICON_PIN = 0,  // 기본값 (모르는 키)
  ICON_COASTER,
  ICON_FLUME,
  ICON_VIKING,
  ICON_DROP,
  ICON_FERRIS,
  ICON_CAROUSEL,
  ICON_CASTLE,
  ICON_BALLOON,
  ICON_FRIEND,
  ICON_GEAR,  // 학교 시연용 (2026-12-13): 공대
  ICON_BOOK,  // 교양동
  ICON_BALL,  // 운동장
  ICON_COUNT,
};

constexpr const char *kIconKeys[ICON_COUNT] = {
    "pin", "coaster", "flume", "viking", "drop", "ferris", "carousel", "castle", "balloon", "friend", "gear", "book", "ball",
};

inline Icon iconFromKey(const char *key) {
  if (!key) return ICON_PIN;
  for (uint8_t i = 0; i < ICON_COUNT; i++)
    if (strcmp(key, kIconKeys[i]) == 0) return static_cast<Icon>(i);
  return ICON_PIN;
}

inline const char *iconKey(uint8_t icon) { return icon < ICON_COUNT ? kIconKeys[icon] : kIconKeys[ICON_PIN]; }

// 화면에 그릴 때 범위 밖 번호도 안전하게
inline Icon iconOrPin(uint8_t icon) { return icon < ICON_COUNT ? static_cast<Icon>(icon) : ICON_PIN; }

}  // namespace guidy
