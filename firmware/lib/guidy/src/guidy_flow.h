#pragma once
// CrowPanel 화면 흐름 (시작 → [나침반 깨우기] → 선택 → 안내 → 도착 → 선택, 친구 찾기 하위 목록)
// 관리자 모드: 시작 → 관리자 메뉴(보정) ↔ 일반 화면 (버튼 3초 = 메뉴로)
//
// 화면 상태는 CrowPanel 이 갖고(스펙 원칙), Heltec 은 목적지 목록·안내 대상 데이터·도착 판정을 보냄.
// 이 클래스는 하드웨어를 모르는 순수 로직: 입력·수신 메시지를 받아 화면을 바꾸고, 해야 할 일을 FlowAction 비트로 돌려줌.
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "guidy_protocol.h"

namespace guidy {

enum Screen : uint8_t {
  SCREEN_START = 0,    // 로고 + 위치 찾는 중
  SCREEN_SELECT = 1,   // 어디로 갈까? (목적지 + 친구 찾기)
  SCREEN_FRIENDS = 2,  // 친구 목록 (+ 뒤로)
  SCREEN_GUIDE = 3,    // 화살표 안내
  SCREEN_ARRIVED = 4,  // 도착 완료!!
  SCREEN_WARMUP = 5,   // [켤 때마다] 나침반 깨우기: 8자로 돌려 정확도 2 이상
  SCREEN_ADMIN = 6,    // 관리자 메뉴 (보정 항목)
  SCREEN_CAL = 7,      // 보정 진행 화면 (calKind())
};

enum FlowAction : uint16_t {
  ACT_NONE = 0,
  ACT_SCREEN_CHANGED = 1 << 0,
  ACT_CURSOR_CHANGED = 1 << 1,
  ACT_SEND_SELECT = 1 << 2,   // selectedMode()/selectedId() 로 MSG_SELECT 송신
  ACT_REQUEST_LIST = 1 << 3,  // MSG_LIST_REQ 송신
  ACT_SEND_ADMIN = 1 << 4,    // MSG_ADMIN{adminAction(), adminTargetId()} 송신
  ACT_LIST_CHANGED = 1 << 6,  // 목록 내용이 바뀜 (화면 다시 그리기)
  ACT_SEND_IDLE = 1 << 7,     // MSG_SELECT{MODE_IDLE} 송신 (안내 끝 → Heltec 이 '안내 중' 해제)
  ACT_CAL_CHANGED = 1 << 8,   // 보정 상태가 바뀜 (관리자/보정 화면 다시 그리기)
};

// 관리자 메뉴 항목 (순서 = 화면 순서)
enum AdminItem : uint8_t {
  ADMIN_ITEM_COMPASS = 0,  // 최초 1회: 나침반 센서 보정
  ADMIN_ITEM_NORTH,        // 최초 1회: 북쪽(장착 방향)
  ADMIN_ITEM_POSITION,     // 최초 1회: 목적지 위치 저장
  ADMIN_ITEM_BEACON,       // 최초 1회: 비콘 도착 경계
  ADMIN_ITEM_GPS,          // 실제/가상 GPS 전환
  ADMIN_ITEM_EXIT,         // 일반 화면으로
  ADMIN_ITEM_COUNT,
};

class ScreenFlow {
 public:
  static constexpr uint32_t kStartTimeoutMs = 3000;   // 목록이 안 와도 선택 화면으로
  static constexpr uint32_t kListReqPeriodMs = 1000;  // 목록이 덜 왔을 때 요청 간격
  static constexpr uint32_t kSelectResendMs = 1000;   // 대상 불일치 시 SELECT 재전송 간격
  static constexpr uint32_t kWarmupHoldMs = 1000;     // 나침반 정확도 2 이상이 이만큼 유지되면 깨우기 끝
  static constexpr uint8_t kCompassOk = 2;            // 안내에 쓸 만한 나침반 정확도

  void begin(uint32_t now, bool admin) {
    *this = ScreenFlow();
    admin_ = admin;
    startedAt_ = now;
    lastListReq_ = now;
  }

  // ---------- 수신 ----------

