#pragma once
// 팔레트 번호로 된 작은 픽셀 그림(gen/sprites.c)을 정수배로 확대해서 LVGL 이미지 버퍼(PSRAM)로 펼침.
// LVGL 이미지 디코더를 거치지 않는 RGB565 / RGB565A8 형식이라 그릴 때 변환 비용이 없음.
#include <lvgl.h>
#include <stdint.h>

namespace pixelart {

// 확대한 그림 한 장 (PSRAM 버퍼 + LVGL 이미지 설명자)
struct Image {
  lv_image_dsc_t dsc;
  uint8_t *buf;
  int w, h;
  bool alpha;
};

// w x h 크기 버퍼를 만듦. alpha=true 면 RGB565A8(투명 지원), false 면 RGB565(불투명)
bool create(Image &img, int w, int h, bool alpha);

// src: grid x grid 팔레트 번호. scale 배 확대해서 img 에 그림.
// 불투명 이미지(alpha=false)에서 투명(0번) 픽셀은 bg 색으로 채움
void draw(Image &img, const uint8_t *src, int grid, int scale, uint16_t bg);

// LVGL 색 -> RGB565 (bg 인자용)
uint16_t toRgb565(lv_color_t c);

}  // namespace pixelart
