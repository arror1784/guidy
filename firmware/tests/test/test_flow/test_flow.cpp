#include <unity.h>
#include <string.h>

#include "guidy_arrow.h"
#include "guidy_flow.h"
#include "guidy_icons.h"

using namespace guidy;

void setUp() {}
void tearDown() {}

// ---------- 도우미 ----------

static ListItemPayload item(uint8_t index, uint8_t count, uint8_t id, const char *name, uint8_t beacon = 0) {
  ListItemPayload it{};
  it.index = index;
  it.count = count;
  it.id = id;
  it.icon = ICON_COASTER;
  it.beaconId = beacon;
  strncpy(it.name, name, kMaxName - 1);
  return it;
}

static void loadList(ScreenFlow &f, uint32_t now) {
  f.onListItem(item(0, 3, 10, "와일드스톰", 1), now);
  f.onListItem(item(1, 3, 11, "후룸라이드", 2), now);
  f.onListItem(item(2, 3, 12, "슈퍼바이킹", 3), now);
}

static NavPayload nav(uint8_t mode, uint8_t target, bool arrived) {
  NavPayload n{};
  n.mode = mode;
  n.targetId = target;
  n.flags = arrived ? NAV_FLAG_ARRIVED : 0;
  return n;
}

static ScreenFlow readyAtSelect(bool admin = false) {
  ScreenFlow f;
  f.begin(0, admin);
  loadList(f, 100);
  return f;
}

static ScreenFlow guidingFirst() {
  ScreenFlow f = readyAtSelect();
  f.onInput(INPUT_SHORT_PRESS, 200);  // 0번(와일드스톰) 확정
  return f;
}

// ---------- 시작 화면 ----------

void test_start_goes_to_select_when_list_complete() {
  ScreenFlow f;
  f.begin(0, false);
  TEST_ASSERT_EQUAL(SCREEN_START, f.screen());
  f.onListItem(item(0, 2, 1, "A"), 10);
  TEST_ASSERT_EQUAL(SCREEN_START, f.screen());  // 아직 반만 받음
  uint8_t a = f.onListItem(item(1, 2, 2, "B"), 20);
  TEST_ASSERT_EQUAL(SCREEN_SELECT, f.screen());
  TEST_ASSERT_TRUE(a & ACT_SCREEN_CHANGED);
  TEST_ASSERT_TRUE(f.listComplete());
}

void test_start_goes_to_select_after_3s_without_list() {
  ScreenFlow f;
  f.begin(0, false);
  f.tick(2999);
  TEST_ASSERT_EQUAL(SCREEN_START, f.screen());
  f.tick(3000);
  TEST_ASSERT_EQUAL(SCREEN_SELECT, f.screen());
  TEST_ASSERT_EQUAL(0, f.destinationCount());
  TEST_ASSERT_EQUAL(1, f.itemCount());  // 친구 찾기만
  TEST_ASSERT_TRUE(f.cursorIsFriends());
}

void test_start_requests_list_periodically_until_complete() {
  ScreenFlow f;
  f.begin(0, false);
  TEST_ASSERT_TRUE(f.tick(1000) & ACT_REQUEST_LIST);
  TEST_ASSERT_FALSE(f.tick(1100) & ACT_REQUEST_LIST);  // 너무 자주는 안 보냄
  loadList(f, 1200);
  TEST_ASSERT_FALSE(f.tick(5000) & ACT_REQUEST_LIST);
}

// ---------- 선택 화면 ----------

void test_ring_cycles_items_including_friends() {
  ScreenFlow f = readyAtSelect();
  TEST_ASSERT_EQUAL(4, f.itemCount());
  TEST_ASSERT_EQUAL(0, f.cursor());
  f.onInput(INPUT_ROTATE_CCW, 200);
  TEST_ASSERT_EQUAL(3, f.cursor());
  TEST_ASSERT_TRUE(f.cursorIsFriends());
  f.onInput(INPUT_ROTATE_CW, 210);
  TEST_ASSERT_EQUAL(0, f.cursor());
  uint8_t a = f.onInput(INPUT_ROTATE_CW, 220);
  TEST_ASSERT_EQUAL(1, f.cursor());
  TEST_ASSERT_TRUE(a & ACT_CURSOR_CHANGED);
  TEST_ASSERT_EQUAL_STRING("후룸라이드", f.item(1)->name);
}