  uint16_t onListItem(const ListItemPayload &it, uint32_t now) {
    uint16_t act = ACT_NONE;
    uint8_t count = it.count > kMaxListItems ? kMaxListItems : it.count;
    if (count != count_) {
      count_ = count;
      receivedMask_ = 0;
      act |= ACT_LIST_CHANGED;
    }
    if (it.index < count_) {
      ListItemPayload &dst = items_[it.index];
      if (memcmp(&dst, &it, sizeof(it)) != 0) act |= ACT_LIST_CHANGED;
      dst = it;
      dst.name[kMaxName - 1] = '\0';
      receivedMask_ |= static_cast<uint16_t>(1u << it.index);
    }
    if (cursor_ >= itemCount()) {
      cursor_ = itemCount() - 1;
      act |= ACT_CURSOR_CHANGED;
    }
    if (screen_ == SCREEN_START && startReady()) act |= leaveStart(now);
    return act;
  }

  // Heltec 의 현재 안내 상태 (CrowPanel 재부팅 복원). 시작 화면에서만 의미 있음
  uint16_t onCurrent(const CurrentPayload &c, uint32_t now) {
    if (screen_ != SCREEN_START || restoreDone_) return ACT_NONE;
    pendingRestore_ = c;
    hasPendingRestore_ = true;
    if (startReady()) return leaveStart(now);
    return ACT_NONE;
  }

  // MSG_STATUS 의 나침반 정확도 (나침반 깨우기 화면 판단)
  uint16_t onStatus(uint8_t compassAccuracy, uint32_t now) {
    compassAcc_ = compassAccuracy;
    compassKnown_ = true;
    if (screen_ == SCREEN_START && startReady()) return leaveStart(now);
    if (screen_ == SCREEN_WARMUP) return checkWarmup(now);
    return ACT_NONE;
  }

  uint16_t onCalInfo(const CalInfoPayload &info, uint32_t now) {
    (void)now;
    calInfo_ = info;
    return (screen_ == SCREEN_ADMIN || screen_ == SCREEN_CAL) ? ACT_CAL_CHANGED : ACT_NONE;
  }

  uint16_t onPeers(const PeersPayload &p, uint32_t now) {
    (void)now;
    peerCount_ = p.count > kMaxPeers ? kMaxPeers : p.count;
    for (size_t i = 0; i < peerCount_; i++) peerIds_[i] = p.peers[i].deviceId;
    uint16_t act = ACT_NONE;
    if (friendCursor_ >= friendItemCount()) {
      friendCursor_ = friendItemCount() - 1;
      act |= ACT_CURSOR_CHANGED;
    }
    return act | ACT_LIST_CHANGED;
  }

  uint16_t onNav(const NavPayload &nav, uint32_t now) {
    if (screen_ != SCREEN_GUIDE) return ACT_NONE;
    if (nav.mode != selectedMode_ || nav.targetId != selectedId_) {
      // Heltec 재부팅·선택 유실 → 같은 선택을 다시 보냄 (도착 판정에는 쓰지 않음)
      if (now - lastSelectSent_ >= kSelectResendMs) {
        lastSelectSent_ = now;
        return ACT_SEND_SELECT;
      }
      return ACT_NONE;
    }
    // 대상 id 가 일치하는 프레임의 도착 신호만 인정 (이전 목적지의 늦은 신호는 위에서 걸러짐).
    // 이미 비콘 옆에서 안내를 시작해도 바로 도착으로 바뀌어야 하므로 '미도착→도착' 전환은 요구하지 않음
    if ((nav.flags & NAV_FLAG_ARRIVED) && selectedMode_ == MODE_DESTINATION) return setScreen(SCREEN_ARRIVED);
    return ACT_NONE;
  }

  // ---------- 입력 ----------

