#pragma once
// Heltec V4 <-> CrowPanel 2.1 UART 프레임
//
//   | 0xAA | 0x55 | TYPE | LEN | PAYLOAD[LEN] | CRC8 |
//   CRC8 = crc8(TYPE, LEN, PAYLOAD...)   (CRC-8/SMBUS)
//
// 115200 bps 8N1. 두 보드 모두 ESP32-S3(리틀엔디언)이라 페이로드는 packed struct 를 그대로 보냄.
// 구조체를 바꾸면 양쪽 펌웨어를 함께 다시 빌드해야 함 (PROTOCOL_VERSION 올리기).

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "guidy_crc.h"

namespace guidy {

constexpr uint8_t PROTOCOL_VERSION = 5;  // v5: 보정(MSG_CAL_INFO, 관리자 보정 동작)
// v4: CrowPanel 재부팅 시 안내 상태 복원(MSG_CURRENT, MODE_IDLE 선택)
// v3: 목적지 목록(LIST_ITEM)·선택·관리자 메시지, 이름 32바이트
// v2: StatusPayload 에 비콘 디버그 필드 추가. StatusPayload 는 8바이트로 고정 (버전이 달라도 버전 바이트는 읽히도록)
constexpr uint8_t kSof0 = 0xAA;
constexpr uint8_t kSof1 = 0x55;
constexpr size_t kMaxPayload = 64;
constexpr size_t kFrameOverhead = 5;  // SOF0 SOF1 TYPE LEN CRC
constexpr size_t kMaxFrame = kMaxPayload + kFrameOverhead;

enum MsgType : uint8_t {
  // Heltec -> CrowPanel
  MSG_NAV = 0x01,
  MSG_PEERS = 0x02,
  MSG_STATUS = 0x03,
  MSG_NAME = 0x04,
  MSG_LIST_ITEM = 0x05,  // 목적지 목록 한 항목. Heltec 이 5초마다 전체 재방송 + LIST_REQ 에 응답
  MSG_CURRENT = 0x06,    // Heltec 의 현재 안내 상태. LIST_REQ 에 응답할 때 목록 뒤에 보냄 (CrowPanel 재부팅 복원용)
  MSG_CAL_INFO = 0x07,   // 보정 상태 (관리자 보정 화면용, STATUS 와 같은 주기)
  // CrowPanel -> Heltec
  MSG_INPUT = 0x81,      // 디버그용 (화면 흐름은 CrowPanel 이 처리)
  MSG_SELECT = 0x82,     // 안내 대상 지정 (목적지 숫자 id 또는 일행 device id). mode=MODE_IDLE 이면 안내 끝(선택 화면으로 돌아감)
  MSG_LIST_REQ = 0x83,   // 목록 다시 보내 달라
  MSG_ADMIN = 0x84,      // 관리자 동작 (위치 저장, GPS 전환, 보정)
};

enum Mode : uint8_t {
  MODE_IDLE = 0,
  MODE_DESTINATION = 1,
  MODE_PARTY = 2,
};

enum NavFlags : uint8_t {
  NAV_FLAG_GPS_FIX = 1 << 0,
  NAV_FLAG_ARRIVED = 1 << 1,
  NAV_FLAG_HEADING_OK = 1 << 2,  // BNO085 보정 정확도가 충분함
  NAV_FLAG_TARGET_STALE = 1 << 3,  // 일행 모드: 30초 이상 소식 없음
};

enum InputEvent : uint8_t {
  INPUT_ROTATE_CW = 1,
  INPUT_ROTATE_CCW = 2,
  INPUT_SHORT_PRESS = 3,
  INPUT_LONG_PRESS = 4,       // 0.8~3초 누르고 뗌
  INPUT_VERY_LONG_PRESS = 5,  // 3초 이상 누름 (관리자: 실제/가상 GPS 전환)
  INPUT_TAP = 6,              // 화면 터치 (짧게 누르기와 같은 동작)
};

enum AdminAction : uint8_t {
  ADMIN_SAVE_HERE = 1,    // 지금 위치를 targetId 목적지 좌표로 저장
  ADMIN_TOGGLE_SIM = 2,   // 실제 GPS <-> 가상 GPS
  ADMIN_COMPASS_CAL = 3,  // 나침반(BNO085) 보정 시작 → 정확도 3 이 유지되면 센서에 저장
  ADMIN_NORTH_SET = 4,    // 지금 기기 정면 = 진북 → 장착 방향 보정값 저장
  ADMIN_BEACON_CAL = 5,   // targetId 목적지 비콘을 5초 측정 → 그 자리를 도착 경계로 저장
  ADMIN_CAL_STOP = 6,     // 진행 중인 보정 중단 (보정 화면을 나감)
};

// 보정 종류 / 진행 단계 (MSG_CAL_INFO)
enum CalKind : uint8_t {
  CAL_NONE = 0,
  CAL_COMPASS = 1,
  CAL_NORTH = 2,
  CAL_BEACON = 3,
  CAL_POSITION = 4,  // CrowPanel 화면 구분용 (Heltec 은 ADMIN_SAVE_HERE 로 처리)
};

enum CalPhase : uint8_t {
  CAL_IDLE = 0,
  CAL_RUNNING = 1,
  CAL_DONE = 2,
  CAL_FAILED = 3,
};

enum CalFlags : uint8_t {
  CALF_COMPASS_SAVED = 1 << 0,  // 나침반 보정을 센서에 저장한 적 있음 (최초 1회)
  CALF_NORTH_SAVED = 1 << 1,    // 북쪽(장착 방향) 보정값 저장됨 (최초 1회)
  CALF_IMU_VIRTUAL = 1 << 2,    // 가상 IMU 빌드
  CALF_GPS_FIX = 1 << 3,        // 실제 GPS 위치 있음
  CALF_GPS_SIM = 1 << 4,        // 가상 GPS 사용 중 (위치 저장 안 됨)
};

#pragma pack(push, 1)
struct NavPayload {        // MSG_NAV, 10~20Hz
  uint8_t mode;            // Mode
  uint8_t targetId;        // 목적지 ID 또는 일행 device_id
  int16_t relAngleDeci;    // 화면 화살표 각도, 0.1° 단위, 시계방향 + (0 = 기기 정면)
  uint16_t distanceM;      // m, 65535 = 알 수 없음
  uint8_t flags;           // NavFlags
};

struct PeerEntry {
  uint8_t deviceId;
  int16_t relAngleDeci;
  uint16_t distanceM;
  uint8_t ageS;            // 마지막 수신 후 경과 초 (255 = 255초 이상)
};

constexpr size_t kMaxPeers = 8;
struct PeersPayload {      // MSG_PEERS, 1Hz
  uint8_t count;
  PeerEntry peers[kMaxPeers];
};

struct StatusPayload {     // MSG_STATUS, 1Hz
  uint8_t protocolVersion; // PROTOCOL_VERSION
  uint8_t batteryPct;
  uint8_t gpsFix;          // 0 = 없음, 1 = 2D, 2 = 3D, 3 = 가상 GPS (GPS_FIX_SIM)
  uint8_t satellites;
  uint8_t compassAccuracy; // BNO085 정확도 0(미보정) ~ 3(높음)
  uint8_t debugFlags;      // DebugFlags (개발용 빌드에서만 켜짐)
  int8_t beaconRssi;       // 선택한 목적지 비콘의 걸러진 RSSI (dBm), kNoRssi = 신호 없음
  int8_t beaconThreshold;  // 도착 기준 RSSI (dBm)
};

constexpr int8_t kNoRssi = 127;
constexpr uint8_t GPS_FIX_SIM = 3;
enum DebugFlags : uint8_t {
  DEBUG_SHOW_BEACON = 1 << 0,  // CrowPanel 에 비콘 RSSI 표시
};

constexpr size_t kMaxName = 32;
struct NamePayload {       // MSG_NAME, 안내 중인 대상 이름 (알림 문구도 여기로)
  uint8_t id;
  char name[kMaxName];     // UTF-8, NUL 종료 (한글 10자)
};

constexpr size_t kMaxListItems = 8;
struct ListItemPayload {   // MSG_LIST_ITEM
  uint8_t index;           // 0 .. count-1
  uint8_t count;           // 목록 전체 항목 수 (친구 찾기 제외)
  uint8_t id;              // 전선 위 고정 숫자 id (MSG_SELECT / NavPayload.targetId 에 씀)
  uint8_t icon;            // guidy::Icon
  uint8_t beaconId;        // 0 = 비콘 없음
  char name[kMaxName];     // UTF-8 한글 이름
};

struct CurrentPayload {    // MSG_CURRENT
  uint8_t mode;            // 마지막으로 선택된 모드 (MODE_DESTINATION / MODE_PARTY)
  uint8_t targetId;        // 마지막으로 선택된 대상
  uint8_t active;          // 1 = 안내 중 (CrowPanel 이 안내/도착 화면에 있었음)
};

struct CalInfoPayload {    // MSG_CAL_INFO
  uint8_t kind;            // CalKind: 진행 중이거나 마지막으로 끝난 보정
  uint8_t phase;           // CalPhase
  uint8_t progress;        // 0~100
  uint8_t targetId;        // 비콘 보정 대상 목적지 id
  uint8_t flags;           // CalFlags
  uint8_t satellites;      // 실제 GPS 위성 수
  int16_t headingDeci;     // 지금 기기 정면 방향 (진북 기준, 0.1°)
  uint8_t coordMask;       // 목록 index 별 좌표 저장 여부 (bit i)
  uint8_t beaconCalMask;   // 목록 index 별 비콘 도착 경계 보정 여부 (bit i)
  int8_t rssi[kMaxListItems];       // 목록 index 별 비콘 걸러진 RSSI, kNoRssi = 신호 없음/비콘 없음
  int8_t threshold[kMaxListItems];  // 목록 index 별 도착 기준 RSSI
};

struct ListReqPayload {    // MSG_LIST_REQ
  uint8_t reserved;
};

struct AdminPayload {      // MSG_ADMIN
  uint8_t action;          // AdminAction
  uint8_t targetId;        // ADMIN_SAVE_HERE 대상 목적지 id
};

struct InputPayload {      // MSG_INPUT
  uint8_t event;           // InputEvent
};

struct SelectPayload {     // MSG_SELECT
  uint8_t mode;            // MODE_DESTINATION / MODE_PARTY
  uint8_t targetId;        // 목적지 숫자 id 또는 일행 device id
};
#pragma pack(pop)

static_assert(sizeof(NavPayload) == 7, "NavPayload layout");
static_assert(sizeof(StatusPayload) == 8, "StatusPayload layout");
static_assert(sizeof(PeerEntry) == 6, "PeerEntry layout");
static_assert(sizeof(PeersPayload) <= kMaxPayload, "PeersPayload too big");
static_assert(sizeof(NamePayload) <= kMaxPayload, "NamePayload too big");
static_assert(sizeof(ListItemPayload) == 37, "ListItemPayload layout");
static_assert(sizeof(AdminPayload) == 2, "AdminPayload layout");
static_assert(sizeof(CurrentPayload) == 3, "CurrentPayload layout");
static_assert(sizeof(CalInfoPayload) == 26, "CalInfoPayload layout");

// UTF-8 문자열을 cap 바이트 버퍼에 복사. 한글(3바이트)이 중간에 잘리지 않도록 글자 경계에서 자름.
// 잘렸으면 true
inline bool copyUtf8(char *dst, size_t cap, const char *src) {
  if (cap == 0) return false;
  size_t n = strlen(src);
  bool cut = n >= cap;
  if (cut) {
    n = cap - 1;
    while (n > 0 && (static_cast<unsigned char>(src[n]) & 0xC0) == 0x80) n--;  // 이어지는 바이트면 뒤로
  }
  memcpy(dst, src, n);
  dst[n] = '\0';
  return cut;
}

// 프레임을 out 에 만들고 길이를 돌려줌. 공간이 모자라거나 payload 가 너무 크면 0.
inline size_t encodeFrame(uint8_t type, const uint8_t *payload, size_t len, uint8_t *out, size_t outCap) {
  if (len > kMaxPayload || outCap < len + kFrameOverhead) return 0;
  out[0] = kSof0;
  out[1] = kSof1;
  out[2] = type;
  out[3] = static_cast<uint8_t>(len);
  if (len) memcpy(out + 4, payload, len);
  out[4 + len] = crc8(out + 2, 2 + len);
  return len + kFrameOverhead;
}

template <typename T>
inline size_t encodeMessage(uint8_t type, const T &msg, uint8_t *out, size_t outCap) {
  static_assert(sizeof(T) <= kMaxPayload, "message too big");
  return encodeFrame(type, reinterpret_cast<const uint8_t *>(&msg), sizeof(T), out, outCap);
}

// 바이트를 하나씩 넣는 스트리밍 파서. 부트 로그 등 쓰레기 바이트는 SOF/LEN/CRC 검사로 걸러짐.
//
// 쓰레기 안에 우연히 0xAA 0x55 가 있으면 그 뒤 진짜 프레임의 앞부분까지 "가짜 프레임"의 payload 로
// 먹어버릴 수 있음. 그래서 검사에 실패하면 가짜 SOF 다음 바이트부터 다시 훑어서(replay) 진짜 프레임을 살림.
class FrameParser {
 public:
  // 완전한 프레임이 들어오면 true. 이후 type()/payload() 는 다음 feed() 전까지 유효.
  // replay 중 프레임이 완성되고 남은 바이트는 다음 feed() 호출 때 이어서 처리됨.
  bool feed(uint8_t b) {
    if (pendLen_ >= sizeof(pend_)) {  // 이론상 도달 불가. 방어용.
      pendLen_ = pendPos_ = 0;
    }
    pend_[pendLen_++] = b;
    return poll();
  }

