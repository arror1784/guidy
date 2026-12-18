#pragma once
// 최근 N개 GPS 좌표 평균 (멈춰 있을 때 좌표가 튀는 것 완화)
#include <stddef.h>

namespace guidy {

template <size_t N>
class GpsAverager {
 public:
  void add(double lat, double lon) {
    lat_[idx_] = lat;
    lon_[idx_] = lon;
    idx_ = (idx_ + 1) % N;
    if (count_ < N) count_++;
  }
  bool ready() const { return count_ > 0; }
  size_t count() const { return count_; }
  void get(double &lat, double &lon) const {
    double a = 0, b = 0;
    for (size_t i = 0; i < count_; i++) {
      a += lat_[i];
      b += lon_[i];
    }
    lat = a / count_;
    lon = b / count_;
  }
  void clear() { count_ = idx_ = 0; }

 private:
  double lat_[N] = {};
  double lon_[N] = {};
  size_t idx_ = 0;
  size_t count_ = 0;
};

}  // namespace guidy