  uint16_t onInput(InputEvent ev, uint32_t now) {
    if (screen_ == SCREEN_START) return ACT_NONE;
    bool press = ev == INPUT_SHORT_PRESS || ev == INPUT_TAP || ev == INPUT_LONG_PRESS;
    int dir = ev == INPUT_ROTATE_CW ? 1 : ev == INPUT_ROTATE_CCW ? -1 : 0;

    if (ev == INPUT_VERY_LONG_PRESS) {
      if (!admin_ || screen_ == SCREEN_ADMIN) return ACT_NONE;  // 방문객: 무시
      // 관리자: 어디서든 3초 = 관리자 메뉴로
      uint16_t act = screen_ == SCREEN_CAL ? stopCal() : ACT_NONE;
      if (screen_ == SCREEN_GUIDE || screen_ == SCREEN_ARRIVED) act |= ACT_SEND_IDLE;
      return act | setScreen(SCREEN_ADMIN) | ACT_CURSOR_CHANGED;
    }
    if (screen_ == SCREEN_ADMIN) {
      if (dir) return moveCursor(adminCursor_, ADMIN_ITEM_COUNT, dir);
      if (press) return confirmAdmin();
      return ACT_NONE;
    }
    if (screen_ == SCREEN_CAL) {
      if (dir) return moveCursor(calCursor_, calItemCount(), dir);
      if (ev == INPUT_LONG_PRESS) return backToAdmin();  // 보정 화면: 길게 = 메뉴로
      if (press) return confirmCal();
      return ACT_NONE;
    }
    if (admin_ && ev == INPUT_LONG_PRESS) {
      int id = adminSaveTarget();
      if (id < 0) return ACT_NONE;
      return sendAdmin(ADMIN_SAVE_HERE, static_cast<uint8_t>(id));
    }

    switch (screen_) {
      case SCREEN_WARMUP:
        if (press) return setScreen(SCREEN_SELECT);  // 건너뛰기
        break;
      case SCREEN_SELECT:
        if (dir) return moveCursor(cursor_, itemCount(), dir);
        if (press) return confirmSelect(now);
        break;
      case SCREEN_FRIENDS:
        if (dir) return moveCursor(friendCursor_, friendItemCount(), dir);
        if (press) return confirmFriend(now);
        break;
      case SCREEN_GUIDE:
        if (press) return setScreen(SCREEN_SELECT) | ACT_SEND_IDLE;
        break;
      case SCREEN_ARRIVED:
        if (press) {
          // 다음 목적지에 커서를 둠
          size_t idx = indexOfId(selectedId_);
          if (destinationCount() && idx < destinationCount()) cursor_ = (idx + 1) % destinationCount();
          return setScreen(SCREEN_SELECT) | ACT_CURSOR_CHANGED | ACT_SEND_IDLE;
        }
        break;
      default:
        break;
    }
    return ACT_NONE;
  }

  // 주기적으로 호출 (시작 화면 시간 초과, 나침반 깨우기, 목록 요청)
  uint16_t tick(uint32_t now) {
    uint16_t act = ACT_NONE;
    if (screen_ == SCREEN_START && now - startedAt_ >= kStartTimeoutMs) act |= leaveStart(now);
    if (screen_ == SCREEN_WARMUP) act |= checkWarmup(now);
    if (!listComplete() && now - lastListReq_ >= kListReqPeriodMs) {
      lastListReq_ = now;
      act |= ACT_REQUEST_LIST;
    }
    return act;
  }

  // ---------- 조회 ----------

  Screen screen() const { return screen_; }
  bool admin() const { return admin_; }
  bool listComplete() const { return count_ > 0 && receivedMask_ == static_cast<uint16_t>((1u << count_) - 1); }
  size_t destinationCount() const { return count_; }
  size_t itemCount() const { return count_ + 1; }  // + 친구 찾기
  size_t cursor() const { return cursor_; }
  bool cursorIsFriends() const { return cursor_ == count_; }
  const ListItemPayload *item(size_t i) const { return i < count_ ? &items_[i] : nullptr; }
  const ListItemPayload *itemById(uint8_t id) const {
    size_t i = indexOfId(id);
    return i < count_ ? &items_[i] : nullptr;
  }

  size_t friendItemCount() const { return peerCount_ + 1; }  // + 뒤로
  size_t friendCursor() const { return friendCursor_; }
  bool friendCursorIsBack() const { return friendCursor_ == peerCount_; }
  uint8_t friendId(size_t i) const { return i < peerCount_ ? peerIds_[i] : 0; }

  uint8_t selectedMode() const { return selectedMode_; }
  uint8_t selectedId() const { return selectedId_; }
  uint8_t adminTargetId() const { return adminTargetId_; }
  uint8_t adminAction() const { return adminAction_; }
  uint8_t compassAccuracy() const { return compassAcc_; }

