#pragma once
// Guidy 화면 (LVGL 9, 컨셉: docs/나침반.pdf 레트로 픽셀 아트)
// 화면 4종 + 친구 목록을 한 번 만들어 두고 보이기/숨기기만 함. 화면 상태 결정은 guidy::ScreenFlow(main.cpp).
#include <stddef.h>
#include <stdint.h>

#include "guidy_flow.h"

namespace ui {

void create();
void showScreen(guidy::Screen s);

// 위쪽 상태줄: 배터리 + 가장 중요한 알림 한 가지
struct Status {
  bool linkUp;
  bool versionMismatch;
  uint8_t gpsFix;          // 0 없음, 1/2 있음, 3 가상 GPS
  uint8_t compassAccuracy;
  bool admin;
  uint8_t batteryPct;      // 255 = 모름
};
void setStatus(const Status &s);
// 잠깐 띄우는 알림 (예: 관리자 "여기 저장됨"). ms 뒤 사라짐
void showToast(const char *text, uint32_t ms);
// 개발용 디버그 줄 (빈 문자열이면 숨김)
void setDebug(const char *text);

// 선택 화면 (목적지 / 친구 찾기)
void setSelect(const char *name, uint8_t icon, size_t index, size_t count);
// 친구 목록 화면
void setFriends(const char *name, uint8_t icon, size_t index, size_t count);
// 안내 화면. distanceM 65535 = 모름(GPS 없음). stale = 일행 신호 끊김
void setGuide(const char *name, int16_t angleDeci, uint16_t distanceM, bool hasFix, bool stale);
// 도착 화면
void setArrived(const char *name, uint8_t icon);

// 애니메이션 (시작 화면 점, 도착 화면 반짝이, 알림 시간)
void tick(uint32_t now);

}  // namespace ui
