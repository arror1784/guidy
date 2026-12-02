#pragma once
// CrowPanel 2.1" 보드 초기화 (화면, 터치, IO 확장칩, 로터리 엔코더)
// 핀·초기화 순서 출처: Elecrow 공식 예제 Board21.h (example/Arduino/Examples/*/Board21.h)
#include <Arduino.h>
#include <Arduino_GFX_Library.h>
#include <PCF8574.h>
#include <lvgl.h>

namespace board {

constexpr uint16_t kWidth = 480;
constexpr uint16_t kHeight = 480;

constexpr int PIN_I2C_SDA = 38;
constexpr int PIN_I2C_SCL = 39;
constexpr int PIN_BACKLIGHT = 6;
constexpr int PIN_ENC_A = 42;
constexpr int PIN_ENC_B = 4;
constexpr int kEncoderDetentsPerRev = 28;  // 링 한 바퀴 칸 수 (실측)

// Heltec 연결 UART (보드의 UART 커넥터, ZX-MX 1.25mm 4핀).
// GPIO43 은 보드 LED 와 같은 선이라 LED 는 쓰지 않음.
constexpr int PIN_LINK_TX = 43;  // → Heltec RX(44)
constexpr int PIN_LINK_RX = 44;  // ← Heltec TX(43)

constexpr uint8_t PCF_ADDR = 0x21;
constexpr uint8_t TOUCH_ADDR = 0x15;

// PCF8574 핀: P0 터치 리셋, P2 터치 INT, P3 LCD 전원, P4 LCD 리셋, P5 엔코더 버튼(LOW=눌림)
extern PCF8574 pcf;

// 전원·리셋 순서 → 화면 → LVGL 연결까지
void begin();
void setBacklight(uint8_t level);  // 0~255

// 엔코더: 마지막 호출 이후 회전한 칸 수 (+ 시계방향). 인터럽트로 세므로 가끔 불러도 됨.
int8_t pollEncoder();
uint32_t encoderTransitions();  // 디버그용 누적 전이 수
int32_t encoderNet();           // 디버그용 부호 있는 누적 전이 수
// 버튼 원시 상태 (true = 눌림, 50ms 디바운스 적용)
bool buttonPressed();

}  // namespace board
