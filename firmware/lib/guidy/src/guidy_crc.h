#pragma once
#include <stddef.h>
#include <stdint.h>

namespace guidy {

// CRC-8/SMBUS (poly 0x07, init 0x00). XOR 체크섬보다 비트 오류 검출이 훨씬 강하고 비용은 거의 같음.
inline uint8_t crc8Update(uint8_t crc, uint8_t b) {
  crc ^= b;
  for (int i = 0; i < 8; i++) {
    crc = (crc & 0x80) ? static_cast<uint8_t>((crc << 1) ^ 0x07) : static_cast<uint8_t>(crc << 1);
  }
  return crc;
}

inline uint8_t crc8(const uint8_t *data, size_t len, uint8_t crc = 0) {
  for (size_t i = 0; i < len; i++) crc = crc8Update(crc, data[i]);
  return crc;
}

}  // namespace guidy
