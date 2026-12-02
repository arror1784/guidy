#pragma once
// 항법 계산 (Heltec 쪽에서 사용). 각도는 모두 degree, 북=0 시계방향.
#include <math.h>

namespace guidy {

constexpr double kEarthRadiusM = 6371000.0;
constexpr double kDegToRad = M_PI / 180.0;
constexpr double kRadToDeg = 180.0 / M_PI;

// 한국 자편각(서편, 음수). 대전 부근 약 -8.5°. 시연 장소 값으로 바꿀 것 (NOAA WMM 계산기).
constexpr float kDefaultDeclinationDeg = -8.5f;

inline double wrap360(double a) {
  a = fmod(a, 360.0);
  if (a < 0) a += 360.0;
  return a;
}

inline double wrap180(double a) {
  a = wrap360(a);
  return a >= 180.0 ? a - 360.0 : a;
}

// 하버사인 거리 (m)
inline double distanceM(double lat1, double lon1, double lat2, double lon2) {
  double p1 = lat1 * kDegToRad, p2 = lat2 * kDegToRad;
  double dp = (lat2 - lat1) * kDegToRad, dl = (lon2 - lon1) * kDegToRad;
  double a = sin(dp / 2) * sin(dp / 2) + cos(p1) * cos(p2) * sin(dl / 2) * sin(dl / 2);
  return 2 * kEarthRadiusM * atan2(sqrt(a), sqrt(1 - a));
}

// 초기 방위각 (진북 기준, 0~360)
inline double bearingDeg(double lat1, double lon1, double lat2, double lon2) {
  double p1 = lat1 * kDegToRad, p2 = lat2 * kDegToRad;
  double dl = (lon2 - lon1) * kDegToRad;
  double y = sin(dl) * cos(p2);
  double x = cos(p1) * sin(p2) - sin(p1) * cos(p2) * cos(dl);
  return wrap360(atan2(y, x) * kRadToDeg);
}

// 자북 heading → 진북 heading
inline double trueHeading(double magneticHeading, double declinationDeg) {
  return wrap360(magneticHeading + declinationDeg);
}

// 화면 화살표 각도 (0 = 기기 정면, 시계방향)
inline double arrowAngle(double bearing, double heading) { return wrap360(bearing - heading); }

// 각도용 저역통과 필터. 359°→1° 처럼 0°를 지날 때 반대로 도는 문제를 막기 위해 차이를 ±180 로 접어서 더함.
class AngleFilter {
 public:
  explicit AngleFilter(float alpha) : alpha_(alpha) {}
  float update(float deg) {
    if (!init_) {
      value_ = static_cast<float>(wrap360(deg));
      init_ = true;
    } else {
      float diff = static_cast<float>(wrap180(deg - value_));
      value_ = static_cast<float>(wrap360(value_ + alpha_ * diff));
    }
    return value_;
  }
  float value() const { return value_; }
  void reset() { init_ = false; }

 private:
  float alpha_;
  float value_ = 0;
  bool init_ = false;
};

}  // namespace guidy