void test_confirm_sends_select_and_enters_guide() {
  ScreenFlow f = readyAtSelect();
  f.onInput(INPUT_ROTATE_CW, 200);
  uint8_t a = f.onInput(INPUT_TAP, 210);  // 터치도 확정
  TEST_ASSERT_TRUE(a & ACT_SEND_SELECT);
  TEST_ASSERT_EQUAL(SCREEN_GUIDE, f.screen());
  TEST_ASSERT_EQUAL(MODE_DESTINATION, f.selectedMode());
  TEST_ASSERT_EQUAL(11, f.selectedId());
}

void test_guide_short_press_returns_to_select() {
  ScreenFlow f = guidingFirst();
  f.onInput(INPUT_SHORT_PRESS, 300);
  TEST_ASSERT_EQUAL(SCREEN_SELECT, f.screen());
}

// ---------- 도착 판정 ----------

void test_arrival_requires_matching_target() {
  ScreenFlow f = guidingFirst();
  f.onNav(nav(MODE_DESTINATION, 11, true), 300);  // 다른 목적지의 도착 → 무시
  TEST_ASSERT_EQUAL(SCREEN_GUIDE, f.screen());
  f.onNav(nav(MODE_DESTINATION, 10, false), 310);
  TEST_ASSERT_EQUAL(SCREEN_GUIDE, f.screen());
  uint8_t a = f.onNav(nav(MODE_DESTINATION, 10, true), 320);
  TEST_ASSERT_EQUAL(SCREEN_ARRIVED, f.screen());
  TEST_ASSERT_TRUE(a & ACT_SCREEN_CHANGED);
}

void test_already_at_beacon_arrives_immediately() {
  // 비콘 옆에서 안내를 시작하면 첫 프레임부터 도착 (실물에서 발견한 문제)
  ScreenFlow f = guidingFirst();
  f.onNav(nav(MODE_DESTINATION, 10, true), 300);
  TEST_ASSERT_EQUAL(SCREEN_ARRIVED, f.screen());
}

void test_stale_arrival_of_previous_target_is_ignored() {
  ScreenFlow f = guidingFirst();
  f.onNav(nav(MODE_DESTINATION, 10, true), 310);  // 와일드스톰 도착
  f.onInput(INPUT_SHORT_PRESS, 400);              // 선택 화면 (커서 = 다음 항목)
  TEST_ASSERT_EQUAL(1, f.cursor());
  f.onInput(INPUT_SHORT_PRESS, 410);  // 후룸라이드 확정
  TEST_ASSERT_EQUAL(11, f.selectedId());
  // 이미 보내진 이전 목적지의 '도착' 프레임이 늦게 도착 → 무시
  f.onNav(nav(MODE_DESTINATION, 10, true), 420);
  TEST_ASSERT_EQUAL(SCREEN_GUIDE, f.screen());
  f.onNav(nav(MODE_DESTINATION, 11, false), 430);
  TEST_ASSERT_EQUAL(SCREEN_GUIDE, f.screen());
}

void test_party_mode_never_shows_arrived() {
  ScreenFlow f = readyAtSelect();
  PeersPayload p{};
  p.count = 1;
  p.peers[0].deviceId = 0x31;
  f.onPeers(p, 150);
  f.onInput(INPUT_ROTATE_CCW, 200);
  f.onInput(INPUT_SHORT_PRESS, 210);
  f.onInput(INPUT_SHORT_PRESS, 220);  // 친구 31
  TEST_ASSERT_EQUAL(MODE_PARTY, f.selectedMode());
  f.onNav(nav(MODE_PARTY, 0x31, true), 230);
  TEST_ASSERT_EQUAL(SCREEN_GUIDE, f.screen());
}

void test_arrived_press_goes_to_select_with_next_item() {
  ScreenFlow f = guidingFirst();
  f.onNav(nav(MODE_DESTINATION, 10, true), 310);
  f.onInput(INPUT_TAP, 400);
  TEST_ASSERT_EQUAL(SCREEN_SELECT, f.screen());
  TEST_ASSERT_EQUAL(1, f.cursor());
}

