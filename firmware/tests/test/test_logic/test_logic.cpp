#include <unity.h>
#include "guidy_arrival.h"
#include "guidy_gps_avg.h"
#include "guidy_navigator.h"
#include "guidy_peer_table.h"

using namespace guidy;

void setUp() {}
void tearDown() {}

// ---------- ArrivalDetector ----------

void test_arrival_requires_hold_time() {
  ArrivalDetector d(-65, 2000);
  uint32_t t = 0;
  for (; t < 1900; t += 100) TEST_ASSERT_FALSE(d.update(-55, t));
  for (; t <= 2200; t += 100) d.update(-55, t);
  TEST_ASSERT_TRUE(d.arrived(t));
}

void test_arrival_not_triggered_by_weak_signal() {
  ArrivalDetector d(-65, 2000);
  for (uint32_t t = 0; t < 10000; t += 100) d.update(-80, t);
  TEST_ASSERT_FALSE(d.arrived(10000));
}

void test_arrival_single_spike_is_filtered() {
  ArrivalDetector d(-65, 2000);
  uint32_t t = 0;
  for (; t < 3000; t += 100) d.update(-85, t);
  d.update(-40, t);  // 한 번 튄 값
  t += 100;
  for (; t < 6000; t += 100) d.update(-85, t);
  TEST_ASSERT_FALSE(d.arrived(t));
}

void test_arrival_hysteresis_and_leave() {
  ArrivalDetector d(-65, 1000);
  uint32_t t = 0;
  for (; t < 3000; t += 100) d.update(-55, t);
  TEST_ASSERT_TRUE(d.arrived(t));
  // 기준값 바로 아래(-67)는 히스테리시스 범위라 유지
  for (; t < 6000; t += 100) d.update(-67, t);
  TEST_ASSERT_TRUE(d.arrived(t));
  // 충분히 약해지면 해제
  for (; t < 10000; t += 100) d.update(-85, t);
  TEST_ASSERT_FALSE(d.arrived(t));
}

void test_arrival_times_out_without_packets() {
  ArrivalDetector d(-65, 1000);
  uint32_t t = 0;
  for (; t < 3000; t += 100) d.update(-55, t);
  TEST_ASSERT_TRUE(d.arrived(t));
  TEST_ASSERT_FALSE(d.arrived(t + 6000));
}

void test_arrival_reset() {
  ArrivalDetector d(-65, 1000);
  for (uint32_t t = 0; t < 3000; t += 100) d.update(-55, t);
  d.reset();
  TEST_ASSERT_FALSE(d.arrived(3000));
  TEST_ASSERT_FALSE(d.hasSignal(3000));
}

// ---------- GpsAverager ----------

void test_gps_average() {
  GpsAverager<4> g;
  TEST_ASSERT_FALSE(g.ready());
  g.add(36.0, 127.0);
  g.add(36.0002, 127.0002);
  TEST_ASSERT_TRUE(g.ready());
  double lat, lon;
  g.get(lat, lon);
  TEST_ASSERT_FLOAT_WITHIN(1e-7, 36.0001, lat);
  TEST_ASSERT_FLOAT_WITHIN(1e-7, 127.0001, lon);
  g.add(37.0, 128.0);
  g.add(37.0, 128.0);
  g.add(37.0, 128.0);
  g.add(37.0, 128.0);  // 오래된 값은 밀려남
  g.get(lat, lon);
  TEST_ASSERT_FLOAT_WITHIN(1e-7, 37.0, lat);
  g.clear();
  TEST_ASSERT_FALSE(g.ready());
}

// ---------- PeerTable ----------

static PeerPacket pkt(uint8_t dev, int32_t lat, int32_t lon, uint8_t flags = PEER_FLAG_GPS_FIX) {
  PeerPacket p{};
  p.groupId = 7;
  p.deviceId = dev;
  p.flags = flags;
  p.latE7 = lat;
  p.lonE7 = lon;
  return p;
}

void test_peer_table_upsert_and_age() {
  PeerTable t;
  t.upsert(pkt(5, 1, 2), -90, 1000);
  t.upsert(pkt(9, 3, 4), -80, 2000);
  t.upsert(pkt(5, 10, 20), -70, 4000);  // 갱신
  TEST_ASSERT_EQUAL(2, t.count());
  const PeerTable::Entry *e = t.find(5);
  TEST_ASSERT_NOT_NULL(e);
  TEST_ASSERT_EQUAL_INT32(10, e->latE7);
  TEST_ASSERT_EQUAL(-70, e->rssi);
  TEST_ASSERT_EQUAL(6, t.ageS(*e, 10000));
  TEST_ASSERT_FALSE(t.stale(*e, 10000));
  TEST_ASSERT_TRUE(t.stale(*e, 4000 + 30001));
}

