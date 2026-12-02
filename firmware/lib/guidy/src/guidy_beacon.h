#pragma once
// BLE 비콘 광고 형식 (비콘 송신 / Heltec 스캔 공용)
//
// 광고 이름: "GUIDY-01" 같은 형식 (사람이 nRF Connect 앱 등으로 확인하기 쉬움)
// 제조사 데이터(Manufacturer Specific Data):
//   | 0xFF 0xFF (company id, 테스트용 예약값, 리틀엔디언) | 'G' | 'D' | version | beacon_id |
// 판정은 제조사 데이터로 함 (이름은 스캔 응답에 빠질 수 있어서).
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

namespace guidy {

constexpr uint16_t kBeaconCompanyId = 0xFFFF;
constexpr uint8_t kBeaconMagic0 = 'G';
constexpr uint8_t kBeaconMagic1 = 'D';
constexpr uint8_t kBeaconVersion = 1;
constexpr size_t kBeaconMfgSize = 6;

inline void encodeBeaconMfg(uint8_t beaconId, uint8_t out[kBeaconMfgSize]) {
  out[0] = kBeaconCompanyId & 0xFF;
  out[1] = kBeaconCompanyId >> 8;
  out[2] = kBeaconMagic0;
  out[3] = kBeaconMagic1;
  out[4] = kBeaconVersion;
  out[5] = beaconId;
}

inline bool parseBeaconMfg(const uint8_t *data, size_t len, uint8_t &beaconId) {
  if (len != kBeaconMfgSize) return false;
  if (data[0] != (kBeaconCompanyId & 0xFF) || data[1] != (kBeaconCompanyId >> 8)) return false;
  if (data[2] != kBeaconMagic0 || data[3] != kBeaconMagic1 || data[4] != kBeaconVersion) return false;
  beaconId = data[5];
  return true;
}

// "GUIDY-01" 형식 이름. out 은 9바이트 이상.
inline void beaconName(uint8_t beaconId, char *out, size_t cap) { snprintf(out, cap, "GUIDY-%02u", beaconId); }

}  // namespace guidy