  // 새 바이트 없이 대기 중인 바이트만 처리. 수신 루프 끝에서 `while (p.poll()) handle();` 로 비워 줄 것.
  bool poll() {
    while (pendPos_ < pendLen_) {
      Step r = step(pend_[pendPos_++]);
      if (r == STEP_FRAME) {
        compactPending();
        return true;
      }
      if (r == STEP_FAIL) replayAfterFailure();
    }
    pendLen_ = pendPos_ = 0;
    return false;
  }

  void reset() {
    state_ = WAIT_SOF0;
    rawLen_ = 0;
    pendLen_ = pendPos_ = 0;
  }

  uint8_t type() const { return type_; }
  uint8_t length() const { return len_; }
  const uint8_t *payload() const { return buf_; }

  template <typename T>
  bool payloadAs(T &out) const {
    if (len_ != sizeof(T)) return false;
    memcpy(&out, buf_, sizeof(T));
    return true;
  }

  uint32_t frames() const { return frames_; }
  uint32_t crcErrors() const { return crcErrors_; }
  uint32_t lenErrors() const { return lenErrors_; }

 private:
  enum State : uint8_t { WAIT_SOF0, WAIT_SOF1, WAIT_TYPE, WAIT_LEN, WAIT_PAYLOAD, WAIT_CRC };
  enum Step : uint8_t { STEP_NONE, STEP_FRAME, STEP_FAIL };