  // 관리자 메뉴 / 보정 화면
  size_t adminCursor() const { return adminCursor_; }
  uint8_t calKind() const { return calKind_; }
  size_t calCursor() const { return calCursor_; }
  const CalInfoPayload &calInfo() const { return calInfo_; }
  // 보정 화면 항목 수 (마지막은 '뒤로')
  size_t calItemCount() const {
    switch (calKind_) {
      case CAL_NORTH:
        return 2;  // 저장, 뒤로
      case CAL_POSITION:
        return count_ + 1;
      case CAL_BEACON:
        return beaconCount() + 1;
      default:
        return 1;  // 뒤로
    }
  }
  bool calCursorIsBack() const { return calCursor_ + 1 == calItemCount(); }
  // 보정 화면 i 번째 항목의 목록 index (목적지가 아니면 destinationCount())
  size_t calDestIndex(size_t i) const {
    if (calKind_ == CAL_POSITION) return i < count_ ? i : count_;
    if (calKind_ == CAL_BEACON) {
      for (size_t k = 0; k < count_; k++) {
        if (!items_[k].beaconId) continue;
        if (i == 0) return k;
        i--;
      }
    }
    return count_;
  }
  size_t beaconCount() const {
    size_t n = 0;
    for (size_t k = 0; k < count_; k++) n += items_[k].beaconId ? 1 : 0;
    return n;
  }

 private:
  uint16_t setScreen(Screen s) {
    if (s == screen_) return ACT_NONE;
    screen_ = s;
    return ACT_SCREEN_CHANGED;
  }

  static uint16_t moveCursor(size_t &cur, size_t n, int dir) {
    if (n == 0) return ACT_NONE;
    cur = (cur + n + dir) % n;
    return ACT_CURSOR_CHANGED;
  }

  // 목록을 다 받았고 나침반 상태도 알면 시작 화면을 떠남 (관리자는 나침반 상태를 기다리지 않음)
  bool startReady() const { return listComplete() && (compassKnown_ || admin_); }

  // 시작 화면을 떠남: 관리자면 메뉴, Heltec 이 안내 중이었으면 그 안내로 바로 복원,
  // 나침반이 아직 덜 깨었으면 나침반 깨우기, 아니면 선택 화면
  uint16_t leaveStart(uint32_t now) {
    restoreDone_ = true;
    if (admin_) return setScreen(SCREEN_ADMIN) | ACT_CURSOR_CHANGED;
    if (hasPendingRestore_ && pendingRestore_.active) {
      const CurrentPayload &c = pendingRestore_;
      bool known = c.mode == MODE_PARTY || (c.mode == MODE_DESTINATION && indexOfId(c.targetId) < count_);
      if (known) {
        if (c.mode == MODE_DESTINATION) cursor_ = indexOfId(c.targetId);
        selectedMode_ = c.mode;
        selectedId_ = c.targetId;
        lastSelectSent_ = now;  // Heltec 은 이미 이 대상을 안내 중 → SELECT 를 다시 보내지 않음
        return setScreen(SCREEN_GUIDE) | ACT_CURSOR_CHANGED;
      }
    }
    if (compassKnown_ && compassAcc_ < kCompassOk) {
      warmOk_ = false;
      return setScreen(SCREEN_WARMUP);
    }
    return setScreen(SCREEN_SELECT);
  }

  uint16_t checkWarmup(uint32_t now) {
    if (compassAcc_ < kCompassOk) {
      warmOk_ = false;
      return ACT_NONE;
    }
    if (!warmOk_) {
      warmOk_ = true;
      warmOkSince_ = now;
    }
    return now - warmOkSince_ >= kWarmupHoldMs ? setScreen(SCREEN_SELECT) : ACT_NONE;
  }

  uint16_t sendAdmin(uint8_t action, uint8_t targetId = 0) {
    adminAction_ = action;
    adminTargetId_ = targetId;
    return ACT_SEND_ADMIN;
  }

  uint16_t enterCal(uint8_t kind) {
    calKind_ = kind;
    calCursor_ = 0;
    calInfo_.phase = CAL_IDLE;  // 이전 보정 결과가 잠깐 보이지 않게
    return setScreen(SCREEN_CAL) | ACT_CURSOR_CHANGED | ACT_CAL_CHANGED;
  }

  uint16_t confirmAdmin() {
    switch (adminCursor_) {
      case ADMIN_ITEM_COMPASS:
        return enterCal(CAL_COMPASS) | sendAdmin(ADMIN_COMPASS_CAL);
      case ADMIN_ITEM_NORTH:
        return enterCal(CAL_NORTH);
      case ADMIN_ITEM_POSITION:
        return enterCal(CAL_POSITION);
      case ADMIN_ITEM_BEACON:
        return enterCal(CAL_BEACON);
      case ADMIN_ITEM_GPS:
        return sendAdmin(ADMIN_TOGGLE_SIM);
      case ADMIN_ITEM_EXIT:
        return setScreen(SCREEN_SELECT) | ACT_CURSOR_CHANGED;
      default:
        return ACT_NONE;
    }
  }

