#include <unity.h>
#include <string.h>
#include "guidy_protocol.h"

using namespace guidy;

void setUp() {}
void tearDown() {}

static void feedAll(FrameParser &p, const uint8_t *buf, size_t n, int *frames) {
  for (size_t i = 0; i < n; i++) {
    if (p.feed(buf[i])) (*frames)++;
  }
}

void test_crc8_known_vector() {
  // CRC-8/SMBUS (poly 0x07, init 0x00) of "123456789" = 0xF4
  const uint8_t s[] = {'1', '2', '3', '4', '5', '6', '7', '8', '9'};
  TEST_ASSERT_EQUAL_HEX8(0xF4, crc8(s, sizeof(s)));
}

void test_encode_layout() {
  const uint8_t payload[] = {0x10, 0x20, 0x30};
  uint8_t out[16];
  size_t n = encodeFrame(MSG_NAV, payload, sizeof(payload), out, sizeof(out));
  TEST_ASSERT_EQUAL(3 + 4 + 1, n);
  TEST_ASSERT_EQUAL_HEX8(0xAA, out[0]);
  TEST_ASSERT_EQUAL_HEX8(0x55, out[1]);
  TEST_ASSERT_EQUAL_HEX8(MSG_NAV, out[2]);
  TEST_ASSERT_EQUAL(3, out[3]);
  TEST_ASSERT_EQUAL_MEMORY(payload, out + 4, 3);
  TEST_ASSERT_EQUAL_HEX8(crc8(out + 2, 2 + 3), out[7]);
}

void test_encode_rejects_small_buffer_and_big_payload() {
  uint8_t payload[kMaxPayload + 1] = {0};
  uint8_t out[kMaxFrame];
  TEST_ASSERT_EQUAL(0, encodeFrame(MSG_NAV, payload, 4, out, 7));
  TEST_ASSERT_EQUAL(0, encodeFrame(MSG_NAV, payload, kMaxPayload + 1, out, sizeof(out) + 8));
}

void test_roundtrip_nav_struct() {
  NavPayload nav{};
  nav.mode = MODE_DESTINATION;
  nav.targetId = 2;
  nav.relAngleDeci = -1234;
  nav.distanceM = 4321;
  nav.flags = NAV_FLAG_ARRIVED | NAV_FLAG_GPS_FIX;

  uint8_t out[kMaxFrame];
  size_t n = encodeMessage(MSG_NAV, nav, out, sizeof(out));
  TEST_ASSERT_TRUE(n > 0);

  FrameParser p;
  int frames = 0;
  feedAll(p, out, n, &frames);
  TEST_ASSERT_EQUAL(1, frames);
  TEST_ASSERT_EQUAL_HEX8(MSG_NAV, p.type());

  NavPayload got{};
  TEST_ASSERT_TRUE(p.payloadAs(got));
  TEST_ASSERT_EQUAL(MODE_DESTINATION, got.mode);
  TEST_ASSERT_EQUAL(2, got.targetId);
  TEST_ASSERT_EQUAL(-1234, got.relAngleDeci);
  TEST_ASSERT_EQUAL(4321, got.distanceM);
  TEST_ASSERT_EQUAL(NAV_FLAG_ARRIVED | NAV_FLAG_GPS_FIX, got.flags);
}

void test_payloadAs_rejects_wrong_size() {
  StatusPayload st{};
  uint8_t out[kMaxFrame];
  size_t n = encodeMessage(MSG_STATUS, st, out, sizeof(out));
  FrameParser p;
  int frames = 0;
  feedAll(p, out, n, &frames);
  TEST_ASSERT_EQUAL(1, frames);
  NavPayload wrong{};
  TEST_ASSERT_FALSE(p.payloadAs(wrong));
}