  Step step(uint8_t b) {
    switch (state_) {
      case WAIT_SOF0:
        if (b == kSof0) {
          raw_[0] = b;
          rawLen_ = 1;
          state_ = WAIT_SOF1;
        }
        return STEP_NONE;
      case WAIT_SOF1:
        if (b == kSof1) {
          raw_[rawLen_++] = b;
          state_ = WAIT_TYPE;
        } else if (b != kSof0) {  // 0xAA 0xAA 0x55 는 허용 (raw_ 는 [AA] 그대로)
          state_ = WAIT_SOF0;
          rawLen_ = 0;
        }
        return STEP_NONE;
      case WAIT_TYPE:
        raw_[rawLen_++] = b;
        type_ = b;
        state_ = WAIT_LEN;
        return STEP_NONE;
      case WAIT_LEN:
        raw_[rawLen_++] = b;
        if (b > kMaxPayload) {
          lenErrors_++;
          return STEP_FAIL;
        }
        len_ = b;
        idx_ = 0;
        state_ = len_ ? WAIT_PAYLOAD : WAIT_CRC;
        return STEP_NONE;
      case WAIT_PAYLOAD:
        raw_[rawLen_++] = b;
        buf_[idx_++] = b;
        if (idx_ >= len_) state_ = WAIT_CRC;
        return STEP_NONE;
      case WAIT_CRC: {
        raw_[rawLen_++] = b;
        uint8_t hdr[2] = {type_, len_};
        if (crc8(buf_, len_, crc8(hdr, 2)) == b) {
          state_ = WAIT_SOF0;
          rawLen_ = 0;
          frames_++;
          return STEP_FRAME;
        }
        crcErrors_++;
        return STEP_FAIL;
      }
    }
    return STEP_NONE;
  }

