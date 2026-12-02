#include "board.h"

#include <Wire.h>

#ifndef GUIDY_TOUCH
#define GUIDY_TOUCH 1
#endif
#if GUIDY_TOUCH
#include <Adafruit_CST8XX.h>
#endif
#include <esp_heap_caps.h>
#include <esp_timer.h>

namespace board {

PCF8574 pcf(PCF_ADDR);

static Arduino_DataBus *bus = new Arduino_SWSPI(GFX_NOT_DEFINED /*DC*/, 16 /*CS*/, 2 /*SCK*/, 1 /*MOSI*/,
                                                 GFX_NOT_DEFINED /*MISO*/);
static Arduino_ESP32RGBPanel *rgb = new Arduino_ESP32RGBPanel(
    40 /*DE*/, 7 /*VSYNC*/, 15 /*HSYNC*/, 41 /*PCLK*/,
    // Elecrow 예제 그대로면 빨강/파랑이 바뀌어 보임 (주황→하늘색, 실물 확인 2026-12-02) → R/B 핀 묶음을 맞바꿈
    5, 45, 48, 47, 21 /*R0-R4*/,
    14, 13, 12, 11, 10, 9 /*G0-G5*/,
    46, 3, 8, 18, 17 /*B0-B4*/,
    1, 10, 4, 20 /*hsync pol, fp, pw, bp*/,
    1, 10, 4, 20 /*vsync pol, fp, pw, bp*/,
    0 /*pclk active neg*/, 12000000 /*pclk hz*/,
    false, 0, 0, 480 * 20 /*bounce buffer*/);
static Arduino_RGB_Display *gfx =
    new Arduino_RGB_Display(kWidth, kHeight, rgb, 0, true, bus, GFX_NOT_DEFINED, st7701_type5_init_operations,
                            sizeof(st7701_type5_init_operations));

static void powerOn() {
  Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL);
  pcf.pinMode(P0, OUTPUT);
  pcf.pinMode(P2, OUTPUT);
  pcf.pinMode(P3, OUTPUT);
  pcf.pinMode(P4, OUTPUT);
  pcf.pinMode(P5, INPUT_PULLUP);
  pcf.begin();

  pcf.digitalWrite(P3, HIGH);  // LCD 전원
  delay(50);
  pcf.digitalWrite(P4, LOW);  // LCD 리셋
  delay(100);
  pcf.digitalWrite(P4, HIGH);
  delay(100);
  pcf.digitalWrite(P0, LOW);  // 터치 리셋
  delay(100);
  pcf.digitalWrite(P0, HIGH);
  delay(100);
  pcf.digitalWrite(P2, HIGH);

  pinMode(PIN_BACKLIGHT, OUTPUT);
  ledcAttach(PIN_BACKLIGHT, 5000, 8);
  setBacklight(204);
}

static void displayBegin() {
  gfx->begin();
  bus->beginWrite();
  bus->writeCommand(0x36);  // MADCTL: 화면 방향
  bus->write(0x08);
  bus->endWrite();
  gfx->fillScreen(0x0000);
}

static FlushStats stats = {};
static uint32_t framePixels = 0;
static uint32_t frameUs = 0;

FlushStats takeFlushStats() {
  FlushStats s = stats;
  stats = {};
  return s;
}

static void lvglBegin() {
  lv_init();
  lv_tick_set_cb(millis);

  const size_t bytes = sizeof(uint16_t) * kWidth * 40;
  uint8_t *buf1 = static_cast<uint8_t *>(heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM));
  uint8_t *buf2 = static_cast<uint8_t *>(heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM));
  if (!buf1) buf1 = static_cast<uint8_t *>(malloc(bytes));
  if (!buf2) buf2 = static_cast<uint8_t *>(malloc(bytes));

  lv_display_t *disp = lv_display_create(kWidth, kHeight);
  lv_display_set_color_format(disp, LV_COLOR_FORMAT_RGB565);
  lv_display_set_buffers(disp, buf1, buf2, bytes, LV_DISPLAY_RENDER_MODE_PARTIAL);
  lv_display_set_flush_cb(disp, [](lv_display_t *d, const lv_area_t *a, uint8_t *p) {
    int64_t t0 = esp_timer_get_time();
    int32_t w = a->x2 - a->x1 + 1, h = a->y2 - a->y1 + 1;
    gfx->draw16bitRGBBitmap(a->x1, a->y1, reinterpret_cast<uint16_t *>(p), w, h);
    framePixels += static_cast<uint32_t>(w * h);
    frameUs += static_cast<uint32_t>(esp_timer_get_time() - t0);
    if (lv_display_flush_is_last(d)) {
      stats.frames++;
      stats.pixels += framePixels;
      stats.flushUs += frameUs;
      if (framePixels > stats.maxFramePixels) stats.maxFramePixels = framePixels;
      if (frameUs > stats.maxFrameUs) stats.maxFrameUs = frameUs;
      framePixels = 0;
      frameUs = 0;
    }
    lv_display_flush_ready(d);
  });
}