// ---------- 재동기화 ----------

void test_target_mismatch_resends_select_throttled() {
  ScreenFlow f = guidingFirst();
  // Heltec 재부팅: 기본 대상(0번이 아닌 다른 id)으로 안내 중
  uint8_t a = f.onNav(nav(MODE_DESTINATION, 99, false), 1300);
  TEST_ASSERT_TRUE(a & ACT_SEND_SELECT);
  a = f.onNav(nav(MODE_DESTINATION, 99, false), 1400);
  TEST_ASSERT_FALSE(a & ACT_SEND_SELECT);  // 1초 안에는 다시 안 보냄
  a = f.onNav(nav(MODE_DESTINATION, 99, false), 2400);
  TEST_ASSERT_TRUE(a & ACT_SEND_SELECT);
  a = f.onNav(nav(MODE_DESTINATION, 10, false), 2500);
  TEST_ASSERT_FALSE(a & ACT_SEND_SELECT);
}

void test_list_rebroadcast_with_new_names_updates_items() {
  ScreenFlow f = readyAtSelect();
  f.onListItem(item(0, 3, 10, "자이언트드롭", 1), 5000);
  TEST_ASSERT_EQUAL_STRING("자이언트드롭", f.item(0)->name);
  TEST_ASSERT_TRUE(f.listComplete());
}

void test_list_shrinks_clamps_cursor() {
  ScreenFlow f = readyAtSelect();
  f.onInput(INPUT_ROTATE_CW, 200);
  f.onInput(INPUT_ROTATE_CW, 210);  // 커서 2
  f.onListItem(item(0, 1, 10, "와일드스톰"), 5000);
  TEST_ASSERT_TRUE(f.cursor() < f.itemCount());
}

// ---------- 친구 찾기 ----------

static PeersPayload peers(uint8_t n) {
  PeersPayload p{};
  p.count = n;
  for (uint8_t i = 0; i < n; i++) p.peers[i].deviceId = static_cast<uint8_t>(0x30 + i);
  return p;
}

void test_friends_list_cycles_and_selects_peer() {
  ScreenFlow f = readyAtSelect();
  f.onPeers(peers(2), 150);
  f.onInput(INPUT_ROTATE_CCW, 200);  // 친구 찾기
  f.onInput(INPUT_SHORT_PRESS, 210);
  TEST_ASSERT_EQUAL(SCREEN_FRIENDS, f.screen());
  TEST_ASSERT_EQUAL(3, f.friendItemCount());  // 2명 + 뒤로
  f.onInput(INPUT_ROTATE_CW, 220);
  uint8_t a = f.onInput(INPUT_SHORT_PRESS, 230);
  TEST_ASSERT_TRUE(a & ACT_SEND_SELECT);
  TEST_ASSERT_EQUAL(SCREEN_GUIDE, f.screen());
  TEST_ASSERT_EQUAL(MODE_PARTY, f.selectedMode());
  TEST_ASSERT_EQUAL(0x31, f.selectedId());
  // 일행 모드에서는 도착 화면으로 가지 않음
  f.onNav(nav(MODE_PARTY, 0x31, false), 240);
  f.onNav(nav(MODE_PARTY, 0x31, true), 250);
  TEST_ASSERT_EQUAL(SCREEN_GUIDE, f.screen());
}

void test_friends_empty_back_item_returns_to_select() {
  ScreenFlow f = readyAtSelect();
  f.onInput(INPUT_ROTATE_CCW, 200);
  f.onInput(INPUT_SHORT_PRESS, 210);
  TEST_ASSERT_EQUAL(SCREEN_FRIENDS, f.screen());
  TEST_ASSERT_EQUAL(1, f.friendItemCount());
  TEST_ASSERT_TRUE(f.friendCursorIsBack());
  f.onInput(INPUT_SHORT_PRESS, 220);
  TEST_ASSERT_EQUAL(SCREEN_SELECT, f.screen());
}

// ---------- 관리자 ----------

