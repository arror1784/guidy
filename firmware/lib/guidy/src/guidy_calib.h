#pragma once
// 보정 계산 (하드웨어를 모르는 순수 로직, PC 테스트 대상)
//
//   [최초 1회] 나침반 센서 보정  : 정확도 3 이 holdMs 동안 유지되면 "저장해도 됨"  → BNO085 내부 플래시에 저장
//   [최초 1회] 북쪽(장착 방향)   : 기기 정면이 진북일 때의 raw 방향으로 보정값 계산 → NVS
//   [최초 1회] 비콘 도착 경계     : 경계 자리에서 몇 초 측정한 RSSI 중앙값 - 여유 → NVS (목적지별)
//   [켤 때마다] 나침반 깨우기     : 정확도 2 이상이 잠깐 유지될 때까지 8자로 돌리기 (화면 흐름 guidy_flow.h)
#include <stddef.h>
#include <stdint.h>

#include <algorithm>

#include "guidy_nav.h"

namespace guidy {

// 기기 정면이 진북을 향할 때 읽은 raw(자북, 장착 보정 전) 방향 → 장착 보정값
// 보정 후 자북 방향 = raw + offset 이 -편각(진북의 자북 기준 방향)이 되어야 함
inline float northOffset(float rawHeadingDeg, float declinationDeg) {
  return static_cast<float>(wrap180(-declinationDeg - rawHeadingDeg));
}

class CompassCalibrator {
 public:
  explicit CompassCalibrator(uint32_t holdMs = 2000) : hold_(holdMs) {}

  void start() {
    running_ = true;
    goodSince_ = 0;
    good_ = false;
    lastAcc_ = 0;
  }
  void stop() { running_ = false; }
  bool running() const { return running_; }

  // 정확도(0~3) 샘플마다 호출. 저장할 때가 되면 true (한 번만)
  bool update(uint8_t accuracy, uint32_t now) {
    if (!running_) return false;
    lastAcc_ = accuracy;
    if (accuracy < 3) {
      good_ = false;
      return false;
    }
    if (!good_) {
      good_ = true;
      goodSince_ = now;
    }
    if (now - goodSince_ >= hold_) {
      running_ = false;
      return true;
    }
    return false;
  }

  // 0~100: 정확도 0→75% 구간, 정확도 3 유지 시간이 나머지 25%
  uint8_t progress(uint32_t now) const {
    uint32_t p = lastAcc_ * 25u;
    if (good_ && hold_) {
      uint32_t held = now - goodSince_;
      p = 75 + (held >= hold_ ? 25 : held * 25 / hold_);
    }
    return static_cast<uint8_t>(p > 100 ? 100 : p);
  }

 private:
  uint32_t hold_;
  bool running_ = false;
  bool good_ = false;
  uint32_t goodSince_ = 0;
  uint8_t lastAcc_ = 0;
};

class BeaconCalibrator {
 public:
  static constexpr size_t kMaxSamples = 64;

  explicit BeaconCalibrator(uint32_t durationMs = 5000, size_t minSamples = 10, int marginDb = 3)
      : duration_(durationMs), minSamples_(minSamples), margin_(marginDb) {}

  void start(uint32_t now) {
    running_ = true;
    startedAt_ = now;
    n_ = 0;
  }
  void stop() { running_ = false; }
  bool running() const { return running_; }

  void add(float rssi) {
    if (running_ && n_ < kMaxSamples) samples_[n_++] = rssi;
  }

  // 측정 시간이 끝났는지 (끝나면 running 이 꺼짐)
  bool finished(uint32_t now) {
    if (running_ && elapsed(now) >= duration_) {
      running_ = false;
      return true;
    }
    return false;
  }

  uint8_t progress(uint32_t now) const {
    if (!running_) return 100;
    uint32_t e = elapsed(now);
    return static_cast<uint8_t>(e >= duration_ ? 100 : e * 100 / duration_);
  }

  size_t samples() const { return n_; }

  // 측정 결과 → 도착 기준값. 샘플이 모자라면 false
  // 중앙값 - 여유: 경계에 서 있어도 도착으로 잡히도록 약간 낮춤
  bool result(int &thresholdDbm, float &medianDbm) {
    if (n_ < minSamples_) return false;
    std::sort(samples_, samples_ + n_);
    medianDbm = samples_[n_ / 2];
    thresholdDbm = static_cast<int>(medianDbm >= 0 ? medianDbm + 0.5f : medianDbm - 0.5f) - margin_;
    return true;
  }

 private:
  // 시작 시각보다 앞선 now(같은 루프에서 먼저 잡아 둔 시각)는 0 으로 봄
  uint32_t elapsed(uint32_t now) const {
    uint32_t e = now - startedAt_;
    return e > 0x80000000u ? 0 : e;
  }

  uint32_t duration_;
  size_t minSamples_;
  int margin_;
  bool running_ = false;
  uint32_t startedAt_ = 0;
  float samples_[kMaxSamples] = {};
  size_t n_ = 0;
};

}  // namespace guidy