static void encoderBegin();

#if GUIDY_TOUCH
static Adafruit_CST8XX touch;
static bool touchOk = false;
#endif

// 터치 칩은 PCF8574 P0(리셋)·P2(INT) 로 powerOn() 에서 이미 깨움. 같은 I2C(38/39) 를 씀
static void touchBegin() {
#if GUIDY_TOUCH
  touchOk = touch.begin(&Wire, TOUCH_ADDR);
  Serial.printf("[touch] CST8xx %s\n", touchOk ? "ok" : "not found");
#endif
}

bool pollTap() {
#if GUIDY_TOUCH
  static uint32_t lastRead = 0, lastTap = 0;
  static bool down = false;
  if (!touchOk || millis() - lastRead < 20) return false;  // I2C 읽기는 20ms 간격
  lastRead = millis();
  bool now = touch.touched() > 0;
  bool tap = false;
  if (down && !now && millis() - lastTap > 300) {  // 손을 뗄 때 한 번
    tap = true;
    lastTap = millis();
  }
  down = now;
  return tap;
#else
  return false;
#endif
}

void begin() {
  powerOn();
  displayBegin();
  lvglBegin();
  encoderBegin();
  touchBegin();
}

void setBacklight(uint8_t level) { ledcWrite(PIN_BACKLIGHT, level); }

// 엔코더는 인터럽트로 읽음. loop 에서 읽으면 화면을 그리는 동안(수십 ms) 전이를 놓쳐 칸이 빠지거나 거꾸로 셈.
namespace {
// 쿼드러처 상태 전이표.
// 실측 (2026-12-02, 한 바퀴씩 돌려서 측정): 한 바퀴 = 유효 전이 56번 = 28칸 → 한 칸에 전이 2번.
// 또 A/B 배선 기준으로 시계 방향이 - 로 세어져서 부호를 뒤집음 (kDirection).
constexpr int kTransitionsPerDetent = 2;
constexpr int kDirection = -1;
const int8_t kTrans[16] = {0, -1, 1, 0, 1, 0, 0, -1, -1, 0, 0, 1, 0, 1, -1, 0};
volatile uint8_t encLast = 0;
volatile int16_t encCount = 0;  // 전이 단위 누적
volatile uint32_t encTotal = 0;  // 디버그: 지금까지 전이 수(절댓값)
volatile int32_t encNet = 0;     // 디버그: 부호 있는 누적 전이 수
portMUX_TYPE encMux = portMUX_INITIALIZER_UNLOCKED;

void IRAM_ATTR onEncoderEdge() {
  uint8_t s = (digitalRead(PIN_ENC_A) << 1) | digitalRead(PIN_ENC_B);
  portENTER_CRITICAL_ISR(&encMux);
  int8_t d = kTrans[(encLast << 2) | s];
  encCount += d;
  encNet += d;
  if (d) encTotal++;
  encLast = s;
  portEXIT_CRITICAL_ISR(&encMux);
}
}  // namespace

static void encoderBegin() {
  // Elecrow 예제와 같이 INPUT. 링을 돌려도 반응이 없거나 제멋대로면 INPUT_PULLUP 으로 바꿔 볼 것
  pinMode(PIN_ENC_A, INPUT);
  pinMode(PIN_ENC_B, INPUT);
  encLast = (digitalRead(PIN_ENC_A) << 1) | digitalRead(PIN_ENC_B);
  attachInterrupt(PIN_ENC_A, onEncoderEdge, CHANGE);
  attachInterrupt(PIN_ENC_B, onEncoderEdge, CHANGE);
}

int8_t pollEncoder() {
  int8_t steps = 0;
  portENTER_CRITICAL(&encMux);
  while (encCount >= kTransitionsPerDetent) {
    encCount -= kTransitionsPerDetent;
    steps++;
  }
  while (encCount <= -kTransitionsPerDetent) {
    encCount += kTransitionsPerDetent;
    steps--;
  }
  portEXIT_CRITICAL(&encMux);
  return static_cast<int8_t>(steps * kDirection);
}

uint32_t encoderTransitions() { return encTotal; }
int32_t encoderNet() { return encNet; }

bool buttonPressed() {
  static uint8_t raw = HIGH, stable = HIGH;
  static uint32_t changedAt = 0;
  static uint32_t lastRead = 0;
  // I2C 읽기라서 10ms 간격으로만 읽음 (엔코더 폴링을 방해하지 않도록)
  if (millis() - lastRead >= 10) {
    lastRead = millis();
    uint8_t s = pcf.digitalRead(P5, true);
    if (s != raw) {
      raw = s;
      changedAt = millis();
    }
  }
  if (raw != stable && millis() - changedAt >= 50) stable = raw;
  return stable == LOW;
}

}  // namespace board
