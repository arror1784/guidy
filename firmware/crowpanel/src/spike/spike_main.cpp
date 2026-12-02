// 2단계 실물 스파이크: 한글 픽셀 폰트 + 픽셀 화살표 회전 속도 측정
//   pio run -e crowpanel21_spike -t upload && pio device monitor
// 2초마다 [spike] 로그: 프레임 수, 프레임당 다시 그린 영역(%), flush 시간, 루프 시간
// 통과 기준 (계획 rev3): 프레임당 영역 < 15%, flush < 25ms, 루프 < 40ms
#include <Arduino.h>
#include <lvgl.h>

#include "board.h"
#include "guidy_arrow.h"
#include "pixelart.h"

extern "C" {
#include "gen/sprites.h"
}

LV_FONT_DECLARE(font_ko_24);
LV_FONT_DECLARE(font_ko_48);

static const lv_color_t kNavy = lv_color_hex(0x1E2A4A);
static const lv_color_t kCream = lv_color_hex(0xFFF8E7);
static const lv_color_t kYellow = lv_color_hex(0xF6C343);

static pixelart::Image arrowImg;
static pixelart::Image iconImg;
static lv_obj_t *arrowObj;
static guidy::ArrowFrame arrowFrame(ARROW_FRAMES, 20);

static lv_obj_t *label(const lv_font_t *font, lv_color_t color, const char *text, int y) {
  lv_obj_t *l = lv_label_create(lv_screen_active());
  lv_obj_set_style_text_font(l, font, 0);
  lv_obj_set_style_text_color(l, color, 0);
  lv_label_set_text(l, text);
  lv_obj_align(l, LV_ALIGN_CENTER, 0, y);
  return l;
}

void setup() {
  Serial.begin(115200);
  board::begin();

  lv_obj_t *scr = lv_screen_active();
  lv_obj_set_style_bg_color(scr, kNavy, 0);
  lv_obj_clear_flag(scr, LV_OBJ_FLAG_SCROLLABLE);

  // 노란 베젤
  lv_obj_t *ring = lv_obj_create(scr);
  lv_obj_set_size(ring, 472, 472);
  lv_obj_center(ring);
  lv_obj_set_style_radius(ring, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_opa(ring, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_color(ring, kYellow, 0);
  lv_obj_set_style_border_width(ring, 10, 0);
  lv_obj_clear_flag(ring, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);

  label(&font_ko_48, kCream, "어디로 갈까?", -170);
  label(&font_ko_24, kCream, "와일드스톰 · 후룸라이드 · 슈퍼바이킹", 120);
  label(&font_ko_48, kYellow, "123 m", 170);

  // 화살표: 48x48 → x3 = 144x144, 불투명(남색 배경)
  pixelart::create(arrowImg, 144, 144, false);
  pixelart::draw(arrowImg, arrow_frames[0], ARROW_GRID, 144 / ARROW_GRID, pixelart::toRgb565(kNavy));
  arrowObj = lv_image_create(scr);
  lv_image_set_src(arrowObj, &arrowImg.dsc);
  lv_obj_align(arrowObj, LV_ALIGN_CENTER, 0, -20);

  // 아이콘(투명 배경) 시험: 롤러코스터 16x16 → x5 = 80x80
  pixelart::create(iconImg, 80, 80, true);
  pixelart::draw(iconImg, icon_sprites[1], ICON_GRID, 5, 0);
  lv_obj_t *icon = lv_image_create(scr);
  lv_image_set_src(icon, &iconImg.dsc);
  lv_obj_align(icon, LV_ALIGN_CENTER, -150, -20);

  Serial.println("[spike] start");
}

void loop() {
  static uint32_t lastAngleAt = 0, lastLog = 0, loopMax = 0, loops = 0;
  static uint64_t loopSum = 0;
  static int angleDeci = 0;
  uint32_t t0 = millis();

  if (t0 - lastAngleAt >= 66) {  // 15Hz 로 각도 갱신 (초당 약 90° 회전)
    lastAngleAt = t0;
    angleDeci = (angleDeci + 60) % 3600;
    int before = arrowFrame.current();
    int f = arrowFrame.update(angleDeci);
    if (f != before) {
      pixelart::draw(arrowImg, arrow_frames[f], ARROW_GRID, 144 / ARROW_GRID, pixelart::toRgb565(kNavy));
      lv_image_cache_drop(&arrowImg.dsc);
      lv_obj_invalidate(arrowObj);
    }
  }

  lv_timer_handler();

  uint32_t dt = millis() - t0;
  loops++;
  loopSum += dt;
  if (dt > loopMax) loopMax = dt;

  if (millis() - lastLog >= 2000) {
    lastLog = millis();
    board::FlushStats s = board::takeFlushStats();
    const float screen = 480.0f * 480.0f;
    Serial.printf(
        "[spike] frames=%lu avgArea=%.1f%% maxArea=%.1f%% avgFlush=%.1fms maxFlush=%.1fms loopAvg=%.1fms loopMax=%lums "
        "psram_free=%luKB\n",
        (unsigned long)s.frames, s.frames ? 100.0f * s.pixels / s.frames / screen : 0.0f,
        100.0f * s.maxFramePixels / screen, s.frames ? s.flushUs / 1000.0f / s.frames : 0.0f, s.maxFrameUs / 1000.0f,
        loops ? (float)loopSum / loops : 0.0f, (unsigned long)loopMax,
        (unsigned long)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024));
    loops = 0;
    loopSum = 0;
    loopMax = 0;
  }
  delay(1);
}
