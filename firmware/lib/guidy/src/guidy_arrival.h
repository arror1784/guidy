#pragma once
// BLE 비콘 RSSI 로 "도착" 판정
//   - RSSI 를 지수평균(EMA)으로 걸러서 한 번 튀는 값 무시
//   - 걸러진 값이 기준 이상인 상태가 holdMs 동안 이어지면 도착
//   - 기준 - hysteresis 아래로 떨어지거나 timeoutMs 동안 패킷이 없으면 해제
#include <stdint.h>

namespace guidy {

class ArrivalDetector {
 public:
  ArrivalDetector(int thresholdDbm, uint32_t holdMs, int hysteresisDb = 5, uint32_t timeoutMs = 5000,
                  float alpha = 0.25f)
      : threshold_(thresholdDbm), hold_(holdMs), hyst_(hysteresisDb), timeout_(timeoutMs), alpha_(alpha) {}

  // 비콘 광고 하나 받을 때마다 호출. 현재 도착 여부를 돌려줌.
  bool update(int rssi, uint32_t now) {
    filtered_ = has_ ? filtered_ + alpha_ * (rssi - filtered_) : static_cast<float>(rssi);
    has_ = true;
    lastSeen_ = now;
    if (arrived_) {
      if (filtered_ < threshold_ - hyst_) {
        arrived_ = false;
        aboveSince_ = 0;
        above_ = false;
      }
    } else if (filtered_ >= threshold_) {
      if (!above_) {
        above_ = true;
        aboveSince_ = now;
      }
      if (now - aboveSince_ >= hold_) arrived_ = true;
    } else {
      above_ = false;
    }
    return arrived_;
  }

  bool hasSignal(uint32_t now) const { return has_ && now - lastSeen_ < timeout_; }
  bool arrived(uint32_t now) const { return arrived_ && hasSignal(now); }
  float filteredRssi() const { return filtered_; }

  void setThreshold(int dbm) { threshold_ = dbm; }
  int threshold() const { return threshold_; }

  void reset() {
    has_ = arrived_ = above_ = false;
    filtered_ = 0;
  }

 private:
  int threshold_;
  uint32_t hold_;
  int hyst_;
  uint32_t timeout_;
  float alpha_;
  float filtered_ = 0;
  bool has_ = false;
  bool arrived_ = false;
  bool above_ = false;
  uint32_t aboveSince_ = 0;
  uint32_t lastSeen_ = 0;
};

}  // namespace guidy
