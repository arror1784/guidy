#pragma once
// 현장에서 바꿀 일이 있는 설정값 모음
#include <stdint.h>

// --- 일행 그룹: 같은 값끼리만 서로 위치를 받음 ---
#ifndef GUIDY_GROUP_ID
#define GUIDY_GROUP_ID 0x47
#endif

// --- 나침반 ---
// 자편각 (한국은 서편 약 -8~-9°). 시연 장소 기준으로 NOAA 계산기에서 확인:
// https://www.ngdc.noaa.gov/geomag/calculators/magcalc.shtml
constexpr float DECLINATION_DEG = -8.5f;
// heading 필터 강도 (0~1, 작을수록 부드럽지만 느림)
constexpr float HEADING_FILTER_ALPHA = 0.3f;
// BNO085 를 기기에 붙인 방향 보정값의 기본값. 시리얼 명령 'n' 으로 현장 보정하면 NVS 에 저장된 값이 우선.
constexpr float DEFAULT_HEADING_OFFSET_DEG = 0.0f;
constexpr uint8_t BNO_ADDR_PRIMARY = 0x4A;
constexpr uint8_t BNO_ADDR_SECONDARY = 0x4B;

// --- BLE 비콘 도착 판정 (실측 후 조정. 시리얼 명령 'tNN' 으로 현장에서 바꿀 수 있음) ---
constexpr int BEACON_RSSI_THRESHOLD_DBM = -65;
constexpr uint32_t BEACON_HOLD_MS = 1000;  // 기준 이상이 1초 유지되면 도착 (2026-12-02 요청으로 2초→1초)

// --- LoRa (KR920) ---
constexpr float LORA_FREQ_MHZ = 922.1f;  // 922.1~923.3MHz 구간 (LoRaWAN KR920 기본 EIRP 14dBm 구간)
constexpr float LORA_BW_KHZ = 125.0f;
constexpr uint8_t LORA_SF = 9;
constexpr uint8_t LORA_CR = 5;  // 4/5
constexpr uint8_t LORA_SYNC_WORD = 0x12;  // private network
constexpr uint16_t LORA_PREAMBLE = 8;
// 안테나 단자 기준 목표 출력. 안테나 이득(~2dBi)을 더해 14dBm EIRP 를 넘지 않게 12dBm.
// 보드의 증폭기(FEM) 이득을 빼서 SX1262 설정값을 정함 (lora_link.cpp).
constexpr int8_t LORA_TARGET_DBM = 12;
constexpr uint32_t PEER_TX_INTERVAL_MS = 5000;
constexpr uint32_t PEER_TX_JITTER_MS = 1000;
// 송신 전 채널 감지(CAD). V4.3 보드는 수신 앞단 증폭기(LNA +23dB) 때문에 기본 감도로는 잡음을 신호로 오인해서
// 항상 "사용 중"이 나옴 (실물 2026-12-02: 55번 중 55번) → 검출 기준(detPeak)을 올리고,
// 그래도 연속으로 막히면 그냥 송신 (영원히 못 보내는 일 방지)
constexpr uint8_t LORA_CAD_DET_PEAK = 30;  // SX1262 SF9 권장값은 약 23. 클수록 둔감
constexpr uint8_t LORA_CAD_DET_MIN = 10;
constexpr uint8_t LORA_CAD_MAX_BUSY = 3;

// --- CrowPanel 갱신 주기 ---
constexpr uint32_t NAV_PERIOD_MS = 66;  // 약 15Hz
constexpr uint32_t STATUS_PERIOD_MS = 500;  // 비콘 RSSI 디버그 표시 갱신 주기이기도 함
constexpr uint32_t NAME_PERIOD_MS = 3000;
