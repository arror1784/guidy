#pragma once
// CrowPanel 화면 흐름 (시작 → 선택 → 안내 → 도착 → 선택, 친구 찾기 하위 목록)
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
};

enum FlowAction : uint8_t {
  ACT_NONE = 0,
  ACT_SCREEN_CHANGED = 1 << 0,
  ACT_CURSOR_CHANGED = 1 << 1,
  ACT_SEND_SELECT = 1 << 2,       // selectedMode()/selectedId() 로 MSG_SELECT 송신
  ACT_REQUEST_LIST = 1 << 3,      // MSG_LIST_REQ 송신
  ACT_ADMIN_SAVE = 1 << 4,        // MSG_ADMIN{SAVE_HERE, adminTargetId()} 송신
  ACT_ADMIN_TOGGLE_SIM = 1 << 5,  // MSG_ADMIN{TOGGLE_SIM}
  ACT_LIST_CHANGED = 1 << 6,      // 목록 내용이 바뀜 (화면 다시 그리기)
  ACT_SEND_IDLE = 1 << 7,         // MSG_SELECT{MODE_IDLE} 송신 (안내 끝 → Heltec 이 '안내 중' 해제)
};

class ScreenFlow {
 public:
  static constexpr uint32_t kStartTimeoutMs = 3000;   // 목록이 안 와도 선택 화면으로
  static constexpr uint32_t kListReqPeriodMs = 1000;  // 목록이 덜 왔을 때 요청 간격
  static constexpr uint32_t kSelectResendMs = 1000;   // 대상 불일치 시 SELECT 재전송 간격

  void begin(uint32_t now, bool admin) {
    *this = ScreenFlow();
    admin_ = admin;
    startedAt_ = now;
    lastListReq_ = now;
  }

  // ---------- 수신 ----------

  uint8_t onListItem(const ListItemPayload &it, uint32_t now) {
    uint8_t act = ACT_NONE;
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
    if (screen_ == SCREEN_START && listComplete()) act |= leaveStart(now);
    return act;
  }

  // Heltec 의 현재 안내 상태 (CrowPanel 재부팅 복원). 시작 화면에서만 의미 있음
  uint8_t onCurrent(const CurrentPayload &c, uint32_t now) {
    if (screen_ != SCREEN_START || restoreDone_) return ACT_NONE;
    pendingRestore_ = c;
    hasPendingRestore_ = true;
    if (listComplete()) return leaveStart(now);
    return ACT_NONE;
  }

  uint8_t onPeers(const PeersPayload &p, uint32_t now) {
    (void)now;
    peerCount_ = p.count > kMaxPeers ? kMaxPeers : p.count;
    for (size_t i = 0; i < peerCount_; i++) peerIds_[i] = p.peers[i].deviceId;
    uint8_t act = ACT_NONE;
    if (friendCursor_ >= friendItemCount()) {
      friendCursor_ = friendItemCount() - 1;
      act |= ACT_CURSOR_CHANGED;
    }
    return act | ACT_LIST_CHANGED;
  }

  uint8_t onNav(const NavPayload &nav, uint32_t now) {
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

  uint8_t onInput(InputEvent ev, uint32_t now) {
    if (screen_ == SCREEN_START) return ACT_NONE;

    if (admin_ && ev == INPUT_VERY_LONG_PRESS) return ACT_ADMIN_TOGGLE_SIM;
    if (admin_ && ev == INPUT_LONG_PRESS) {
      int id = adminSaveTarget();
      if (id < 0) return ACT_NONE;
      adminTargetId_ = static_cast<uint8_t>(id);
      return ACT_ADMIN_SAVE;
    }
    if (!admin_ && ev == INPUT_VERY_LONG_PRESS) return ACT_NONE;  // 방문객: 무시
    bool press = ev == INPUT_SHORT_PRESS || ev == INPUT_TAP || ev == INPUT_LONG_PRESS;
    int dir = ev == INPUT_ROTATE_CW ? 1 : ev == INPUT_ROTATE_CCW ? -1 : 0;

    switch (screen_) {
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

  // 주기적으로 호출 (시작 화면 시간 초과, 목록 요청)
  uint8_t tick(uint32_t now) {
    uint8_t act = ACT_NONE;
    if (screen_ == SCREEN_START && now - startedAt_ >= kStartTimeoutMs) act |= leaveStart(now);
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

 private:
  uint8_t setScreen(Screen s) {
    if (s == screen_) return ACT_NONE;
    screen_ = s;
    return ACT_SCREEN_CHANGED;
  }

  static uint8_t moveCursor(size_t &cur, size_t n, int dir) {
    if (n == 0) return ACT_NONE;
    cur = (cur + n + dir) % n;
    return ACT_CURSOR_CHANGED;
  }

  // 시작 화면을 떠남: Heltec 이 안내 중이었으면 그 안내로 바로 복원, 아니면 선택 화면
  uint8_t leaveStart(uint32_t now) {
    restoreDone_ = true;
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
    return setScreen(SCREEN_SELECT);
  }

  uint8_t startGuide(uint8_t mode, uint8_t id, uint32_t now) {
    selectedMode_ = mode;
    selectedId_ = id;
    lastSelectSent_ = now;
    return setScreen(SCREEN_GUIDE) | ACT_SEND_SELECT;
  }

  uint8_t confirmSelect(uint32_t now) {
    if (cursorIsFriends()) {
      friendCursor_ = 0;
      return setScreen(SCREEN_FRIENDS) | ACT_CURSOR_CHANGED;
    }
    return startGuide(MODE_DESTINATION, items_[cursor_].id, now);
  }

  uint8_t confirmFriend(uint32_t now) {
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
  CurrentPayload pendingRestore_ = {};
  bool hasPendingRestore_ = false;
  bool restoreDone_ = false;
};

}  // namespace guidy