void test_skips_boot_garbage_then_parses() {
  // ESP32 ROM 부트 로그 흉내 + 가짜 시작 바이트
  const char *junk = "ESP-ROM:esp32s3-20210327\r\nrst:0x1 (POWERON)\xAA\x55\x01\x09garbage";
  uint8_t buf[256];
  size_t j = strlen(junk);
  memcpy(buf, junk, j);
  InputPayload in{};
  in.event = INPUT_ROTATE_CW;
  size_t n = encodeMessage(MSG_INPUT, in, buf + j, sizeof(buf) - j);

  FrameParser p;
  int frames = 0;
  feedAll(p, buf, j + n, &frames);
  TEST_ASSERT_EQUAL(1, frames);
  TEST_ASSERT_EQUAL_HEX8(MSG_INPUT, p.type());
}

void test_bad_crc_is_counted_and_dropped() {
  const uint8_t payload[] = {1, 2, 3};
  uint8_t out[16];
  size_t n = encodeFrame(MSG_STATUS, payload, 3, out, sizeof(out));
  out[n - 1] ^= 0xFF;
  FrameParser p;
  int frames = 0;
  feedAll(p, out, n, &frames);
  TEST_ASSERT_EQUAL(0, frames);
  TEST_ASSERT_EQUAL(1, p.crcErrors());
}

void test_oversized_len_resyncs() {
  // LEN 이 최대값을 넘으면 즉시 버리고, 뒤따르는 정상 프레임은 받아야 함
  uint8_t buf[64] = {0xAA, 0x55, MSG_NAV, 0xFF};
  const uint8_t payload[] = {7};
  size_t n = encodeFrame(MSG_NAME, payload, 1, buf + 4, sizeof(buf) - 4);
  FrameParser p;
  int frames = 0;
  feedAll(p, buf, 4 + n, &frames);
  TEST_ASSERT_EQUAL(1, frames);
  TEST_ASSERT_EQUAL_HEX8(MSG_NAME, p.type());
}

void test_double_sof_prefix() {
  // 0xAA 0xAA 0x55 ... 도 프레임으로 인식해야 함
  const uint8_t payload[] = {9, 9};
  uint8_t buf[32] = {0xAA};
  size_t n = encodeFrame(MSG_NAV, payload, 2, buf + 1, sizeof(buf) - 1);
  FrameParser p;
  int frames = 0;
  feedAll(p, buf, n + 1, &frames);
  TEST_ASSERT_EQUAL(1, frames);
}

void test_back_to_back_frames() {
  uint8_t buf[64];
  const uint8_t a[] = {1};
  const uint8_t b[] = {2, 3};
  size_t n1 = encodeFrame(MSG_NAV, a, 1, buf, sizeof(buf));
  size_t n2 = encodeFrame(MSG_STATUS, b, 2, buf + n1, sizeof(buf) - n1);
  FrameParser p;
  int frames = 0;
  uint8_t types[2] = {0, 0};
  for (size_t i = 0; i < n1 + n2; i++) {
    if (p.feed(buf[i])) types[frames++] = p.type();
  }
  TEST_ASSERT_EQUAL(2, frames);
  TEST_ASSERT_EQUAL_HEX8(MSG_NAV, types[0]);
  TEST_ASSERT_EQUAL_HEX8(MSG_STATUS, types[1]);
}

void test_fake_header_swallowing_two_frames_recovers_both() {
  // 가짜 헤더 LEN=20 이 진짜 프레임 2개를 payload 로 먹어버리는 경우
  uint8_t buf[128] = {0xAA, 0x55, 0x01, 20};
  size_t n = 4;
  const uint8_t a[] = {1, 2};
  const uint8_t b[] = {3, 4, 5};
  n += encodeFrame(MSG_NAV, a, 2, buf + n, sizeof(buf) - n);
  n += encodeFrame(MSG_STATUS, b, 3, buf + n, sizeof(buf) - n);
  // 가짜 프레임이 payload 20 + CRC 1 을 다 채우도록 패딩
  while (n < 4 + 21) buf[n++] = 0x00;

  FrameParser p;
  int frames = 0;
  uint8_t types[4] = {0};
  for (size_t i = 0; i < n; i++) {
    if (p.feed(buf[i])) types[frames++] = p.type();
    while (p.poll()) types[frames++] = p.type();
  }
  TEST_ASSERT_EQUAL(2, frames);
  TEST_ASSERT_EQUAL_HEX8(MSG_NAV, types[0]);
  TEST_ASSERT_EQUAL_HEX8(MSG_STATUS, types[1]);
}

