#pragma once
// 화살표 각도 -> 미리 돌려 둔 픽셀 그림 번호 (N방향). 경계 근처에서 떨리지 않도록 히스테리시스.
#include <stdint.h>

namespace guidy {

class ArrowFrame {
 public:
  // frames: 방향 수 (32 = 11.25° 간격), hysteresisDeci: 경계를 이만큼 더 넘어가야 바뀜 (0.1° 단위, 20 = 2°)
  explicit ArrowFrame(int frames = 32, int hysteresisDeci = 20) : frames_(frames), hyst_(hysteresisDeci * 10) {}

  // angleDeci: 0.1° 단위, 시계방향 + (범위 무관). 그릴 그림 번호(0 = 위쪽)를 돌려줌
  int update(int angleDeci) {
    // 내부는 0.01° 단위 (32방향이면 한 칸 = 1125 로 나누어떨어짐)
    long a = wrap(static_cast<long>(angleDeci) * 10);
    long step = 36000L / frames_;
    if (current_ >= 0) {
      long diff = wrapSigned(a - current_ * step);
      if (diff < 0) diff = -diff;
      if (diff <= step / 2 + hyst_) return current_;  // 아직 현재 칸 근처
    }
    current_ = static_cast<int>(((a + step / 2) / step) % frames_);
    return current_;
  }

  int current() const { return current_; }
  void reset() { current_ = -1; }

 private:
  static long wrap(long a) {
    a %= 36000L;
    return a < 0 ? a + 36000L : a;
  }
  static long wrapSigned(long a) {
    a = wrap(a);
    return a >= 18000L ? a - 36000L : a;
  }
  int frames_;
  long hyst_;
  int current_ = -1;
};

}  // namespace guidy
