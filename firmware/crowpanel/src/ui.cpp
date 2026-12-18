#include "ui.h"

#include <lvgl.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "guidy_arrow.h"
#include "guidy_icons.h"
#include "pixelart.h"

extern "C" {
#include "gen/sprites.h"
}

LV_FONT_DECLARE(font_ko_24);
LV_FONT_DECLARE(font_ko_48);

namespace ui {

namespace {

// 컨셉 팔레트 (docs/나침반.pdf)
const lv_color_t kNavy = lv_color_hex(0x1E2A4A);
const lv_color_t kBlue = lv_color_hex(0x3E7CC9);
const lv_color_t kCream = lv_color_hex(0xFFF8E7);
const lv_color_t kYellow = lv_color_hex(0xF6C343);
const lv_color_t kRed = lv_color_hex(0xE2483D);
const lv_color_t kTeal = lv_color_hex(0x2BA59B);
const lv_color_t kGreen = lv_color_hex(0x6BBF59);
const lv_color_t kDark = lv_color_hex(0x10162A);

constexpr int kArrowPx = 144;
constexpr int kIconPx = 96;  // 16 x 6
constexpr int kMarkerRadius = 205;
constexpr size_t kMaxItemText = 64;
constexpr size_t kMaxDots = 9;
constexpr int kScreenCount = 8;

lv_obj_t *screens[kScreenCount];  // guidy::Screen 순서

// 공통 (모든 화면 위 레이어)
lv_obj_t *batteryFill, *statusPill, *statusLabel, *debugLabel;
char toastText[48] = "";
uint32_t toastUntil = 0;
Status lastStatus = {true, false, 2, 3, false, 254};  // 254: 첫 setStatus 에서 배터리 갱신되도록

// 시작
lv_obj_t *startDots;

// 선택 / 친구 화면 공통 구성
struct ListView {
  lv_obj_t *name;
  lv_obj_t *icon;
  pixelart::Image iconImg;
  int lastIcon = -1;
  lv_obj_t *dots[kMaxDots];
};
ListView selectView, friendsView;

// 안내
lv_obj_t *guideName, *guideDist, *guideUnit, *arrowObj, *marker;
pixelart::Image arrowImg;
guidy::ArrowFrame arrowFrame(ARROW_FRAMES, 20);
int16_t lastMarkerAngle = INT16_MIN;

// 도착
lv_obj_t *arrivedName, *arrivedIconObj;
pixelart::Image arrivedIcon;
int arrivedLastIcon = -1;
lv_obj_t *sparkles[6];

// 나침반 준비
lv_obj_t *warmSegs[3], *warmText;
int warmLast = -1;

// 관리자 메뉴
lv_obj_t *menuName, *menuDesc, *menuTag;
lv_obj_t *menuDots[kMaxDots];
bool menuTagOk = true;

// 보정
lv_obj_t *calTitle, *calTag, *calGuide, *calValue, *calUnit, *calBar, *calBarFill, *calItem, *calNote;
int calLastProgress = -2;
bool calNoteOk = true;

guidy::Screen current = guidy::SCREEN_START;

lv_obj_t *makeScreen(lv_color_t bg) {
  lv_obj_t *s = lv_obj_create(lv_screen_active());
  lv_obj_remove_style_all(s);
  lv_obj_set_size(s, 480, 480);
  lv_obj_set_style_bg_color(s, bg, 0);
  lv_obj_set_style_bg_opa(s, LV_OPA_COVER, 0);
  lv_obj_clear_flag(s, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_flag(s, LV_OBJ_FLAG_HIDDEN);
  return s;
}

lv_obj_t *makeLabel(lv_obj_t *parent, const lv_font_t *font, lv_color_t color, int x, int y, const char *text) {
  lv_obj_t *l = lv_label_create(parent);
  lv_obj_set_style_text_font(l, font, 0);
  lv_obj_set_style_text_color(l, color, 0);
  lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
  lv_label_set_text(l, text);
  lv_obj_align(l, LV_ALIGN_CENTER, x, y);
  return l;
}

lv_obj_t *makeBox(lv_obj_t *parent, int w, int h, lv_color_t color, int radius = 0) {
  lv_obj_t *o = lv_obj_create(parent);
  lv_obj_remove_style_all(o);
  lv_obj_set_size(o, w, h);
  lv_obj_set_style_bg_color(o, color, 0);
  lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(o, radius, 0);
  lv_obj_clear_flag(o, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
  return o;
}

// 글자 띠 (배경색 + 여백)
void makeChip(lv_obj_t *label, lv_color_t bg, lv_color_t border, int padH, int padV) {
  lv_obj_set_style_bg_color(label, bg, 0);
  lv_obj_set_style_bg_opa(label, LV_OPA_COVER, 0);
  lv_obj_set_style_border_color(label, border, 0);
  lv_obj_set_style_border_width(label, 3, 0);
  lv_obj_set_style_pad_hor(label, padH, 0);
  lv_obj_set_style_pad_ver(label, padV, 0);
}

void setLabel(lv_obj_t *l, const char *text) {
  if (strcmp(lv_label_get_text(l), text) != 0) lv_label_set_text(l, text);
}

void makeIcon(lv_obj_t *parent, pixelart::Image &img, lv_obj_t *&obj, int y) {
  pixelart::create(img, kIconPx, kIconPx, true);
  obj = lv_image_create(parent);
  lv_image_set_src(obj, &img.dsc);
  lv_obj_align(obj, LV_ALIGN_CENTER, 0, y);
}

void drawIcon(pixelart::Image &img, lv_obj_t *obj, int &lastIcon, uint8_t icon) {
  int i = guidy::iconOrPin(icon);
  if (i == lastIcon) return;
  lastIcon = i;
  pixelart::draw(img, icon_sprites[i], ICON_GRID, kIconPx / ICON_GRID, 0);
  lv_image_cache_drop(&img.dsc);
  lv_obj_invalidate(obj);
}

void makeDots(lv_obj_t *s, lv_obj_t **dots) {
  for (size_t i = 0; i < kMaxDots; i++) {
    dots[i] = makeBox(s, 10, 10, kBlue);
    lv_obj_add_flag(dots[i], LV_OBJ_FLAG_HIDDEN);
  }
}

// 큰 제목, < 아이콘 >, 이름, 페이지 점
void makeListView(lv_obj_t *s, ListView &v, const char *title) {
  makeLabel(s, &font_ko_48, kCream, 0, -120, title);
  makeIcon(s, v.iconImg, v.icon, -5);
  makeLabel(s, &font_ko_48, kYellow, -140, -5, "<");
  makeLabel(s, &font_ko_48, kYellow, 140, -5, ">");
  v.name = makeLabel(s, &font_ko_24, kCream, 0, 75, "");
  makeDots(s, v.dots);
}

void setDots(lv_obj_t **dots, size_t index, size_t count) {
  size_t n = count > kMaxDots ? kMaxDots : count;
  int total = static_cast<int>(n) * 18 - 8;
  for (size_t i = 0; i < kMaxDots; i++) {
    if (i >= n) {
      lv_obj_add_flag(dots[i], LV_OBJ_FLAG_HIDDEN);
      continue;
    }
    lv_obj_clear_flag(dots[i], LV_OBJ_FLAG_HIDDEN);
    lv_obj_align(dots[i], LV_ALIGN_CENTER, -total / 2 + 5 + static_cast<int>(i) * 18, 118);
    lv_obj_set_style_bg_color(dots[i], i == index ? kYellow : kBlue, 0);
  }
}

void setVisible(lv_obj_t *o, bool on) {
  bool hidden = lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN);
  if (on && hidden) lv_obj_clear_flag(o, LV_OBJ_FLAG_HIDDEN);
  if (!on && !hidden) lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
}

// 초록(완료) / 빨강(필요) 글자 띠. 바뀔 때만 스타일을 건드림
void setOkChip(lv_obj_t *chip, bool ok, bool &last) {
  if (ok == last) return;
  last = ok;
  lv_color_t c = ok ? kTeal : kRed;
  lv_obj_set_style_bg_color(chip, c, 0);
  lv_obj_set_style_border_color(chip, c, 0);
}

void placeMarker(int16_t angleDeci) {
  float rad = angleDeci / 10.0f * static_cast<float>(M_PI) / 180.0f;
  int x = static_cast<int>(lroundf(kMarkerRadius * sinf(rad)));
  int y = static_cast<int>(lroundf(-kMarkerRadius * cosf(rad)));
  lv_obj_align(marker, LV_ALIGN_CENTER, x, y);
}

// 상태 알림은 하나만: 알림(toast) > 버전 > 연결 > 관리자 > GPS > 보정
void refreshStatusPill(uint32_t now) {
  const Status &s = lastStatus;
  const char *text = "";
  lv_color_t color = kRed;
  if (now < toastUntil) {
    text = toastText;
    color = kTeal;
  } else if (s.versionMismatch) {
    text = "버전이 달라요";
  } else if (!s.linkUp) {
    text = "연결 끊김";
  } else if (s.admin) {
    text = s.gpsFix == guidy::GPS_FIX_SIM ? "관리자 · 가상 GPS" : "관리자";
    color = kBlue;
  } else if (s.gpsFix == guidy::GPS_FIX_SIM) {
    text = "가상 GPS";
    color = kBlue;
  } else if (s.gpsFix == 0) {
    text = "GPS 찾는 중";
  } else if (s.compassAccuracy < 2 && current != guidy::SCREEN_WARMUP) {  // 깨우기 화면은 자체 안내
    text = "8자로 돌려 주세요";
  }
  // 바뀔 때만 건드림 (스타일을 매번 설정하면 매 프레임 다시 그려짐)
  static lv_color_t lastColor = lv_color_black();
  bool hidden = lv_obj_has_flag(statusPill, LV_OBJ_FLAG_HIDDEN);
  if (!*text) {
    if (!hidden) lv_obj_add_flag(statusPill, LV_OBJ_FLAG_HIDDEN);
    return;
  }
  setLabel(statusLabel, text);
  if (!lv_color_eq(color, lastColor)) {
    lastColor = color;
    lv_obj_set_style_bg_color(statusPill, color, 0);
  }
  if (hidden) lv_obj_clear_flag(statusPill, LV_OBJ_FLAG_HIDDEN);
}

}  // namespace

// ---------------------------------------------------------------------------

void create() {
  lv_obj_t *root = lv_screen_active();
  lv_obj_set_style_bg_color(root, kNavy, 0);
  lv_obj_clear_flag(root, LV_OBJ_FLAG_SCROLLABLE);

  for (int i = 0; i < kScreenCount; i++) screens[i] = makeScreen(i == guidy::SCREEN_ARRIVED ? kGreen : kNavy);

  // --- 나침반 준비 (켤 때마다) ---
  lv_obj_t *wu = screens[guidy::SCREEN_WARMUP];
  makeLabel(wu, &font_ko_48, kCream, 0, -110, "나침반 준비");
  makeChip(makeLabel(wu, &font_ko_24, kCream, 0, -62, "켤 때마다"), kTeal, kTeal, 10, 2);
  makeLabel(wu, &font_ko_24, kCream, 0, -8, "기기를 8자로 천천히\n돌려 주세요");
  for (int i = 0; i < 3; i++) {
    warmSegs[i] = makeBox(wu, 64, 22, kDark);
    lv_obj_set_style_border_color(warmSegs[i], kCream, 0);
    lv_obj_set_style_border_width(warmSegs[i], 3, 0);
    lv_obj_align(warmSegs[i], LV_ALIGN_CENTER, (i - 1) * 76, 58);
  }
  warmText = makeLabel(wu, &font_ko_24, kYellow, 0, 95, "정확도 0/3");
  makeLabel(wu, &font_ko_24, kBlue, 0, 135, "버튼: 건너뛰기");

  // --- 관리자 메뉴 ---
  lv_obj_t *am = screens[guidy::SCREEN_ADMIN];
  makeChip(makeLabel(am, &font_ko_24, kCream, 0, -130, "관리자 메뉴"), kBlue, kBlue, 10, 2);
  menuName = makeLabel(am, &font_ko_48, kCream, 0, -72, "");
  makeLabel(am, &font_ko_48, kYellow, -180, -72, "<");
  makeLabel(am, &font_ko_48, kYellow, 180, -72, ">");
  menuDesc = makeLabel(am, &font_ko_24, kCream, 0, -8, "");
  menuTag = makeLabel(am, &font_ko_24, kCream, 0, 55, "");
  makeChip(menuTag, kTeal, kTeal, 10, 2);
  makeDots(am, menuDots);
  makeLabel(am, &font_ko_24, kBlue, 0, 150, "링: 넘기기 · 버튼: 선택");

  // --- 보정 ---
  lv_obj_t *cs = screens[guidy::SCREEN_CAL];
  calTitle = makeLabel(cs, &font_ko_48, kCream, 0, -125, "");
  calTag = makeLabel(cs, &font_ko_24, kCream, 0, -82, "");
  makeChip(calTag, kTeal, kTeal, 10, 2);
  calGuide = makeLabel(cs, &font_ko_24, kCream, 0, -32, "");
  calValue = makeLabel(cs, &font_ko_48, kYellow, 0, 22, "");
  calUnit = makeLabel(cs, &font_ko_24, kCream, 0, 58, "");
  calBar = makeBox(cs, 224, 18, kDark);
  lv_obj_set_style_border_color(calBar, kCream, 0);
  lv_obj_set_style_border_width(calBar, 3, 0);
  lv_obj_align(calBar, LV_ALIGN_CENTER, 0, 88);
  calBarFill = makeBox(calBar, 0, 12, kGreen);
  lv_obj_align(calBarFill, LV_ALIGN_LEFT_MID, 3, 0);
  calItem = makeLabel(cs, &font_ko_24, kYellow, 0, 122, "");
  calNote = makeLabel(cs, &font_ko_24, kCream, 0, 154, "");
  makeChip(calNote, kTeal, kTeal, 8, 1);

  // --- 시작 ---
  lv_obj_t *st = screens[guidy::SCREEN_START];
  makeLabel(st, &font_ko_24, kCream, 0, -95, "테마파크 길찾기 나침반");
  makeLabel(st, &font_ko_48, kRed, 0, -45, "Guidy");
  makeChip(makeLabel(st, &font_ko_24, kCream, 0, 15, "나만의 작은 테마파크 가이드 친구"), kTeal, kTeal, 10, 4);
  makeLabel(st, &font_ko_24, kYellow, 0, 85, "현재 위치 찾는 중");
  startDots = makeLabel(st, &font_ko_24, kYellow, 0, 115, "");

  // --- 선택 / 친구 ---
  makeListView(screens[guidy::SCREEN_SELECT], selectView, "어디로 갈까?");
  makeListView(screens[guidy::SCREEN_FRIENDS], friendsView, "친구 찾기");

  // --- 안내 ---
  lv_obj_t *gd = screens[guidy::SCREEN_GUIDE];
  guideName = makeLabel(gd, &font_ko_24, kCream, 0, -128, "");
  pixelart::create(arrowImg, kArrowPx, kArrowPx, false);
  pixelart::draw(arrowImg, arrow_frames[0], ARROW_GRID, kArrowPx / ARROW_GRID, pixelart::toRgb565(kNavy));
  arrowObj = lv_image_create(gd);
  lv_image_set_src(arrowObj, &arrowImg.dsc);
  lv_obj_align(arrowObj, LV_ALIGN_CENTER, 0, -15);
  guideDist = makeLabel(gd, &font_ko_48, kYellow, 0, 100, "--");
  guideUnit = makeLabel(gd, &font_ko_24, kCream, 0, 140, "m");
  // 링 위 노란 목적지 마커 (픽셀 느낌 네모 + 어두운 테두리)
  marker = makeBox(gd, 20, 20, kYellow);
  lv_obj_set_style_border_color(marker, kDark, 0);
  lv_obj_set_style_border_width(marker, 3, 0);
  placeMarker(0);

  // --- 도착 (MISSION CLEAR) ---
  lv_obj_t *ar = screens[guidy::SCREEN_ARRIVED];
  makeIcon(ar, arrivedIcon, arrivedIconObj, -95);
  makeLabel(ar, &font_ko_48, kCream, 0, 10, "도착 완료!!");
  arrivedName = makeLabel(ar, &font_ko_24, kNavy, 0, 58, "");
  makeChip(makeLabel(ar, &font_ko_24, kNavy, 0, 110, "다음 목적지는? ▶"), kYellow, kNavy, 12, 6);
  static const int kSpark[6][2] = {{-150, -60}, {150, -70}, {-120, 30}, {130, 25}, {-60, -160}, {70, -155}};
  for (int i = 0; i < 6; i++) {
    sparkles[i] = makeBox(ar, 12, 12, kYellow);
    lv_obj_align(sparkles[i], LV_ALIGN_CENTER, kSpark[i][0], kSpark[i][1]);
  }

  // --- 모든 화면 위: 노란 베젤, 배터리, 상태 알림, 디버그 ---
  lv_obj_t *top = lv_layer_top();
  lv_obj_t *bezel = lv_obj_create(top);
  lv_obj_remove_style_all(bezel);
  lv_obj_set_size(bezel, 476, 476);
  lv_obj_center(bezel);
  lv_obj_set_style_radius(bezel, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_border_color(bezel, kYellow, 0);
  lv_obj_set_style_border_width(bezel, 10, 0);
  lv_obj_clear_flag(bezel, LV_OBJ_FLAG_CLICKABLE);

  lv_obj_t *batteryBox = lv_obj_create(top);
  lv_obj_remove_style_all(batteryBox);
  lv_obj_set_size(batteryBox, 40, 20);
  lv_obj_set_style_border_color(batteryBox, kCream, 0);
  lv_obj_set_style_border_width(batteryBox, 3, 0);
  // 안쪽을 남색으로 채움: 도착 화면(초록 배경)에서 초록 잔량 막대가 배경에 묻혀 빈 배터리처럼 보였음
  lv_obj_set_style_bg_color(batteryBox, kNavy, 0);
  lv_obj_set_style_bg_opa(batteryBox, LV_OPA_COVER, 0);
  lv_obj_align(batteryBox, LV_ALIGN_CENTER, 0, -200);
  lv_obj_t *nub = makeBox(top, 4, 8, kCream);
  lv_obj_align(nub, LV_ALIGN_CENTER, 22, -200);
  batteryFill = makeBox(batteryBox, 30, 10, kGreen);
  lv_obj_align(batteryFill, LV_ALIGN_LEFT_MID, 2, 0);

  statusPill = makeBox(top, 10, 10, kRed, 6);
  lv_obj_set_size(statusPill, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
  lv_obj_set_style_pad_hor(statusPill, 10, 0);
  lv_obj_set_style_pad_ver(statusPill, 2, 0);
  lv_obj_align(statusPill, LV_ALIGN_CENTER, 0, -168);
  statusLabel = lv_label_create(statusPill);
  lv_obj_set_style_text_font(statusLabel, &font_ko_24, 0);
  lv_obj_set_style_text_color(statusLabel, kCream, 0);
  lv_label_set_text(statusLabel, "");
  lv_obj_add_flag(statusPill, LV_OBJ_FLAG_HIDDEN);

  debugLabel = lv_label_create(top);
  lv_obj_set_style_text_font(debugLabel, &font_ko_24, 0);
  lv_obj_set_style_text_color(debugLabel, kBlue, 0);
  lv_label_set_text(debugLabel, "");
  lv_obj_align(debugLabel, LV_ALIGN_CENTER, 0, 190);

  lv_obj_clear_flag(screens[guidy::SCREEN_START], LV_OBJ_FLAG_HIDDEN);
  current = guidy::SCREEN_START;
}

void showScreen(guidy::Screen s) {
  if (s == current || s >= kScreenCount) return;
  lv_obj_add_flag(screens[current], LV_OBJ_FLAG_HIDDEN);
  lv_obj_clear_flag(screens[s], LV_OBJ_FLAG_HIDDEN);
  current = s;
  if (s == guidy::SCREEN_GUIDE) lastMarkerAngle = INT16_MIN;
}

void setStatus(const Status &s) {
  bool batteryChanged = s.batteryPct != lastStatus.batteryPct;
  lastStatus = s;
  if (!batteryChanged) return;
  if (s.batteryPct == 255) {
    lv_obj_set_width(batteryFill, 0);
    return;
  }
  int w = 30 * s.batteryPct / 100;
  lv_obj_set_width(batteryFill, w < 2 ? 2 : w);
  lv_obj_set_style_bg_color(batteryFill, s.batteryPct < 20 ? kRed : kGreen, 0);
}

void showToast(const char *text, uint32_t ms) {
  snprintf(toastText, sizeof(toastText), "%s", text);
  toastUntil = lv_tick_get() + ms;
}

void setDebug(const char *text) { setLabel(debugLabel, text); }

void setSelect(const char *name, uint8_t icon, size_t index, size_t count) {
  setLabel(selectView.name, name);
  drawIcon(selectView.iconImg, selectView.icon, selectView.lastIcon, icon);
  setDots(selectView.dots, index, count);
}

void setFriends(const char *name, uint8_t icon, size_t index, size_t count) {
  setLabel(friendsView.name, name);
  drawIcon(friendsView.iconImg, friendsView.icon, friendsView.lastIcon, icon);
  setDots(friendsView.dots, index, count);
}

void setGuide(const char *name, int16_t angleDeci, uint16_t distanceM, bool hasFix, bool stale) {
  setLabel(guideName, name);
  int before = arrowFrame.current();
  int f = arrowFrame.update(angleDeci);
  if (f != before) {
    pixelart::draw(arrowImg, arrow_frames[f], ARROW_GRID, kArrowPx / ARROW_GRID, pixelart::toRgb565(kNavy));
    lv_image_cache_drop(&arrowImg.dsc);
    lv_obj_invalidate(arrowObj);
  }
  // 마커는 1° 이상 바뀔 때만 옮김 (작은 영역만 다시 그림)
  if (lastMarkerAngle == INT16_MIN || abs(angleDeci - lastMarkerAngle) >= 10) {
    lastMarkerAngle = angleDeci;
    placeMarker(angleDeci);
  }
  char buf[16];
  if (stale) {
    setLabel(guideDist, "?");
    setLabel(guideUnit, "신호 끊김");
  } else if (!hasFix) {
    setLabel(guideDist, "--");
    setLabel(guideUnit, "GPS 없음 · 북쪽");
  } else if (distanceM == 0xFFFF) {
    // 내 GPS 는 잡혔지만 목적지(또는 친구) 좌표를 모름. 예전엔 여기도 'GPS 없음'으로 떠서 헷갈렸음 (실물 2026-12-13)
    setLabel(guideDist, "--");
    setLabel(guideUnit, "위치 미저장 · 북쪽");
  } else if (distanceM >= 1000) {
    snprintf(buf, sizeof(buf), "%u.%u", distanceM / 1000, (distanceM % 1000) / 100);
    setLabel(guideDist, buf);
    setLabel(guideUnit, "km");
  } else {
    snprintf(buf, sizeof(buf), "%u", distanceM);
    setLabel(guideDist, buf);
    setLabel(guideUnit, "m");
  }
}

void setWarmup(uint8_t accuracy) {
  int a = accuracy > 3 ? 3 : accuracy;
  if (a == warmLast) return;
  warmLast = a;
  for (int i = 0; i < 3; i++) lv_obj_set_style_bg_color(warmSegs[i], i < a ? (a >= 2 ? kGreen : kYellow) : kDark, 0);
  char buf[24];
  snprintf(buf, sizeof(buf), "정확도 %d/3", a);
  setLabel(warmText, buf);
}

void setAdminMenu(const MenuItem &m, size_t index, size_t count) {
  setLabel(menuName, m.name);
  setLabel(menuDesc, m.desc);
  setLabel(menuTag, m.tag);
  setVisible(menuTag, *m.tag != 0);
  setOkChip(menuTag, m.tagOk, menuTagOk);
  setDots(menuDots, index, count);
}

void setCal(const CalView &v) {
  setLabel(calTitle, v.title);
  setLabel(calTag, v.tag);
  setVisible(calTag, *v.tag != 0);
  setLabel(calGuide, v.guide);
  setLabel(calValue, v.value);
  setLabel(calUnit, v.unit);
  int p = v.progress > 100 ? 100 : v.progress;
  if (p != calLastProgress) {
    calLastProgress = p;
    setVisible(calBar, p >= 0);
    if (p >= 0) {
      lv_obj_set_width(calBarFill, 218 * p / 100);
      lv_obj_set_style_bg_color(calBarFill, p >= 100 ? kGreen : kYellow, 0);
    }
  }
  char item[kMaxItemText];
  if (v.count > 1)
    snprintf(item, sizeof(item), "◀ %s ▶", v.item);
  else
    snprintf(item, sizeof(item), "%s", v.item);
  setLabel(calItem, item);
  setLabel(calNote, v.note);
  setVisible(calNote, *v.note != 0);
  setOkChip(calNote, v.noteOk, calNoteOk);
}

void setArrived(const char *name, uint8_t icon) {
  setLabel(arrivedName, name);
  drawIcon(arrivedIcon, arrivedIconObj, arrivedLastIcon, icon);
}

void tick(uint32_t now) {
  static uint32_t lastAnim = 0;
  static uint8_t phase = 0;
  if (now - lastAnim >= 400) {
    lastAnim = now;
    phase++;
    if (current == guidy::SCREEN_START) {
      static const char *kDots[] = {"", "·", "· ·", "· · ·"};
      setLabel(startDots, kDots[phase % 4]);
    } else if (current == guidy::SCREEN_ARRIVED) {
      // 반짝이: 번갈아 켜고 끔 (각자 작은 영역만 다시 그림)
      for (int i = 0; i < 6; i++) {
        if (((phase + i) % 3) != 0)
          lv_obj_clear_flag(sparkles[i], LV_OBJ_FLAG_HIDDEN);
        else
          lv_obj_add_flag(sparkles[i], LV_OBJ_FLAG_HIDDEN);
      }
    }
  }
  refreshStatusPill(now);
}

}  // namespace ui
