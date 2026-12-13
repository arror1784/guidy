#include <unity.h>

#include "guidy_calib.h"

using namespace guidy;

void setUp() {}
void tearDown() {}

void test_north_offset_makes_true_heading_zero() {
  // raw 30° 일 때 정면이 진북 → 보정 후 자북 방향은 8.5°(= -편각) 이어야 함
  float off = northOffset(30.0f, -8.5f);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, -21.5f, off);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 8.5f, static_cast<float>(wrap360(30.0f + off)));
  // 경계: 결과는 -180~180
  off = northOffset(200.0f, -8.5f);
  TEST_ASSERT_TRUE(off >= -180.0f && off < 180.0f);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 8.5f, static_cast<float>(wrap360(200.0f + off)));
}

void test_compass_needs_accuracy3_held() {
  CompassCalibrator c(2000);
  TEST_ASSERT_FALSE(c.update(3, 0));  // 시작 전에는 무시
  c.start();
  TEST_ASSERT_FALSE(c.update(1, 100));
  TEST_ASSERT_EQUAL(25, c.progress(100));
  TEST_ASSERT_FALSE(c.update(3, 200));
  TEST_ASSERT_EQUAL(75, c.progress(200));
  TEST_ASSERT_FALSE(c.update(3, 1200));
  TEST_ASSERT_EQUAL(87, c.progress(1200));
  TEST_ASSERT_FALSE(c.update(2, 1300));  // 떨어지면 처음부터
  TEST_ASSERT_FALSE(c.update(3, 1400));
  TEST_ASSERT_FALSE(c.update(3, 3300));
  TEST_ASSERT_TRUE(c.update(3, 3400));  // 2초 유지
  TEST_ASSERT_FALSE(c.running());
  TEST_ASSERT_FALSE(c.update(3, 3500));  // 한 번만
}

void test_beacon_median_minus_margin() {
  BeaconCalibrator b(5000, 10, 3);
  b.start(0);
  const float v[] = {-60, -62, -58, -61, -90, -59, -60, -61, -40, -60, -62};
  for (float x : v) b.add(x);
  TEST_ASSERT_FALSE(b.finished(4999));
  TEST_ASSERT_TRUE(b.running());
  TEST_ASSERT_EQUAL(100 * 2500 / 5000, b.progress(2500));
  TEST_ASSERT_TRUE(b.finished(5000));
  TEST_ASSERT_FALSE(b.finished(5100));  // 한 번만
  int thr;
  float med;
  TEST_ASSERT_TRUE(b.result(thr, med));  // 튀는 값(-90, -40)은 중앙값에 영향 없음
  TEST_ASSERT_FLOAT_WITHIN(0.01f, -60.0f, med);
  TEST_ASSERT_EQUAL(-63, thr);
}

void test_beacon_too_few_samples_fails() {
  BeaconCalibrator b(5000, 10, 3);
  b.start(0);
  for (int i = 0; i < 9; i++) b.add(-60);
  b.finished(6000);
  int thr;
  float med;
  TEST_ASSERT_FALSE(b.result(thr, med));
}

void test_beacon_start_after_now_is_not_finished() {
  BeaconCalibrator b(5000);
  b.start(1000);
  TEST_ASSERT_FALSE(b.finished(990));  // 같은 루프에서 먼저 잡아 둔 시각
  TEST_ASSERT_EQUAL(0, b.progress(990));
}

void test_beacon_ignores_samples_when_not_running() {
  BeaconCalibrator b;
  b.add(-50);
  TEST_ASSERT_EQUAL(0, b.samples());
  b.start(0);
  for (size_t i = 0; i < BeaconCalibrator::kMaxSamples + 10; i++) b.add(-50);
  TEST_ASSERT_EQUAL(BeaconCalibrator::kMaxSamples, b.samples());
}

int main(int, char **) {
  UNITY_BEGIN();
  RUN_TEST(test_north_offset_makes_true_heading_zero);
  RUN_TEST(test_compass_needs_accuracy3_held);
  RUN_TEST(test_beacon_median_minus_margin);
  RUN_TEST(test_beacon_too_few_samples_fails);
  RUN_TEST(test_beacon_start_after_now_is_not_finished);
  RUN_TEST(test_beacon_ignores_samples_when_not_running);
  return UNITY_END();
}