void test_visitor_long_press_acts_as_short_and_no_admin_action() {
  ScreenFlow f = readyAtSelect(false);
  uint8_t a = f.onInput(INPUT_VERY_LONG_PRESS, 200);
  TEST_ASSERT_EQUAL(0, a & (ACT_ADMIN_SAVE | ACT_ADMIN_TOGGLE_SIM));
  TEST_ASSERT_EQUAL(SCREEN_SELECT, f.screen());
  a = f.onInput(INPUT_LONG_PRESS, 210);
  TEST_ASSERT_EQUAL(0, a & (ACT_ADMIN_SAVE | ACT_ADMIN_TOGGLE_SIM));
  TEST_ASSERT_EQUAL(SCREEN_GUIDE, f.screen());  // 길게 = 짧게와 같은 확정
}

void test_admin_actions() {
  ScreenFlow f = readyAtSelect(true);
  TEST_ASSERT_TRUE(f.admin());
  f.onInput(INPUT_ROTATE_CW, 200);
  uint8_t a = f.onInput(INPUT_LONG_PRESS, 210);
  TEST_ASSERT_TRUE(a & ACT_ADMIN_SAVE);
  TEST_ASSERT_EQUAL(11, f.adminTargetId());  // 커서 위 목적지
  TEST_ASSERT_EQUAL(SCREEN_SELECT, f.screen());
  a = f.onInput(INPUT_VERY_LONG_PRESS, 220);
  TEST_ASSERT_TRUE(a & ACT_ADMIN_TOGGLE_SIM);
}

void test_inputs_ignored_on_start_screen() {
  ScreenFlow f;
  f.begin(0, false);
  uint8_t a = f.onInput(INPUT_SHORT_PRESS, 10);
  TEST_ASSERT_EQUAL(SCREEN_START, f.screen());
  TEST_ASSERT_FALSE(a & ACT_SEND_SELECT);
}

// ---------- 화살표 / 아이콘 ----------

void test_arrow_frame_basic_and_hysteresis() {
  ArrowFrame af(32, 20);
  TEST_ASSERT_EQUAL(0, af.update(0));
  TEST_ASSERT_EQUAL(8, af.update(900));
  // 8번 칸(90°) 경계는 95.625°. 2° 히스테리시스 안쪽에서 흔들려도 유지
  TEST_ASSERT_EQUAL(8, af.update(970));
  TEST_ASSERT_EQUAL(8, af.update(950));
  TEST_ASSERT_EQUAL(8, af.update(975));
  // 확실히 넘어가면 바뀜
  TEST_ASSERT_EQUAL(9, af.update(990));
  TEST_ASSERT_EQUAL(9, af.update(950));  // 반대로도 히스테리시스
  TEST_ASSERT_EQUAL(31, af.update(-110));
  TEST_ASSERT_EQUAL(0, af.update(3600 + 10));
}

void test_icon_keys() {
  TEST_ASSERT_EQUAL(ICON_FLUME, iconFromKey("flume"));
  TEST_ASSERT_EQUAL(ICON_PIN, iconFromKey("unknown-ride"));
  TEST_ASSERT_EQUAL(ICON_PIN, iconFromKey(nullptr));
  TEST_ASSERT_EQUAL(ICON_PIN, iconOrPin(200));
  TEST_ASSERT_EQUAL_STRING("viking", iconKey(ICON_VIKING));
}


// ---------- CrowPanel 재부팅 복원 ----------

static CurrentPayload current(uint8_t mode, uint8_t id, bool active) {
  CurrentPayload c{};
  c.mode = mode;
  c.targetId = id;
  c.active = active ? 1 : 0;
  return c;
}

void test_boot_restores_active_guide_without_resending_select() {
  ScreenFlow f;
  f.begin(0, false);
  f.onListItem(item(0, 3, 10, "와일드스톰", 1), 100);
  f.onListItem(item(1, 3, 11, "후룸라이드", 2), 100);
  // 목록이 다 오기 전에 상태가 와도 기억했다가
  uint8_t a = f.onCurrent(current(MODE_DESTINATION, 11, true), 100);
  TEST_ASSERT_FALSE(a & ACT_SEND_SELECT);
  a = f.onListItem(item(2, 3, 12, "슈퍼바이킹", 3), 110);
  TEST_ASSERT_EQUAL(SCREEN_GUIDE, f.screen());
  TEST_ASSERT_EQUAL(11, f.selectedId());
  TEST_ASSERT_FALSE(a & ACT_SEND_SELECT);  // 다시 보내면 가상 GPS 가 처음부터 걸음
  TEST_ASSERT_EQUAL(1, f.cursor());        // 돌아가면 그 목적지에 커서
}

