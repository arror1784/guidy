#pragma once
// LoRa 일행 위치 패킷 (16바이트, 리틀엔디언 명시 직렬화)
//
//   byte  0      1       2    3      4..7               8..11              12       13..14     15
//        group  device  seq  flags  lat(int32, 도x1e7) lon(int32, 도x1e7) battery  reserved=0 crc8
#include <stddef.h>
#include <stdint.h>

#include "guidy_crc.h"

namespace guidy {

constexpr size_t kPeerPacketSize = 16;

enum PeerFlags : uint8_t {
  PEER_FLAG_GPS_FIX = 1 << 0,
};

struct PeerPacket {
  uint8_t groupId;
  uint8_t deviceId;
  uint8_t seq;
  uint8_t flags;
  int32_t latE7;
  int32_t lonE7;
  uint8_t battery;
};

namespace detail {
inline void putI32(uint8_t *p, int32_t v) {
  uint32_t u = static_cast<uint32_t>(v);
  p[0] = u & 0xFF;
  p[1] = (u >> 8) & 0xFF;
  p[2] = (u >> 16) & 0xFF;
  p[3] = (u >> 24) & 0xFF;
}
inline int32_t getI32(const uint8_t *p) {
  uint32_t u = static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
               (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
  return static_cast<int32_t>(u);
}
}  // namespace detail

inline void encodePeer(const PeerPacket &p, uint8_t out[kPeerPacketSize]) {
  out[0] = p.groupId;
  out[1] = p.deviceId;
  out[2] = p.seq;
  out[3] = p.flags;
  detail::putI32(out + 4, p.latE7);
  detail::putI32(out + 8, p.lonE7);
  out[12] = p.battery;
  out[13] = 0;
  out[14] = 0;
  out[15] = crc8(out, 15);
}

inline bool decodePeer(const uint8_t *buf, size_t len, PeerPacket &out) {
  if (len != kPeerPacketSize) return false;
  if (crc8(buf, 15) != buf[15]) return false;
  out.groupId = buf[0];
  out.deviceId = buf[1];
  out.seq = buf[2];
  out.flags = buf[3];
  out.latE7 = detail::getI32(buf + 4);
  out.lonE7 = detail::getI32(buf + 8);
  out.battery = buf[12];
  return true;
}

}  // namespace guidy
