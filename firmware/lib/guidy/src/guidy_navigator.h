#pragma once
// 센서 값 → CrowPanel 로 보낼 NAV 메시지
#include <stdint.h>

#include "guidy_nav.h"
#include "guidy_protocol.h"

namespace guidy {

constexpr uint16_t kDistanceUnknown = 0xFFFF;

struct NavInput {
  uint8_t mode;
  uint8_t targetId;
  bool hasFix;
  double myLat, myLon;
  bool hasTarget;  // 목표 좌표가 있음 (목적지 좌표 저장됨 / 일행 위치 수신함)
  double targetLat, targetLon;
  double headingDeg;  // 진북 기준 heading
  bool headingOk;
  bool arrived;
  bool targetStale;
};

inline NavPayload computeNav(const NavInput &in) {
  NavPayload out{};
  out.mode = in.mode;
  out.targetId = in.targetId;

  double arrow;
  if (in.hasFix && in.hasTarget) {
    double bearing = bearingDeg(in.myLat, in.myLon, in.targetLat, in.targetLon);
    arrow = arrowAngle(bearing, in.headingDeg);
    double d = distanceM(in.myLat, in.myLon, in.targetLat, in.targetLon);
    out.distanceM = d >= kDistanceUnknown - 1 ? kDistanceUnknown - 1 : static_cast<uint16_t>(d + 0.5);
  } else {
    arrow = arrowAngle(0.0, in.headingDeg);  // 위치를 모르면 북쪽을 가리키는 일반 나침반
    out.distanceM = kDistanceUnknown;
  }
  out.relAngleDeci = static_cast<int16_t>(wrap180(arrow) * 10.0);

  if (in.hasFix) out.flags |= NAV_FLAG_GPS_FIX;
  if (in.headingOk) out.flags |= NAV_FLAG_HEADING_OK;
  if (in.arrived) out.flags |= NAV_FLAG_ARRIVED;
  if (in.targetStale) out.flags |= NAV_FLAG_TARGET_STALE;
  return out;
}

}  // namespace guidy
