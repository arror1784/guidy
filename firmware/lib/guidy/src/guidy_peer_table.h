#pragma once
// LoRa 로 받은 일행 위치 목록
#include <stddef.h>
#include <stdint.h>

#include "guidy_peer.h"
#include "guidy_protocol.h"  // kMaxPeers

namespace guidy {

constexpr uint32_t kPeerStaleMs = 30000;  // 30초 이상 소식 없으면 "신호 끊김"

class PeerTable {
 public:
  struct Entry {
    uint8_t deviceId;
    uint8_t flags;
    int32_t latE7;
    int32_t lonE7;
    uint8_t battery;
    int16_t rssi;
    uint32_t lastSeen;
  };

  void upsert(const PeerPacket &p, int16_t rssi, uint32_t now) {
    Entry *e = findMutable(p.deviceId);
    if (!e) {
      if (count_ < kMaxPeers) {
        e = &entries_[count_++];
      } else {
        e = &entries_[0];  // 가장 오래 소식 없는 일행 자리에 덮어씀
        for (size_t i = 1; i < count_; i++)
          if (entries_[i].lastSeen < e->lastSeen) e = &entries_[i];
      }
    }
    e->deviceId = p.deviceId;
    e->flags = p.flags;
    e->latE7 = p.latE7;
    e->lonE7 = p.lonE7;
    e->battery = p.battery;
    e->rssi = rssi;
    e->lastSeen = now;
  }

  size_t count() const { return count_; }
  const Entry &at(size_t i) const { return entries_[i]; }

  const Entry *find(uint8_t deviceId) const {
    for (size_t i = 0; i < count_; i++)
      if (entries_[i].deviceId == deviceId) return &entries_[i];
    return nullptr;
  }

  uint8_t ageS(const Entry &e, uint32_t now) const {
    uint32_t s = (now - e.lastSeen) / 1000;
    return s > 255 ? 255 : static_cast<uint8_t>(s);
  }

  bool stale(const Entry &e, uint32_t now) const { return now - e.lastSeen > kPeerStaleMs; }

 private:
  Entry *findMutable(uint8_t deviceId) {
    for (size_t i = 0; i < count_; i++)
      if (entries_[i].deviceId == deviceId) return &entries_[i];
    return nullptr;
  }

  Entry entries_[kMaxPeers] = {};
  size_t count_ = 0;
};

}  // namespace guidy
