#include "pixelart.h"

#include <esp_heap_caps.h>
#include <string.h>

extern "C" {
#include "gen/sprites.h"
}

namespace pixelart {

bool create(Image &img, int w, int h, bool alpha) {
  size_t rgb = static_cast<size_t>(w) * h * 2;
  size_t size = alpha ? rgb + static_cast<size_t>(w) * h : rgb;
  img.buf = static_cast<uint8_t *>(heap_caps_malloc(size, MALLOC_CAP_SPIRAM));
  if (!img.buf) img.buf = static_cast<uint8_t *>(malloc(size));
  if (!img.buf) return false;
  memset(img.buf, 0, size);
  img.w = w;
  img.h = h;
  img.alpha = alpha;
  memset(&img.dsc, 0, sizeof(img.dsc));
  img.dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
  img.dsc.header.cf = alpha ? LV_COLOR_FORMAT_RGB565A8 : LV_COLOR_FORMAT_RGB565;
  img.dsc.header.w = w;
  img.dsc.header.h = h;
  img.dsc.header.stride = w * 2;  // RGB565A8 도 stride 는 RGB 평면 기준
  img.dsc.data_size = size;
  img.dsc.data = img.buf;
  return true;
}

void draw(Image &img, const uint8_t *src, int grid, int scale, uint16_t bg) {
  uint16_t *rgb = reinterpret_cast<uint16_t *>(img.buf);
  uint8_t *a = img.alpha ? img.buf + static_cast<size_t>(img.w) * img.h * 2 : nullptr;
  int ox = (img.w - grid * scale) / 2;
  int oy = (img.h - grid * scale) / 2;
  // 바깥 여백
  for (int i = 0; i < img.w * img.h; i++) {
    rgb[i] = bg;
    if (a) a[i] = 0;
  }
  for (int gy = 0; gy < grid; gy++) {
    for (int gx = 0; gx < grid; gx++) {
      uint8_t idx = src[gy * grid + gx];
      uint16_t col = idx ? sprite_palette[idx] : bg;
      uint8_t alpha = idx ? 255 : 0;
      for (int sy = 0; sy < scale; sy++) {
        int y = oy + gy * scale + sy;
        if (y < 0 || y >= img.h) continue;
        for (int sx = 0; sx < scale; sx++) {
          int x = ox + gx * scale + sx;
          if (x < 0 || x >= img.w) continue;
          rgb[y * img.w + x] = col;
          if (a) a[y * img.w + x] = alpha;
        }
      }
    }
  }
}

uint16_t toRgb565(lv_color_t c) { return static_cast<uint16_t>(((c.red >> 3) << 11) | ((c.green >> 2) << 5) | (c.blue >> 3)); }

}  // namespace pixelart