  // 측정이 걸린 보정(나침반·비콘)은 화면을 나갈 때 Heltec 에 중단을 알림
  uint16_t stopCal() {
    return (calKind_ == CAL_COMPASS || calKind_ == CAL_BEACON) ? sendAdmin(ADMIN_CAL_STOP) : ACT_NONE;
  }

  uint16_t backToAdmin() { return stopCal() | setScreen(SCREEN_ADMIN) | ACT_CURSOR_CHANGED; }

  uint16_t confirmCal() {
    if (calCursorIsBack()) return backToAdmin();
    size_t idx = calDestIndex(calCursor_);
    switch (calKind_) {
      case CAL_NORTH:
        return sendAdmin(ADMIN_NORTH_SET);
      case CAL_POSITION:
        return idx < count_ ? sendAdmin(ADMIN_SAVE_HERE, items_[idx].id) : ACT_NONE;
      case CAL_BEACON:
        if (idx >= count_) return ACT_NONE;
        if (calInfo_.kind == CAL_BEACON && calInfo_.phase == CAL_RUNNING) return ACT_NONE;  // 측정 중
        calInfo_.kind = CAL_BEACON;
        calInfo_.phase = CAL_RUNNING;
        calInfo_.progress = 0;
        calInfo_.targetId = items_[idx].id;
        return sendAdmin(ADMIN_BEACON_CAL, items_[idx].id) | ACT_CAL_CHANGED;
      default:
        return ACT_NONE;
    }
  }

  uint16_t startGuide(uint8_t mode, uint8_t id, uint32_t now) {
    selectedMode_ = mode;
    selectedId_ = id;
    lastSelectSent_ = now;
    return setScreen(SCREEN_GUIDE) | ACT_SEND_SELECT;
  }

  uint16_t confirmSelect(uint32_t now) {
    if (cursorIsFriends()) {
      friendCursor_ = 0;
      return setScreen(SCREEN_FRIENDS) | ACT_CURSOR_CHANGED;
    }
    return startGuide(MODE_DESTINATION, items_[cursor_].id, now);
  }

  uint16_t confirmFriend(uint32_t now) {
    if (friendCursorIsBack()) return setScreen(SCREEN_SELECT);
    return startGuide(MODE_PARTY, peerIds_[friendCursor_], now);
  }

  // 관리자 '여기 저장' 대상: 선택 화면이면 커서 위 목적지, 안내/도착 중이면 안내 대상
  int adminSaveTarget() const {
    if (screen_ == SCREEN_SELECT && !cursorIsFriends()) return items_[cursor_].id;
    if ((screen_ == SCREEN_GUIDE || screen_ == SCREEN_ARRIVED) && selectedMode_ == MODE_DESTINATION)
      return selectedId_;
    return -1;
  }

  size_t indexOfId(uint8_t id) const {
    for (size_t i = 0; i < count_; i++)
      if (items_[i].id == id) return i;
    return count_;
  }

  Screen screen_ = SCREEN_START;
  bool admin_ = false;
  uint32_t startedAt_ = 0;
  uint32_t lastListReq_ = 0;
  uint32_t lastSelectSent_ = 0;

  ListItemPayload items_[kMaxListItems] = {};
  size_t count_ = 0;
  uint16_t receivedMask_ = 0;
  size_t cursor_ = 0;

  uint8_t peerIds_[kMaxPeers] = {};
  size_t peerCount_ = 0;
  size_t friendCursor_ = 0;

  uint8_t selectedMode_ = MODE_IDLE;
  uint8_t selectedId_ = 0;
  uint8_t adminTargetId_ = 0;
  uint8_t adminAction_ = 0;
  CurrentPayload pendingRestore_ = {};
  bool hasPendingRestore_ = false;
  bool restoreDone_ = false;

  uint8_t compassAcc_ = 0;
  bool compassKnown_ = false;
  bool warmOk_ = false;
  uint32_t warmOkSince_ = 0;

  size_t adminCursor_ = 0;
  uint8_t calKind_ = CAL_NONE;
  size_t calCursor_ = 0;
  CalInfoPayload calInfo_ = {};
};

}  // namespace guidy
