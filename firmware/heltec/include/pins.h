#pragma once
// Heltec WiFi LoRa 32 V4 (ESP32-S3R2) 핀 배치
//
// 출처: Heltec V4.3.1 데이터시트, Meshtastic firmware variants/esp32s3/heltec_v4/variant.h
// ⚠ V4-R8(ESP32-S3R8) 은 핀이 다름 (Vext=40, VGNSS=42). 보드의 칩 각인이 S3R2 인지 확인할 것.
//
// 인수인계 문서 대비 변경:
//   - BNO085 SDA/SCL 을 5/6 → 47/48 로 이동.
//     GPIO5 는 V4.3 보드에서 LoRa FEM(KCT8103L) CTX 제어 핀이라 I2C 로 쓰면 LoRa 수신이 망가짐.
//   - 배터리 ADC 는 외부 분압(GPIO3) 유지. 보드 내장 VBAT_Read(GPIO1)는 Heltec 배터리 커넥터용이라
//     Lipo Rider 로 전원을 받는 이 구성에선 의미 없음.

// --- CrowPanel UART (UART0, 헤더 핀 5/6) ---
// CrowPanel UART 커넥터(1.25mm 4핀) 순서: RX | TX | 5V | GND
//   CrowPanel RX  ← Heltec GPIO43 (TX)
//   CrowPanel TX  → Heltec GPIO44 (RX)
//   CrowPanel GND ─ Heltec GND (반드시 공통)
//   CrowPanel 5V  : Heltec 에 연결하지 말 것 (전원 모듈에서 따로 공급)
constexpr int PIN_PANEL_TX = 43;
constexpr int PIN_PANEL_RX = 44;

// --- BNO085 (I2C) ---
constexpr int PIN_IMU_SDA = 47;
constexpr int PIN_IMU_SCL = 48;
constexpr int PIN_IMU_INT = 4;
// RST: 센서가 I2C 주소에는 대답하지만 데이터를 안 주는 상태로 굳는 일이 있음 (실물 2026-12-12, 켠 뒤 25~60초)
// → 전원을 껐다 켜거나 RST 로만 돌아옴. imu.cpp 가 직접 LOW 10ms → HIGH → 300ms 대기 후 연결.
// (2026-12-02 실패는 라이브러리에 RST 를 넘겨 리셋 10ms 뒤 바로 통신한 탓. 지금은 라이브러리에 안 넘김)
// 안 되면 -1 로 되돌리면 됨 (핀을 건드리지 않음). GPIO33: 이 보드(S3R2)에서 비어 있는 핀 (2026-12-12 연결)
constexpr int PIN_IMU_RST = -1;  // 2026-12-12: GPIO33 으로 LOW 펄스를 주면 센서가 I2C 에서 사라짐 (전원을 껐다 켜야 복구) → 사용 안 함

// --- GNSS (SH1.25 8핀 커넥터, L76K, 기본 9600bps) ---
constexpr int PIN_GNSS_TX = 38;      // ESP32 → GNSS
constexpr int PIN_GNSS_RX = 39;      // GNSS → ESP32
constexpr int PIN_GNSS_PPS = 41;
constexpr int PIN_GNSS_WAKE = 40;    // HIGH = 깨움 유지
constexpr int PIN_GNSS_RST = 42;     // LOW 100ms 이상 = 리셋
constexpr int PIN_GNSS_EN = 34;      // VGNSS 전원, LOW = 켜짐 (Meshtastic 기준)
constexpr uint32_t GNSS_BAUD = 9600;

// --- 보드 전원/기타 ---
constexpr int PIN_VEXT = 36;  // Ve 출력·OLED 전원. LOW = 켜짐 (실물 확인 2026-12-02, 데이터시트의 HIGH 는 틀림)
constexpr int PIN_LED = 35;
constexpr int PIN_BUTTON = 0;  // PRG 버튼 (스트래핑 핀, 입력으로만)

// --- 배터리 전압 (외부 100k:100k 분압) ---
constexpr int PIN_BAT_ADC = 3;
constexpr float BAT_DIVIDER = 2.0f;

// --- LoRa SX1262 (보드 내부 배선) ---
constexpr int PIN_LORA_NSS = 8;
constexpr int PIN_LORA_SCK = 9;
constexpr int PIN_LORA_MOSI = 10;
constexpr int PIN_LORA_MISO = 11;
constexpr int PIN_LORA_RST = 12;
constexpr int PIN_LORA_BUSY = 13;
constexpr int PIN_LORA_DIO1 = 14;
constexpr float LORA_TCXO_V = 1.8f;  // DIO3 로 TCXO 전원, DIO2 는 RF 스위치

// --- LoRa FEM(PA/LNA) 제어: 절대 다른 용도로 쓰지 말 것 ---
constexpr int PIN_FEM_POWER = 7;  // VFEM LDO 켜기 (HIGH)
constexpr int PIN_FEM_EN = 2;     // CSD 칩 활성 (HIGH)
constexpr int PIN_FEM_CTX_V43 = 5;   // V4.3(KCT8103L): LOW = 수신 LNA 사용
constexpr int PIN_FEM_CPS_V42 = 46;  // V4.2(GC1109): HIGH = PA 사용, LOW = PA 우회

// FEM 이 송신 출력을 키움: GC1109(V4.2) 약 +11dB, KCT8103L(V4.3) 약 +13dB (Meshtastic 표).
// lora_link.cpp 가 부팅 때 FEM 을 판별해서 SX1262 설정값 = 목표 출력 - 이득 으로 맞춤.