void test_peer_table_full_replaces_oldest() {
  PeerTable t;
  for (uint8_t i = 0; i < kMaxPeers; i++) t.upsert(pkt(i + 1, 0, 0), -80, 1000 + i);
  t.upsert(pkt(100, 0, 0), -80, 5000);
  TEST_ASSERT_EQUAL(kMaxPeers, t.count());
  TEST_ASSERT_NULL(t.find(1));  // 가장 오래된 1번이 밀려남
  TEST_ASSERT_NOT_NULL(t.find(100));
}

void test_peer_table_age_saturates() {
  PeerTable t;
  t.upsert(pkt(1, 0, 0), -80, 0);
  TEST_ASSERT_EQUAL(255, t.ageS(*t.find(1), 1000000));
}

// ---------- Navigator ----------

void test_nav_points_to_target_relative_to_heading() {
  NavInput in{};
  in.mode = MODE_DESTINATION;
  in.targetId = 2;
  in.hasFix = true;
  in.myLat = 36.0;
  in.myLon = 127.0;
  in.hasTarget = true;
  in.targetLat = 36.0;
  in.targetLon = 127.001;  // 정동쪽 약 90m
  in.headingDeg = 90.0;    // 나도 동쪽을 봄
  in.headingOk = true;
  NavPayload out = computeNav(in);
  TEST_ASSERT_EQUAL(MODE_DESTINATION, out.mode);
  TEST_ASSERT_EQUAL(2, out.targetId);
  TEST_ASSERT_INT_WITHIN(5, 0, out.relAngleDeci);
  TEST_ASSERT_INT_WITHIN(2, 90, out.distanceM);
  TEST_ASSERT_TRUE(out.flags & NAV_FLAG_GPS_FIX);
  TEST_ASSERT_TRUE(out.flags & NAV_FLAG_HEADING_OK);
  TEST_ASSERT_FALSE(out.flags & NAV_FLAG_ARRIVED);
}

void test_nav_relative_angle_is_signed_minus180_to_180() {
  NavInput in{};
  in.hasFix = true;
  in.myLat = 36.0;
  in.myLon = 127.0;
  in.hasTarget = true;
  in.targetLat = 36.001;  // 북쪽
  in.targetLon = 127.0;
  in.headingDeg = 90.0;  // 동쪽을 봄 → 목표는 왼쪽 90°
  NavPayload out = computeNav(in);
  TEST_ASSERT_INT_WITHIN(5, -900, out.relAngleDeci);
}

void test_nav_without_fix_points_north_with_unknown_distance() {
  NavInput in{};
  in.hasFix = false;
  in.hasTarget = true;
  in.headingDeg = 45.0;
  NavPayload out = computeNav(in);
  TEST_ASSERT_EQUAL_UINT16(kDistanceUnknown, out.distanceM);
  TEST_ASSERT_INT_WITHIN(1, -450, out.relAngleDeci);  // 북쪽 = 왼쪽 45°
  TEST_ASSERT_FALSE(out.flags & NAV_FLAG_GPS_FIX);
}

void test_nav_distance_saturates_and_flags_pass_through() {
  NavInput in{};
  in.hasFix = true;
  in.myLat = 36.0;
  in.myLon = 127.0;
  in.hasTarget = true;
  in.targetLat = 37.0;  // 약 111km
  in.targetLon = 127.0;
  in.arrived = true;
  in.targetStale = true;
  NavPayload out = computeNav(in);
  TEST_ASSERT_EQUAL_UINT16(kDistanceUnknown - 1, out.distanceM);
  TEST_ASSERT_TRUE(out.flags & NAV_FLAG_ARRIVED);
  TEST_ASSERT_TRUE(out.flags & NAV_FLAG_TARGET_STALE);
}

int main(int, char **) {
  UNITY_BEGIN();
  RUN_TEST(test_arrival_requires_hold_time);
  RUN_TEST(test_arrival_not_triggered_by_weak_signal);
  RUN_TEST(test_arrival_single_spike_is_filtered);
  RUN_TEST(test_arrival_hysteresis_and_leave);
  RUN_TEST(test_arrival_times_out_without_packets);
  RUN_TEST(test_arrival_reset);
  RUN_TEST(test_gps_average);
  RUN_TEST(test_peer_table_upsert_and_age);
  RUN_TEST(test_peer_table_full_replaces_oldest);
  RUN_TEST(test_peer_table_age_saturates);
  RUN_TEST(test_nav_points_to_target_relative_to_heading);
  RUN_TEST(test_nav_relative_angle_is_signed_minus180_to_180);
  RUN_TEST(test_nav_without_fix_points_north_with_unknown_distance);
  RUN_TEST(test_nav_distance_saturates_and_flags_pass_through);
  return UNITY_END();
}
