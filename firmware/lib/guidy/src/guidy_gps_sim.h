#pragma once
// 가상 GPS: 실내 시연·개발용. 목표 쪽으로 사람 걷는 속도로 다가가다가 stopDistance 에서 멈춤.
#include <stdint.h>

#include "guidy_nav.h"

namespace guidy {

constexpr double kVirtualDestSpacingM = 80.0;

// (lat, lon) 에서 bearing 방향으로 dist 만큼 간 지점 (구면 공식)
inline void offsetPosition(double lat, double lon, double bearingDegIn, double distM, double &outLat,
                           double &outLon) {
  double d = distM / kEarthRadiusM;
  double b = bearingDegIn * kDegToRad;
  double p1 = lat * kDegToRad, l1 = lon * kDegToRad;
  double p2 = asin(sin(p1) * cos(d) + cos(p1) * sin(d) * cos(b));
  double l2 = l1 + atan2(sin(b) * sin(d) * cos(p1), cos(d) - sin(p1) * sin(p2));
  outLat = p2 * kRadToDeg;
  outLon = l2 * kRadToDeg;
}

// 좌표를 저장하지 않은 목적지용 가상 좌표: 기준점 주변 kVirtualDestSpacingM 거리, 목적지마다 120° 씩 다른 방향
inline void virtualDestination(double baseLat, double baseLon, int index, double &lat, double &lon) {
  offsetPosition(baseLat, baseLon, 45.0 + 120.0 * index, kVirtualDestSpacingM, lat, lon);
}

class GpsSim {
 public:
  explicit GpsSim(double speedMps = 1.2, double stopDistanceM = 3.0) : speed_(speedMps), stop_(stopDistanceM) {}

  // 목표에서 fromBearing 방향으로 distM 떨어진 곳에 놓음
  void startNear(double targetLat, double targetLon, double distM, double fromBearing) {
    offsetPosition(targetLat, targetLon, fromBearing, distM, lat_, lon_);
    placed_ = true;
  }

  bool placed() const { return placed_; }

  void update(uint32_t dtMs, bool hasTarget, double targetLat, double targetLon) {
    if (!placed_ || !hasTarget) return;
    double dist = distanceM(lat_, lon_, targetLat, targetLon);
    if (dist <= stop_) return;
    double step = speed_ * dtMs / 1000.0;
    if (dist - step < stop_) step = dist - stop_;
    offsetPosition(lat_, lon_, bearingDeg(lat_, lon_, targetLat, targetLon), step, lat_, lon_);
  }

  void position(double &lat, double &lon) const {
    lat = lat_;
    lon = lon_;
  }

 private:
  double speed_;
  double stop_;
  double lat_ = 0, lon_ = 0;
  bool placed_ = false;
};

}  // namespace guidy
