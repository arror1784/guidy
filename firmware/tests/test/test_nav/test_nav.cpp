#include <unity.h>
#include "guidy_nav.h"
#include "guidy_peer.h"

using namespace guidy;

void setUp() {}
void tearDown() {}

void test_distance_seoul_to_busan() {
  // 서울시청(37.5665,126.9780) → 부산시청(35.1796,129.0756) 약 325km
  double d = distanceM(37.5665, 126.9780, 35.1796, 129.0756);
  TEST_ASSERT_FLOAT_WITHIN(2000.0, 325000.0, d);
}

void test_distance_short_100m_north() {
  // 위도 0.0009° ≈ 100m
  double d = distanceM(36.0, 127.0, 36.0009, 127.0);
  TEST_ASSERT_FLOAT_WITHIN(1.0, 100.0, d);
}

void test_bearing_cardinal() {
  TEST_ASSERT_FLOAT_WITHIN(0.5, 0.0, bearingDeg(36.0, 127.0, 36.01, 127.0));
  TEST_ASSERT_FLOAT_WITHIN(0.5, 90.0, bearingDeg(36.0, 127.0, 36.0, 127.01));
  TEST_ASSERT_FLOAT_WITHIN(0.5, 180.0, bearingDeg(36.01, 127.0, 36.0, 127.0));
  TEST_ASSERT_FLOAT_WITHIN(0.5, 270.0, bearingDeg(36.0, 127.01, 36.0, 127.0));
}

void test_wrap360() {
  TEST_ASSERT_FLOAT_WITHIN(1e-6, 10.0, wrap360(370.0));
  TEST_ASSERT_FLOAT_WITHIN(1e-6, 350.0, wrap360(-10.0));
  TEST_ASSERT_FLOAT_WITHIN(1e-6, 0.0, wrap360(360.0));
}

void test_wrap180() {
  TEST_ASSERT_FLOAT_WITHIN(1e-6, -170.0, wrap180(190.0));
  TEST_ASSERT_FLOAT_WITHIN(1e-6, 170.0, wrap180(-190.0));
  TEST_ASSERT_FLOAT_WITHIN(1e-6, 0.0, wrap180(360.0));
}

void test_true_heading_applies_declination() {
  // 한국: 자편각 약 -8.5° (서편) → 진북 heading = 자북 heading + 편각
  TEST_ASSERT_FLOAT_WITHIN(1e-6, 351.5, trueHeading(0.0, -8.5));
  TEST_ASSERT_FLOAT_WITHIN(1e-6, 81.5, trueHeading(90.0, -8.5));
}

void test_arrow_angle() {
  // 목적지 방위 90°, 내가 90° 를 보면 화살표는 정면(0)
  TEST_ASSERT_FLOAT_WITHIN(1e-6, 0.0, arrowAngle(90.0, 90.0));
  // 목적지 방위 0°, 내가 90°(동쪽)를 보면 화살표는 왼쪽(270)
  TEST_ASSERT_FLOAT_WITHIN(1e-6, 270.0, arrowAngle(0.0, 90.0));
  TEST_ASSERT_FLOAT_WITHIN(1e-6, 10.0, arrowAngle(5.0, 355.0));
}

void test_angle_filter_crosses_zero() {
  // 359° 와 1° 사이 저역통과 필터가 180° 로 튀지 않아야 함
  AngleFilter f(0.5f);
  f.update(359.0f);
  float v = f.update(1.0f);
  TEST_ASSERT_TRUE(v > 359.0f - 0.01f || v < 1.0f + 0.01f);
  TEST_ASSERT_FLOAT_WITHIN(0.01, 0.0, wrap180(v));
}

void test_angle_filter_converges() {
  AngleFilter f(0.3f);
  f.update(10.0f);
  float v = 0;
  for (int i = 0; i < 50; i++) v = f.update(100.0f);
  TEST_ASSERT_FLOAT_WITHIN(0.1, 100.0, v);
}

void test_peer_packet_roundtrip() {
  PeerPacket p{};
  p.groupId = 0x42;
  p.deviceId = 3;
  p.seq = 200;
  p.flags = PEER_FLAG_GPS_FIX;
  p.latE7 = 365043210;   // 36.5043210
  p.lonE7 = 1273456789;  // 127.3456789
  p.battery = 87;

  uint8_t buf[kPeerPacketSize];
  TEST_ASSERT_EQUAL(16, kPeerPacketSize);
  encodePeer(p, buf);

  PeerPacket got{};
  TEST_ASSERT_TRUE(decodePeer(buf, sizeof(buf), got));
  TEST_ASSERT_EQUAL_HEX8(0x42, got.groupId);
  TEST_ASSERT_EQUAL(3, got.deviceId);
  TEST_ASSERT_EQUAL(200, got.seq);
  TEST_ASSERT_EQUAL(PEER_FLAG_GPS_FIX, got.flags);
  TEST_ASSERT_EQUAL_INT32(365043210, got.latE7);
  TEST_ASSERT_EQUAL_INT32(1273456789, got.lonE7);
  TEST_ASSERT_EQUAL(87, got.battery);
}

void test_peer_packet_negative_coords() {
  PeerPacket p{};
  p.latE7 = -337000000;
  p.lonE7 = -1512000000;
  uint8_t buf[kPeerPacketSize];
  encodePeer(p, buf);
  PeerPacket got{};
  TEST_ASSERT_TRUE(decodePeer(buf, sizeof(buf), got));
  TEST_ASSERT_EQUAL_INT32(-337000000, got.latE7);
  TEST_ASSERT_EQUAL_INT32(-1512000000, got.lonE7);
}

void test_peer_packet_rejects_corruption_and_length() {
  PeerPacket p{};
  p.groupId = 1;
  uint8_t buf[kPeerPacketSize];
  encodePeer(p, buf);
  PeerPacket got{};
  TEST_ASSERT_FALSE(decodePeer(buf, sizeof(buf) - 1, got));
  buf[5] ^= 0x01;
  TEST_ASSERT_FALSE(decodePeer(buf, sizeof(buf), got));
}

int main(int, char **) {
  UNITY_BEGIN();
  RUN_TEST(test_distance_seoul_to_busan);
  RUN_TEST(test_distance_short_100m_north);
  RUN_TEST(test_bearing_cardinal);
  RUN_TEST(test_wrap360);
  RUN_TEST(test_wrap180);
  RUN_TEST(test_true_heading_applies_declination);
  RUN_TEST(test_arrow_angle);
  RUN_TEST(test_angle_filter_crosses_zero);
  RUN_TEST(test_angle_filter_converges);
  RUN_TEST(test_peer_packet_roundtrip);
  RUN_TEST(test_peer_packet_negative_coords);
  RUN_TEST(test_peer_packet_rejects_corruption_and_length);
  return UNITY_END();
}