void test_random_noise_never_crashes_and_real_frame_survives() {
  uint32_t seed = 12345;
  FrameParser p;
  int frames = 0;
  for (int i = 0; i < 20000; i++) {
    seed = seed * 1103515245u + 12345u;
    uint8_t b = static_cast<uint8_t>(seed >> 16);
    if ((seed >> 8) % 7 == 0) b = 0xAA;  // SOF 를 자주 섞음
    if (p.feed(b)) frames++;
    while (p.poll()) frames++;
  }
  const uint8_t a[] = {42};
  uint8_t out[8];
  size_t n = encodeFrame(MSG_NAME, a, 1, out, sizeof(out));
  int real = 0;
  for (int k = 0; k < 3; k++) {  // 노이즈 직후라도 몇 번 안에 반드시 잡혀야 함
    for (size_t i = 0; i < n; i++) {
      if (p.feed(out[i]) && p.type() == MSG_NAME) real++;
      while (p.poll()) if (p.type() == MSG_NAME) real++;
    }
  }
  TEST_ASSERT_TRUE(real >= 2);
  (void)frames;  // 노이즈 구간 프레임 수는 상관없음 (오탐은 CRC 확률상 드묾)
}

void test_zero_length_payload() {
  uint8_t out[8];
  size_t n = encodeFrame(MSG_STATUS, nullptr, 0, out, sizeof(out));
  TEST_ASSERT_EQUAL(5, n);
  FrameParser p;
  int frames = 0;
  feedAll(p, out, n, &frames);
  TEST_ASSERT_EQUAL(1, frames);
  TEST_ASSERT_EQUAL(0, p.length());
}

void test_copy_utf8_cuts_on_char_boundary() {
  char buf[8];
  // "가나다" = 9바이트 → 8바이트 버퍼(7자 + NUL)에 "가나"(6바이트)만
  TEST_ASSERT_TRUE(copyUtf8(buf, sizeof(buf), "가나다"));
  TEST_ASSERT_EQUAL_STRING("가나", buf);
  TEST_ASSERT_FALSE(copyUtf8(buf, sizeof(buf), "abc"));
  TEST_ASSERT_EQUAL_STRING("abc", buf);
  TEST_ASSERT_TRUE(copyUtf8(buf, 4, "abcdef"));
  TEST_ASSERT_EQUAL_STRING("abc", buf);
}

int main(int, char **) {
  UNITY_BEGIN();
  RUN_TEST(test_crc8_known_vector);
  RUN_TEST(test_encode_layout);
  RUN_TEST(test_encode_rejects_small_buffer_and_big_payload);
  RUN_TEST(test_roundtrip_nav_struct);
  RUN_TEST(test_payloadAs_rejects_wrong_size);
  RUN_TEST(test_skips_boot_garbage_then_parses);
  RUN_TEST(test_bad_crc_is_counted_and_dropped);
  RUN_TEST(test_oversized_len_resyncs);
  RUN_TEST(test_double_sof_prefix);
  RUN_TEST(test_back_to_back_frames);
  RUN_TEST(test_fake_header_swallowing_two_frames_recovers_both);
  RUN_TEST(test_random_noise_never_crashes_and_real_frame_survives);
  RUN_TEST(test_zero_length_payload);
  RUN_TEST(test_copy_utf8_cuts_on_char_boundary);
  return UNITY_END();
}
