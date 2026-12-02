#pragma once
// 나침반 화면 (LVGL 9). Heltec 이 보낸 값을 그리기만 함.
#include <stdint.h>

namespace ui {

void create();

// 화살표 각도 (0 = 기기 정면, 시계방향, 단위 0.1°)
void setArrow(int16_t angleDeci);
// 거리 (m). 65535 = 모름
void setDistance(uint16_t meters);
void setName(const char *name);
void setArrived(bool arrived);
// 하단 상태줄
void setStatus(uint8_t batteryPct, uint8_t gpsFix, uint8_t sats, uint8_t compassAcc);
// 개발용 디버그 줄 (빈 문자열이면 숨김)
void setDebug(const char *text);
// 위쪽 모드 표시 ("DESTINATION" / "FRIEND")
void setMode(uint8_t mode);
// 빨간 안내 문구 (빈 문자열이면 숨김). 연결 끊김, 일행 신호 끊김, GPS 없음, 보정 필요 등
void setNotice(const char *text);

}  // namespace ui