  // 실패한 시도의 바이트 중 첫 SOF 다음부터를 남은 입력 앞에 다시 끼워 넣음.
  void replayAfterFailure() {
    uint8_t tmp[sizeof(pend_)];
    size_t n = 0;
    for (size_t i = 1; i < rawLen_; i++) tmp[n++] = raw_[i];
    for (size_t i = pendPos_; i < pendLen_ && n < sizeof(tmp); i++) tmp[n++] = pend_[i];
    memcpy(pend_, tmp, n);
    pendLen_ = n;
    pendPos_ = 0;
    rawLen_ = 0;
    state_ = WAIT_SOF0;
  }

  void compactPending() {
    size_t rest = pendLen_ - pendPos_;
    if (rest) memmove(pend_, pend_ + pendPos_, rest);
    pendLen_ = rest;
    pendPos_ = 0;
  }

  State state_ = WAIT_SOF0;
  uint8_t raw_[kMaxFrame] = {};  // 현재 시도 중인 프레임의 원본 바이트
  size_t rawLen_ = 0;
  uint8_t pend_[2 * kMaxFrame + 2] = {};  // 처리 대기 바이트 (replay 포함)
  size_t pendLen_ = 0;
  size_t pendPos_ = 0;
  uint8_t type_ = 0;
  uint8_t len_ = 0;
  size_t idx_ = 0;
  uint8_t buf_[kMaxPayload] = {};
  uint32_t frames_ = 0;
  uint32_t crcErrors_ = 0;
  uint32_t lenErrors_ = 0;
};

}  // namespace guidy