void test_boot_inactive_state_goes_to_select() {
  ScreenFlow f;
  f.begin(0, false);
  loadList(f, 100);
  f.onCurrent(current(MODE_DESTINATION, 11, false), 110);
  TEST_ASSERT_EQUAL(SCREEN_SELECT, f.screen());
}

void test_boot_restores_friend_guide() {
  ScreenFlow f;
  f.begin(0, false);
  f.onCurrent(current(MODE_PARTY, 0x31, true), 100);
  loadList(f, 110);
  TEST_ASSERT_EQUAL(SCREEN_GUIDE, f.screen());
  TEST_ASSERT_EQUAL(MODE_PARTY, f.selectedMode());
  TEST_ASSERT_EQUAL(0x31, f.selectedId());
}

void test_current_is_ignored_after_boot() {
  ScreenFlow f = readyAtSelect();  // 이미 선택 화면
  f.onCurrent(current(MODE_DESTINATION, 11, true), 300);
  TEST_ASSERT_EQUAL(SCREEN_SELECT, f.screen());
}

void test_restore_unknown_target_falls_back_to_select() {
  ScreenFlow f;
  f.begin(0, false);
  f.onCurrent(current(MODE_DESTINATION, 99, true), 100);
  loadList(f, 110);
  TEST_ASSERT_EQUAL(SCREEN_SELECT, f.screen());
}

void test_leaving_guide_sends_idle() {
  ScreenFlow f = guidingFirst();
  uint8_t a = f.onInput(INPUT_SHORT_PRESS, 300);
  TEST_ASSERT_TRUE(a & ACT_SEND_IDLE);
  ScreenFlow g = guidingFirst();
  g.onNav(nav(MODE_DESTINATION, 10, true), 300);  // 도착
  a = g.onInput(INPUT_SHORT_PRESS, 400);
  TEST_ASSERT_TRUE(a & ACT_SEND_IDLE);
}

int main(int, char **) {
  UNITY_BEGIN();
  RUN_TEST(test_start_goes_to_select_when_list_complete);
  RUN_TEST(test_start_goes_to_select_after_3s_without_list);
  RUN_TEST(test_start_requests_list_periodically_until_complete);
  RUN_TEST(test_ring_cycles_items_including_friends);
  RUN_TEST(test_confirm_sends_select_and_enters_guide);
  RUN_TEST(test_guide_short_press_returns_to_select);
  RUN_TEST(test_arrival_requires_matching_target);
  RUN_TEST(test_already_at_beacon_arrives_immediately);
  RUN_TEST(test_stale_arrival_of_previous_target_is_ignored);
  RUN_TEST(test_party_mode_never_shows_arrived);
  RUN_TEST(test_arrived_press_goes_to_select_with_next_item);
  RUN_TEST(test_target_mismatch_resends_select_throttled);
  RUN_TEST(test_list_rebroadcast_with_new_names_updates_items);
  RUN_TEST(test_list_shrinks_clamps_cursor);
  RUN_TEST(test_friends_list_cycles_and_selects_peer);
  RUN_TEST(test_friends_empty_back_item_returns_to_select);
  RUN_TEST(test_visitor_long_press_acts_as_short_and_no_admin_action);
  RUN_TEST(test_admin_actions);
  RUN_TEST(test_inputs_ignored_on_start_screen);
  RUN_TEST(test_arrow_frame_basic_and_hysteresis);
  RUN_TEST(test_icon_keys);
  RUN_TEST(test_boot_restores_active_guide_without_resending_select);
  RUN_TEST(test_boot_inactive_state_goes_to_select);
  RUN_TEST(test_boot_restores_friend_guide);
  RUN_TEST(test_current_is_ignored_after_boot);
  RUN_TEST(test_restore_unknown_target_falls_back_to_select);
  RUN_TEST(test_leaving_guide_sends_idle);
  return UNITY_END();
}
