#include <unity.h>
#include "guidy_gps_sim.h"
#include "guidy_nav.h"

using namespace guidy;

void setUp() {}
void tearDown() {}

void test_offset_position_roundtrip() {
  double lat, lon;
  offsetPosition(36.35, 127.38, 90.0, 100.0, lat, lon);
  TEST_ASSERT_FLOAT_WITHIN(0.5, 100.0, distanceM(36.35, 127.38, lat, lon));
  TEST_ASSERT_FLOAT_WITHIN(0.5, 90.0, bearingDeg(36.35, 127.38, lat, lon));
  offsetPosition(36.35, 127.38, 225.0, 40.0, lat, lon);
  TEST_ASSERT_FLOAT_WITHIN(0.3, 40.0, distanceM(36.35, 127.38, lat, lon));
  TEST_ASSERT_FLOAT_WITHIN(0.5, 225.0, bearingDeg(36.35, 127.38, lat, lon));
}

void test_start_near_places_sim_at_distance_from_target() {
  GpsSim sim;
  sim.startNear(36.35, 127.38, 40.0, 200.0);
  double lat, lon;
  sim.position(lat, lon);
  TEST_ASSERT_FLOAT_WITHIN(0.3, 40.0, distanceM(lat, lon, 36.35, 127.38));
  // 시작점은 목표에서 200° 방향 → 목표는 시작점에서 20° 방향
  TEST_ASSERT_FLOAT_WITHIN(0.5, 20.0, bearingDeg(lat, lon, 36.35, 127.38));
}

void test_walks_toward_target_at_speed() {
  GpsSim sim(1.2, 3.0);
  sim.startNear(36.35, 127.38, 40.0, 180.0);
  for (int i = 0; i < 10; i++) sim.update(1000, true, 36.35, 127.38);  // 10초
  double lat, lon;
  sim.position(lat, lon);
  TEST_ASSERT_FLOAT_WITHIN(0.3, 28.0, distanceM(lat, lon, 36.35, 127.38));
}

void test_stops_at_stop_distance() {
  GpsSim sim(1.2, 3.0);
  sim.startNear(36.35, 127.38, 10.0, 0.0);
  for (int i = 0; i < 100; i++) sim.update(500, true, 36.35, 127.38);
  double lat, lon;
  sim.position(lat, lon);
  TEST_ASSERT_FLOAT_WITHIN(0.05, 3.0, distanceM(lat, lon, 36.35, 127.38));
}

void test_no_target_stays_put() {
  GpsSim sim;
  sim.startNear(36.35, 127.38, 40.0, 90.0);
  double a, b, c, d;
  sim.position(a, b);
  sim.update(5000, false, 0, 0);
  sim.position(c, d);
  TEST_ASSERT_FLOAT_WITHIN(1e-9, a, c);
  TEST_ASSERT_FLOAT_WITHIN(1e-9, b, d);
}

void test_changing_target_continues_from_current_position() {
  GpsSim sim(1.2, 3.0);
  sim.startNear(36.35, 127.38, 40.0, 180.0);
  for (int i = 0; i < 5; i++) sim.update(1000, true, 36.35, 127.38);
  double lat0, lon0;
  sim.position(lat0, lon0);
  double tLat, tLon;
  offsetPosition(36.35, 127.38, 90.0, 80.0, tLat, tLon);
  double before = distanceM(lat0, lon0, tLat, tLon);
  for (int i = 0; i < 5; i++) sim.update(1000, true, tLat, tLon);
  double lat1, lon1;
  sim.position(lat1, lon1);
  TEST_ASSERT_FLOAT_WITHIN(0.3, before - 6.0, distanceM(lat1, lon1, tLat, tLon));
}

void test_virtual_destination_spacing() {
  double lat, lon;
  virtualDestination(36.35, 127.38, 0, lat, lon);
  double d0 = distanceM(36.35, 127.38, lat, lon);
  virtualDestination(36.35, 127.38, 1, lat, lon);
  double d1 = distanceM(36.35, 127.38, lat, lon);
  TEST_ASSERT_FLOAT_WITHIN(0.5, kVirtualDestSpacingM, d0);
  TEST_ASSERT_FLOAT_WITHIN(0.5, kVirtualDestSpacingM, d1);
}

int main(int, char **) {
  UNITY_BEGIN();
  RUN_TEST(test_offset_position_roundtrip);
  RUN_TEST(test_start_near_places_sim_at_distance_from_target);
  RUN_TEST(test_walks_toward_target_at_speed);
  RUN_TEST(test_stops_at_stop_distance);
  RUN_TEST(test_no_target_stays_put);
  RUN_TEST(test_changing_target_continues_from_current_position);
  RUN_TEST(test_virtual_destination_spacing);
  return UNITY_END();
}
