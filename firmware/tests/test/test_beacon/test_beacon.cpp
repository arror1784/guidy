#include <unity.h>
#include <string.h>
#include "guidy_beacon.h"

using namespace guidy;

void setUp() {}
void tearDown() {}

void test_beacon_roundtrip() {
  uint8_t buf[kBeaconMfgSize];
  encodeBeaconMfg(3, buf);
  uint8_t id = 0;
  TEST_ASSERT_TRUE(parseBeaconMfg(buf, sizeof(buf), id));
  TEST_ASSERT_EQUAL(3, id);
}

void test_beacon_rejects_foreign_devices() {
  // 애플 iBeacon 제조사 데이터 앞부분 (company 0x004C)
  const uint8_t apple[] = {0x4C, 0x00, 0x02, 0x15, 0x00, 0x01};
  uint8_t id = 0;
  TEST_ASSERT_FALSE(parseBeaconMfg(apple, sizeof(apple), id));
  uint8_t buf[kBeaconMfgSize];
  encodeBeaconMfg(1, buf);
  TEST_ASSERT_FALSE(parseBeaconMfg(buf, sizeof(buf) - 1, id));
  buf[4] = 99;  // 다른 버전
  TEST_ASSERT_FALSE(parseBeaconMfg(buf, sizeof(buf), id));
}

void test_beacon_name() {
  char name[16];
  beaconName(1, name, sizeof(name));
  TEST_ASSERT_EQUAL_STRING("GUIDY-01", name);
}

int main(int, char **) {
  UNITY_BEGIN();
  RUN_TEST(test_beacon_roundtrip);
  RUN_TEST(test_beacon_rejects_foreign_devices);
  RUN_TEST(test_beacon_name);
  return UNITY_END();
}
