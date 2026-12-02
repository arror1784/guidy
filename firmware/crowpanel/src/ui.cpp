#include "ui.h"

#include <lvgl.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

namespace ui {

namespace {

constexpr int kCenter = 240;
// 화살표: 화면 가장자리 링 위를 도는 갈매기(>) 모양 + 중심 쪽 꼬리
constexpr int kTipR = 222;   // 끝점 반지름
constexpr int kBaseR = 168;  // 날개 반지름
constexpr int kTailR = 120;  // 꼬리 시작 반지름
constexpr float kWingDeg = 14.0f;

const lv_color_t kAccent = lv_color_hex(0xFFB000);
const lv_color_t kArrived = lv_color_hex(0x2BD96B);
const lv_color_t kDim = lv_color_hex(0x5A5F66);
const lv_color_t kText = lv_color_hex(0xF2F2F2);

lv_obj_t *ring;
lv_obj_t *head;
lv_obj_t *tail;
lv_obj_t *nameLabel;
lv_obj_t *distLabel;
lv_obj_t *unitLabel;
lv_obj_t *statusLabel;
lv_obj_t *noticeLabel;
lv_obj_t *modeLabel;
lv_obj_t *debugLabel;

lv_point_precise_t headPts[3];
lv_point_precise_t tailPts[2];

// 점들을 물체 안쪽 좌표로 옮기고, 물체를 그 위치에 놓음 → 바뀐 부분만 다시 그림
void placeLine(lv_obj_t *line, lv_point_precise_t *pts, size_t n, int pad) {
  lv_value_precise_t minX = pts[0].x, minY = pts[0].y;
  for (size_t i = 1; i < n; i++) {
    if (pts[i].x < minX) minX = pts[i].x;
    if (pts[i].y < minY) minY = pts[i].y;
  }
  for (size_t i = 0; i < n; i++) {
    pts[i].x = pts[i].x - minX + pad;
    pts[i].y = pts[i].y - minY + pad;
  }
  lv_obj_set_pos(line, static_cast<int32_t>(minX) - pad, static_cast<int32_t>(minY) - pad);
  lv_line_set_points(line, pts, n);
}

int16_t lastAngle = INT16_MIN;
bool arrivedState = false;

lv_point_precise_t polar(float deg, int r) {
  // 화면 좌표: 위쪽이 0°, 시계방향
  float rad = deg * static_cast<float>(M_PI) / 180.0f;
  lv_point_precise_t p;
  p.x = static_cast<lv_value_precise_t>(kCenter + r * sinf(rad));
  p.y = static_cast<lv_value_precise_t>(kCenter - r * cosf(rad));
  return p;
}

lv_obj_t *makeLine(int width) {
  // 크기는 점 위치에 맞춰 자동(LV_SIZE_CONTENT). 화면 전체 크기로 두면 바뀔 때마다 화면 전체를 다시 그림.
  lv_obj_t *l = lv_line_create(lv_screen_active());
  lv_obj_set_style_line_width(l, width, 0);
  lv_obj_set_style_line_rounded(l, true, 0);
  lv_obj_set_style_line_color(l, kAccent, 0);
  return l;
}

lv_obj_t *makeLabel(const lv_font_t *font, lv_color_t color, int yOfs) {
  lv_obj_t *l = lv_label_create(lv_screen_active());
  lv_obj_set_style_text_font(l, font, 0);
  lv_obj_set_style_text_color(l, color, 0);
  lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_align(l, LV_ALIGN_CENTER, 0, yOfs);
  return l;
}

void applyColor() {
  lv_color_t c = arrivedState ? kArrived : kAccent;
  lv_obj_set_style_line_color(head, c, 0);
  lv_obj_set_style_line_color(tail, c, 0);
  lv_obj_set_style_arc_color(ring, c, LV_PART_MAIN);
}

}  // namespace

void create() {
  lv_obj_t *scr = lv_screen_active();
  lv_obj_set_style_bg_color(scr, lv_color_black(), 0);
  lv_obj_clear_flag(scr, LV_OBJ_FLAG_SCROLLABLE);

  ring = lv_arc_create(scr);
  lv_obj_set_size(ring, 470, 470);
  lv_obj_center(ring);
  lv_arc_set_bg_angles(ring, 0, 360);
  lv_obj_remove_style(ring, nullptr, LV_PART_KNOB);
  lv_obj_remove_style(ring, nullptr, LV_PART_INDICATOR);
  lv_obj_clear_flag(ring, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_style_arc_width(ring, 3, LV_PART_MAIN);
  lv_obj_set_style_arc_opa(ring, LV_OPA_40, LV_PART_MAIN);

  tail = makeLine(10);
  head = makeLine(16);

  nameLabel = makeLabel(&lv_font_montserrat_26, kText, -62);
  distLabel = makeLabel(&lv_font_montserrat_48, kText, 0);
  unitLabel = makeLabel(&lv_font_montserrat_20, kDim, 42);
  statusLabel = makeLabel(&lv_font_montserrat_16, kDim, 96);
  noticeLabel = makeLabel(&lv_font_montserrat_18, lv_color_hex(0xFF5A5A), -110);
  modeLabel = makeLabel(&lv_font_montserrat_16, kDim, -150);
  debugLabel = makeLabel(&lv_font_montserrat_18, lv_color_hex(0x5AC8FA), 130);

  lv_label_set_text(nameLabel, "---");
  lv_label_set_text(distLabel, "--");
  lv_label_set_text(unitLabel, "m");
  lv_label_set_text(statusLabel, "");
  lv_label_set_text(noticeLabel, "");
  lv_label_set_text(modeLabel, "");
  lv_label_set_text(debugLabel, "");

  applyColor();
  setArrow(0);
}

void setArrow(int16_t angleDeci) {
  // 1° 미만 변화는 무시 (센서 떨림으로 매 프레임 다시 그리지 않게)
  if (lastAngle != INT16_MIN) {
    int diff = (angleDeci - lastAngle) % 3600;
    if (diff > 1800) diff -= 3600;
    if (diff < -1800) diff += 3600;
    if (diff > -10 && diff < 10) return;
  }
  lastAngle = angleDeci;
  float a = angleDeci / 10.0f;
  headPts[0] = polar(a - kWingDeg, kBaseR);
  headPts[1] = polar(a, kTipR);
  headPts[2] = polar(a + kWingDeg, kBaseR);
  tailPts[0] = polar(a, kTailR);
  tailPts[1] = polar(a, kTipR - 12);
  placeLine(head, headPts, 3, 10);
  placeLine(tail, tailPts, 2, 8);
}

void setDistance(uint16_t meters) {
  if (meters == 0xFFFF) {
    lv_label_set_text(distLabel, "--");
    lv_label_set_text(unitLabel, "m");
  } else if (meters >= 1000) {
    lv_label_set_text_fmt(distLabel, "%u.%u", meters / 1000, (meters % 1000) / 100);
    lv_label_set_text(unitLabel, "km");
  } else {
    lv_label_set_text_fmt(distLabel, "%u", meters);
    lv_label_set_text(unitLabel, "m");
  }
}

void setName(const char *name) { lv_label_set_text(nameLabel, name); }

void setArrived(bool arrived) {
  if (arrived == arrivedState) return;
  arrivedState = arrived;
  applyColor();
  if (arrived) lv_label_set_text(unitLabel, "ARRIVED");
}

void setStatus(uint8_t batteryPct, uint8_t gpsFix, uint8_t sats, uint8_t compassAcc) {
  static const char *kFix[] = {"NO FIX", "2D", "3D", "SIM"};
  if (gpsFix == 3)
    lv_label_set_text_fmt(statusLabel, "BAT %u%%   GPS SIM   CAL %u/3", batteryPct, compassAcc);
  else
    lv_label_set_text_fmt(statusLabel, "BAT %u%%   GPS %s (%u)   CAL %u/3", batteryPct, kFix[gpsFix > 2 ? 0 : gpsFix],
                          sats, compassAcc);
}

void setMode(uint8_t mode) {
  static uint8_t last = 0xFF;
  if (mode == last) return;
  last = mode;
  lv_label_set_text(modeLabel, mode == 2 ? "FRIEND" : mode == 1 ? "DESTINATION" : "");
}

void setDebug(const char *text) {
  if (strcmp(lv_label_get_text(debugLabel), text) == 0) return;
  lv_label_set_text(debugLabel, text);
}

void setNotice(const char *text) {
  // 같은 문구면 다시 그리지 않음 (15Hz 로 불려도 화면 갱신 없음)
  if (strcmp(lv_label_get_text(noticeLabel), text) == 0) return;
  lv_label_set_text(noticeLabel, text);
}

}  // namespace ui
