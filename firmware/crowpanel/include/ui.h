#pragma once
// Guidy 화면 (LVGL 9, 컨셉: docs/나침반.pdf 레트로 픽셀 아트)
// 화면(시작·선택·친구·안내·도착·나침반 준비·관리자 메뉴·보정)을 한 번 만들어 두고 보이기/숨기기만 함. 화면 상태 결정은 guidy::ScreenFlow(main.cpp).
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

// [켤 때마다] 나침반 준비: 정확도 0~3
void setWarmup(uint8_t accuracy);

// 관리자 메뉴 한 항목. tag 가 빈 문자열이면 숨김
struct MenuItem {
  const char *name;  // 48px 고정 문구
  const char *desc;
  const char *tag;   // 예: "최초 1회 · 완료"
  bool tagOk;        // 초록(완료) / 빨강(필요)
};
void setAdminMenu(const MenuItem &m, size_t index, size_t count);

// 보정 화면
struct CalView {
  const char *title;  // 48px 고정 문구
  const char *tag;    // "최초 1회" 등
  const char *guide;  // 안내 문구 (줄바꿈 가능)
  const char *value;  // 큰 글자 (48px: 숫자·영문·기호만)
  const char *unit;   // 값 아래 설명
  int progress;       // 0~100, -1 = 막대 숨김
  const char *item;   // 링으로 고르는 항목
  const char *note;   // 항목 상태 (빈 문자열이면 숨김)
  bool noteOk;
  size_t count;       // 항목 수 (2 이상이면 ◀ ▶ 표시)
};
void setCal(const CalView &v);

// 애니메이션 (시작 화면 점, 도착 화면 반짝이, 알림 시간)
void tick(uint32_t now);

}  // namespace ui
