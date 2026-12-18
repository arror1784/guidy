#pragma once
// Heltec 쪽 하드웨어 모듈 인터페이스
#include <Arduino.h>

#include "guidy_peer.h"

// ---------- BNO085 (방향) ----------
namespace imu {
bool begin();
bool poll();              // 새 방향 샘플이 들어왔으면 true
bool ok();                // 센서가 응답 중
float rawHeadingDeg();    // 장착 보정 전, 자북 기준
float magneticHeadingDeg();  // 장착 보정 후, 자북 기준
uint8_t accuracy();       // 0(미보정) ~ 3(높음)
void setMountOffset(float deg);
float mountOffset();
uint32_t recoveries();     // 자동 복구 횟수 (배선 접촉 불량 진단용)
bool isVirtual();          // 가상 IMU 빌드인지
void setVirtualHeading(float deg);  // 가상 IMU 방향 지정 (실제 센서 빌드에선 무시)
bool saveCalibration();    // 지금 보정값(DCD)을 BNO085 내부 플래시에 저장 → 다음 부팅 때 바로 씀
}  // namespace imu

// ---------- GNSS (L76K) ----------
namespace gnss {
void begin();
void poll();
bool hasFix();
void position(double &lat, double &lon);  // 멈춰 있을 땐 최근 평균
uint8_t satellites();
float hdop();               // 위치 정밀도 저하율 (작을수록 정확, 모르면 99)
uint8_t stableSamples();    // 멈춰 있는 동안 모은 평균 샘플 수 (1초에 1개, 최대 8)
uint8_t fixType();  // 0 없음, 1 2D, 2 3D(추정)
uint32_t bytesReceived();
uint32_t sentencesOk();      // 체크섬 통과한 NMEA 문장 수 (0 이면 모듈/배선/보레이트 문제)
uint32_t sentencesFailed();
uint32_t satellitesInView();
void setEcho(bool on);  // NMEA 원문을 USB 시리얼로 출력 (시리얼 'g')  // GSV 기준 하늘에 보이는 위성 수 (fix 전에도 나옴)
}  // namespace gnss

// ---------- BLE 비콘 스캔 ----------
namespace beacons {
constexpr uint8_t kMaxBeaconId = 8;
void begin();
void poll(uint32_t now);  // 수신 버퍼 비우고 도착 판정 갱신
bool arrived(uint8_t beaconId, uint32_t now);
bool hasSignal(uint8_t beaconId, uint32_t now);
float rssi(uint8_t beaconId);
void setThreshold(int dbm);                    // 전체 기본값 (목적지별 보정값도 지움)
int threshold();                               // 전체 기본값
void setThreshold(uint8_t beaconId, int dbm);  // 비콘 하나만 (목적지별 보정값)
int threshold(uint8_t beaconId);
void setLogging(bool on);  // 받은 광고를 시리얼에 출력 (RSSI 기준값 측정용)
}  // namespace beacons

// ---------- LoRa 일행 링크 ----------
namespace loralink {
bool begin(uint8_t groupId, uint8_t deviceId);
// 주기적으로 내 위치를 송신하고 수신 패킷을 처리. 받은 패킷이 있으면 true.
bool poll(uint32_t now, const guidy::PeerPacket &mine, guidy::PeerPacket &received, int16_t &rssi);
const char *femName();
bool txEnabled();
void printStats(uint32_t now);
}  // namespace loralink
