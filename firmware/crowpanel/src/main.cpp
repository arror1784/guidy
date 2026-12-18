// Guidy 나침반 - CrowPanel 2.1 (화면) 펌웨어
//
// 화면 흐름(시작 → [나침반 준비] → 선택 → 안내 → 도착)은 여기서 결정 (guidy::ScreenFlow).
// Heltec 은 목적지 목록(5초마다), 안내 대상의 방향·거리·도착(NAV), 상태(STATUS), 일행(PEERS), 보정 상태(CAL_INFO)를 보냄.
//
// 조작: 링 = 넘기기, 버튼 짧게(또는 터치) = 확정/돌아가기.
// 관리자 모드: 버튼을 누른 채 전원 켜기 → 관리자 메뉴 (나침반 보정·북쪽·위치 저장·도착 거리·GPS 전환·나가기)
//   일반 화면에서 길게(0.8~3초) = 여기 저장, 3초 이상 = 관리자 메뉴로. 보정 화면에서 길게 = 메뉴로
//
// 시리얼 시험 명령 (Heltec 없이 화면 확인용)
//   demo            : 시험용 목적지 3개 + 친구 1명 넣기
//   nav 450 120 0   : 안내 대상의 방향 45.0°, 거리 120m, 도착 0/1
//   fix 0|1|3       : GPS 상태 (0 없음, 1 있음, 3 가상)
//   s               : 현재 상태 출력
#include <Arduino.h>
#include <lvgl.h>

#include "board.h"
#include "guidy_flow.h"
#include "guidy_icons.h"
#include "guidy_protocol.h"
#include "ui.h"

using namespace guidy;

static HardwareSerial heltecLink(1);
static FrameParser parser;
static ScreenFlow flow;

static constexpr uint32_t kLinkTimeoutMs = 1500;
static constexpr uint32_t kLongPressMs = 800;
static constexpr uint32_t kVeryLongPressMs = 3000;

static uint32_t lastFrameAt = 0;
static NavPayload lastNav = {};
static ui::Status status = {false, false, 0, 3, false, 255};
static bool demoMode = false;            // 시리얼 demo 명령으로 켬 (연결 끊김 표시를 숨김)
static bool ignoreUntilRelease = false;  // 부팅 때 누르고 있던 버튼 (관리자 모드 진입)

// ---------------- 송신 ----------------

template <typename T>
static void send(MsgType type, const T &msg) {
  uint8_t buf[kMaxFrame];
  size_t n = encodeMessage(type, msg, buf, sizeof(buf));
  if (n) heltecLink.write(buf, n);
}

// ---------------- 화면 갱신 ----------------

static void friendName(uint8_t id, char *out, size_t cap) { snprintf(out, cap, "친구 %02X", id); }

// ---------------- 관리자 메뉴 / 보정 화면 ----------------

static bool calFlag(uint8_t f) { return flow.calInfo().flags & f; }

static int popcount8(uint8_t v) {
  int n = 0;
  for (; v; v &= v - 1) n++;
  return n;
}

// 비콘이 있는 목적지들 (bit = 목록 index)
static uint8_t beaconDestMask() {
  uint8_t m = 0;
  for (size_t i = 0; i < flow.destinationCount(); i++)
    if (flow.item(i)->beaconId) m |= static_cast<uint8_t>(1u << i);
  return m;
}

static void onceTag(char *out, size_t cap, bool done) {
  snprintf(out, cap, "최초 1회 · %s", done ? "완료" : "필요");
}

static void refreshAdmin() {
  const CalInfoPayload &ci = flow.calInfo();
  char tag[48] = "";
  ui::MenuItem m{"", "", tag, true};
  bool virt = calFlag(CALF_IMU_VIRTUAL);
  switch (flow.adminCursor()) {
    case ADMIN_ITEM_COMPASS:
      m = {"나침반 보정", "기기를 8자로 돌려\n센서 보정값 저장", tag, virt || calFlag(CALF_COMPASS_SAVED)};
      if (virt) snprintf(tag, sizeof(tag), "가상 센서 · 필요 없음");
      else onceTag(tag, sizeof(tag), m.tagOk);
      break;
    case ADMIN_ITEM_NORTH:
      m = {"북쪽 맞추기", "기기 정면을 북쪽에\n맞춰 방향 저장", tag, virt || calFlag(CALF_NORTH_SAVED)};
      if (virt) snprintf(tag, sizeof(tag), "가상 센서 · 필요 없음");
      else onceTag(tag, sizeof(tag), m.tagOk);
      break;
    case ADMIN_ITEM_POSITION: {
      int all = static_cast<int>(flow.destinationCount());
      int done = popcount8(ci.coordMask & static_cast<uint8_t>((1u << all) - 1));
      snprintf(tag, sizeof(tag), "최초 1회 · %d/%d 완료", done, all);
      m = {"위치 저장", "목적지 앞에 서서\nGPS 좌표 저장", tag, done == all};
      break;
    }
    case ADMIN_ITEM_BEACON: {
      uint8_t bm = beaconDestMask();
      int all = popcount8(bm), done = popcount8(ci.beaconCalMask & bm);
      snprintf(tag, sizeof(tag), "최초 1회 · %d/%d 완료", done, all);
      m = {"도착 거리", "도착 경계에 서서\n비콘 신호 측정", tag, done == all};
      break;
    }
    case ADMIN_ITEM_GPS:
      m = {"GPS 전환", calFlag(CALF_GPS_SIM) ? "지금: 가상 GPS\n버튼: 실제 GPS로" : "지금: 실제 GPS\n버튼: 가상 GPS로", "",
           true};
      break;
    default:
      m = {"나가기", "안내 화면으로\n(버튼 3초 = 이 메뉴)", "", true};
      break;
  }
  ui::setAdminMenu(m, flow.adminCursor(), ADMIN_ITEM_COUNT);
}

static void refreshCal() {
  const CalInfoPayload &ci = flow.calInfo();
  uint8_t kind = flow.calKind();
  bool mine = ci.kind == kind;  // Heltec 이 보낸 보정 상태가 지금 화면 것인지
  bool virt = calFlag(CALF_IMU_VIRTUAL);
  uint8_t acc = flow.compassAccuracy();
  char value[16] = "", unit[48] = "", item[kMaxName + 8] = "", note[40] = "";
  ui::CalView v{"", virt ? "가상 센서" : "최초 1회", "", value, unit, -1, item, note, true, flow.calItemCount()};
  size_t idx = flow.calDestIndex(flow.calCursor());
  const ListItemPayload *dest = flow.item(idx);
  if (flow.calCursorIsBack()) snprintf(item, sizeof(item), "뒤로");
  else if (dest) snprintf(item, sizeof(item), "%s", dest->name);

  switch (kind) {
    case CAL_COMPASS:
      v.title = "나침반 보정";
      v.guide = mine && ci.phase == CAL_DONE     ? "보정값을 센서에 저장했어요"
                : mine && ci.phase == CAL_FAILED ? "저장 실패 · 다시 해 주세요"
                                                 : "기기를 8자로 천천히 돌려 주세요\n여러 방향으로 기울이며";
      snprintf(value, sizeof(value), "%u/3", acc);
      snprintf(unit, sizeof(unit), "정확도 (3이 2초 유지되면 저장)");
      v.progress = mine ? ci.progress : 0;
      break;
    case CAL_NORTH:
      v.title = "북쪽 맞추기";
      v.guide = "기기 정면(화살표 위쪽)을\n진짜 북쪽으로 향하세요";
      snprintf(value, sizeof(value), "%d", (ci.headingDeci + 5) / 10 % 360);
      if (acc < 2) snprintf(unit, sizeof(unit), "나침반 보정 먼저 (정확도 %u/3)", acc);
      else snprintf(unit, sizeof(unit), "지금 방향(도) · 0 = 북쪽");
      if (!flow.calCursorIsBack()) snprintf(item, sizeof(item), "여기가 북쪽 · 저장");
      v.noteOk = virt || calFlag(CALF_NORTH_SAVED);
      snprintf(note, sizeof(note), "%s", virt ? "가상 센서" : v.noteOk ? "저장됨" : "아직 안 함");
      break;
    case CAL_POSITION:
      v.title = "위치 저장";
      v.guide = "목적지 앞에 서서\n버튼을 누르세요";
      if (calFlag(CALF_GPS_SIM)) {
        snprintf(value, sizeof(value), "--");
        snprintf(unit, sizeof(unit), "가상 GPS라 저장 안 됨");
      } else if (calFlag(CALF_GPS_FIX)) {
        snprintf(value, sizeof(value), "%u", ci.satellites);
        snprintf(unit, sizeof(unit), "위성 · GPS 잡힘");
      } else {
        snprintf(value, sizeof(value), "--");
        snprintf(unit, sizeof(unit), "GPS 찾는 중");
      }
      if (dest) {
        v.noteOk = ci.coordMask & (1u << idx);
        snprintf(note, sizeof(note), "%s", v.noteOk ? "저장됨" : "아직 안 함");
      }
      break;
    case CAL_BEACON: {
      v.title = "도착 거리";
      bool running = mine && ci.phase == CAL_RUNNING;
      bool thisOne = dest && ci.targetId == dest->id;
      v.guide = running ? "움직이지 마세요 · 측정 중" : "도착으로 칠 경계에 서서\n버튼 (5초 측정)";
      if (dest) {
        int8_t r = ci.rssi[idx];
        if (r == kNoRssi) snprintf(value, sizeof(value), "--");
        else snprintf(value, sizeof(value), "%d", r);
        snprintf(unit, sizeof(unit), "신호 dBm · 기준 %d", ci.threshold[idx]);
        v.noteOk = ci.beaconCalMask & (1u << idx);
        snprintf(note, sizeof(note), "%s", v.noteOk ? "보정됨" : "기본값 사용 중");
      }
      if (mine && thisOne && (running || ci.phase == CAL_DONE)) v.progress = ci.progress;
      break;
    }
    default:
      break;
  }
  ui::setCal(v);
}

static void refreshScreen() {
  ui::showScreen(flow.screen());
  char buf[kMaxName + 8];
  switch (flow.screen()) {
    case SCREEN_SELECT:
      if (flow.cursorIsFriends()) {
        ui::setSelect("친구 찾기", ICON_FRIEND, flow.cursor(), flow.itemCount());
      } else if (const ListItemPayload *it = flow.item(flow.cursor())) {
        ui::setSelect(it->name, it->icon, flow.cursor(), flow.itemCount());
      }
      break;
    case SCREEN_FRIENDS:
      if (flow.friendCursorIsBack()) {
        ui::setFriends(flow.friendItemCount() == 1 ? "아직 없어요 · 뒤로" : "뒤로", ICON_PIN, flow.friendCursor(),
                       flow.friendItemCount());
      } else {
        friendName(flow.friendId(flow.friendCursor()), buf, sizeof(buf));
        ui::setFriends(buf, ICON_FRIEND, flow.friendCursor(), flow.friendItemCount());
      }
      break;
    case SCREEN_ARRIVED:
      if (const ListItemPayload *it = flow.itemById(flow.selectedId())) ui::setArrived(it->name, it->icon);
      break;
    case SCREEN_WARMUP:
      ui::setWarmup(flow.compassAccuracy());
      break;
    case SCREEN_ADMIN:
      refreshAdmin();
      break;
    case SCREEN_CAL:
      refreshCal();
      break;
    default:
      break;
  }
}

static void refreshGuide() {
  if (flow.screen() != SCREEN_GUIDE) return;
  char name[kMaxName + 8] = "";
  if (flow.selectedMode() == MODE_PARTY) {
    friendName(flow.selectedId(), name, sizeof(name));
  } else if (const ListItemPayload *it = flow.itemById(flow.selectedId())) {
    snprintf(name, sizeof(name), "%s", it->name);
  }
  bool matches = lastNav.mode == flow.selectedMode() && lastNav.targetId == flow.selectedId();
  if (!matches) {
    ui::setGuide(name, 0, 0xFFFF, false, false);  // 아직 이 대상의 안내 정보가 안 옴
    return;
  }
  ui::setGuide(name, lastNav.relAngleDeci, lastNav.distanceM, lastNav.flags & NAV_FLAG_GPS_FIX,
               lastNav.flags & NAV_FLAG_TARGET_STALE);
}

// 관리자 동작 송신 + 짧은 알림
static void sendAdmin() {
  AdminPayload ad{flow.adminAction(), flow.adminTargetId()};
  send(MSG_ADMIN, ad);
  Serial.printf("[admin] action=%u target=%u\n", ad.action, ad.targetId);
  switch (ad.action) {
    case ADMIN_SAVE_HERE:
      ui::showToast("여기 저장 요청", 1500);
      break;
    case ADMIN_TOGGLE_SIM:
      ui::showToast("GPS 전환 요청", 1500);
      break;
    case ADMIN_NORTH_SET:
      ui::showToast("북쪽 저장 요청", 1500);
      break;
    default:
      break;
  }
}

// 흐름이 요청한 일 처리
static void apply(uint16_t act) {
  if (act & ACT_SEND_SELECT) {
    SelectPayload sel{flow.selectedMode(), flow.selectedId()};
    send(MSG_SELECT, sel);
    Serial.printf("[flow] select mode=%u id=%u\n", sel.mode, sel.targetId);
  }
  if (act & ACT_SEND_IDLE) send(MSG_SELECT, SelectPayload{MODE_IDLE, 0});
  if (act & ACT_REQUEST_LIST) send(MSG_LIST_REQ, ListReqPayload{0});
  if (act & ACT_SEND_ADMIN) sendAdmin();
  if (act & (ACT_SCREEN_CHANGED | ACT_CURSOR_CHANGED | ACT_LIST_CHANGED | ACT_CAL_CHANGED)) {
    refreshScreen();
    refreshGuide();
  }
  if (act & ACT_SCREEN_CHANGED) Serial.printf("[flow] screen=%u\n", flow.screen());
}

// ---------------- 수신 ----------------

static void handleFrame() {
  uint32_t now = millis();
  lastFrameAt = now;
  switch (parser.type()) {
    case MSG_NAV: {
      NavPayload nav{};
      if (!parser.payloadAs(nav)) return;
      lastNav = nav;
      apply(flow.onNav(nav, now));
      refreshGuide();
      break;
    }
    case MSG_STATUS: {
      StatusPayload st{};
      if (!parser.payloadAs(st)) return;
      status.versionMismatch = st.protocolVersion != PROTOCOL_VERSION;
      status.batteryPct = st.batteryPct;
      status.gpsFix = st.gpsFix;
      status.compassAccuracy = st.compassAccuracy;
      apply(flow.onStatus(st.compassAccuracy, now));
      if (flow.screen() == SCREEN_WARMUP) ui::setWarmup(st.compassAccuracy);
      if (flow.screen() == SCREEN_CAL) refreshCal();
      // 비콘 RSSI 줄은 관리자 모드에서만 (일반 사용자 화면에는 안 보이게, 2026-12-14)
      if ((st.debugFlags & DEBUG_SHOW_BEACON) && flow.admin()) {
        char dbg[32];
        if (st.beaconRssi == kNoRssi)
          snprintf(dbg, sizeof(dbg), "BLE -- / %d", st.beaconThreshold);
        else
          snprintf(dbg, sizeof(dbg), "BLE %d / %d", st.beaconRssi, st.beaconThreshold);
        ui::setDebug(dbg);
      } else {
        ui::setDebug("");
      }
      break;
    }
    case MSG_NAME: {  // Heltec 이 보내는 짧은 알림 (예: 관리자 저장 결과)
      NamePayload np{};
      if (!parser.payloadAs(np)) return;
      np.name[kMaxName - 1] = '\0';
      if (np.name[0]) ui::showToast(np.name, 2000);  // 이름은 copyUtf8 로 보내므로 글자 경계에서 끝남
      break;
    }
    case MSG_LIST_ITEM: {
      ListItemPayload it{};
      if (!parser.payloadAs(it)) return;
      apply(flow.onListItem(it, now));
      break;
    }
    case MSG_CURRENT: {  // 재부팅 직후 Heltec 이 안내 중이던 대상 → 시작 화면에서 바로 복원
      CurrentPayload c{};
      if (!parser.payloadAs(c)) return;
      uint16_t act = flow.onCurrent(c, now);
      if (act & ACT_SCREEN_CHANGED) Serial.printf("[flow] restored mode=%u id=%u\n", c.mode, c.targetId);
      apply(act);
      break;
    }
    case MSG_CAL_INFO: {
      CalInfoPayload ci{};
      if (!parser.payloadAs(ci)) return;
      apply(flow.onCalInfo(ci, now));
      break;
    }
    case MSG_PEERS: {
      PeersPayload p{};
      if (!parser.payloadAs(p)) return;
      apply(flow.onPeers(p, now));
      break;
    }
    default:
      break;
  }
}

static void pollLink() {
  while (heltecLink.available()) {
    if (parser.feed(static_cast<uint8_t>(heltecLink.read()))) handleFrame();
    while (parser.poll()) handleFrame();
  }
  bool up = lastFrameAt != 0 && millis() - lastFrameAt < kLinkTimeoutMs;
  // 연결이 끊겼다 돌아오면(Heltec 재부팅 등) 안내 중인 대상을 한 번 다시 알려 줌 → Heltec 의 '안내 중' 상태 복구
  static bool wasUp = false;
  if (up && !wasUp && (flow.screen() == SCREEN_GUIDE || flow.screen() == SCREEN_ARRIVED))
    apply(ACT_SEND_SELECT);
  wasUp = up;
  status.linkUp = demoMode || up;
  status.admin = flow.admin();
  ui::setStatus(status);
}

// ---------------- 입력 ----------------

static void pollInput() {
  uint32_t now = millis();
  int8_t step = board::pollEncoder();
  while (step > 0) {
    apply(flow.onInput(INPUT_ROTATE_CW, now));
    step--;
  }
  while (step < 0) {
    apply(flow.onInput(INPUT_ROTATE_CCW, now));
    step++;
  }

  if (board::pollTap()) apply(flow.onInput(INPUT_TAP, now));

  // 짧게(<0.8초) / 길게(0.8~3초, 뗄 때) / 3초 이상(누르는 중)
  static bool wasPressed = false;
  static bool veryLongSent = false;
  static uint32_t pressedAt = 0;
  bool pressed = board::buttonPressed();
  // 관리자 모드로 켜려고 누르고 있던 버튼은 한 번 뗄 때까지 무시 (안 그러면 뗄 때 '여기 저장'·GPS 전환이 실행됨)
  if (ignoreUntilRelease) {
    if (!pressed) ignoreUntilRelease = false;
    wasPressed = false;
    return;
  }
  if (pressed && !wasPressed) {
    pressedAt = now;
    veryLongSent = false;
  }
  // 누르기 시작 시각을 갱신한 뒤에 계산 (먼저 계산하면 직전 누름 기준이 되어 3초 지난 뒤 누르자마자 '3초 누름'이 됨)
  uint32_t held = now - pressedAt;
  if (pressed && !veryLongSent && held >= kVeryLongPressMs) {
    veryLongSent = true;
    apply(flow.onInput(INPUT_VERY_LONG_PRESS, now));
  }
  if (!pressed && wasPressed && !veryLongSent)
    apply(flow.onInput(held >= kLongPressMs ? INPUT_LONG_PRESS : INPUT_SHORT_PRESS, now));
  wasPressed = pressed;
}

// ---------------- 시리얼 시험 명령 ----------------

static ListItemPayload demoItem(uint8_t index, uint8_t id, const char *name, Icon icon, uint8_t beacon) {
  ListItemPayload it{};
  it.index = index;
  it.count = 3;
  it.id = id;
  it.icon = icon;
  it.beaconId = beacon;
  snprintf(it.name, sizeof(it.name), "%s", name);
  return it;
}

static void handleCommand(const String &cmd) {
  uint32_t now = millis();
  if (cmd == "demo") {
    demoMode = true;
    apply(flow.onListItem(demoItem(0, 1, "공대", ICON_GEAR, 1), now));
    apply(flow.onListItem(demoItem(1, 2, "인사례 교양동", ICON_BOOK, 2), now));
    apply(flow.onListItem(demoItem(2, 3, "운동장", ICON_BALL, 3), now));
    PeersPayload p{};
    p.count = 1;
    p.peers[0].deviceId = 0x74;
    apply(flow.onPeers(p, now));
    apply(flow.onStatus(3, now));
    status.gpsFix = 2;
    status.batteryPct = 80;
    Serial.println("[demo] list + 1 friend loaded");
  } else if (cmd.startsWith("nav")) {
    int ang = 0, dist = 0, arr = 0;
    sscanf(cmd.c_str(), "nav %d %d %d", &ang, &dist, &arr);
    NavPayload nav{};
    nav.mode = flow.selectedMode();
    nav.targetId = flow.selectedId();
    nav.relAngleDeci = static_cast<int16_t>(ang);
    nav.distanceM = static_cast<uint16_t>(dist);
    nav.flags = NAV_FLAG_GPS_FIX | (arr ? NAV_FLAG_ARRIVED : 0);
    lastNav = nav;
    apply(flow.onNav(nav, now));
    refreshGuide();
  } else if (cmd.startsWith("fix")) {
    status.gpsFix = static_cast<uint8_t>(cmd.substring(3).toInt());
  } else if (cmd == "s") {
    Serial.printf("[state] screen=%u cursor=%u/%u selected=%u/%u admin=%d list=%d link=%d\n", flow.screen(),
                  (unsigned)flow.cursor(), (unsigned)flow.itemCount(), flow.selectedMode(), flow.selectedId(),
                  flow.admin(), flow.listComplete(), status.linkUp);
  } else if (cmd.length()) {
    Serial.println("commands: demo | nav <angDeci> <distM> <arrived 0/1> | fix 0|1|3 | s");
  }
}

static void pollSerial() {
  static String line;
  while (Serial.available()) {
    char c = static_cast<char>(Serial.read());
    if (c == '\n' || c == '\r') {
      line.trim();
      handleCommand(line);
      line = "";
    } else if (line.length() < 40) {
      line += c;
    }
  }
}

// ---------------- 부팅 ----------------

void setup() {
  Serial.begin(115200);
  board::begin();

  // 관리자 모드: 전원 켤 때 버튼을 누르고 있으면 (0.3초 동안 확인)
  bool admin = false;
  uint32_t t0 = millis();
  while (millis() - t0 < 300) {
    admin = board::buttonPressed();
    delay(10);
  }

  ignoreUntilRelease = admin;
  ui::create();
  heltecLink.begin(115200, SERIAL_8N1, board::PIN_LINK_RX, board::PIN_LINK_TX);
  flow.begin(millis(), admin);
  ui::setStatus(status);
  Serial.printf("[guidy] crowpanel boot, protocol v%u, admin=%d\n", PROTOCOL_VERSION, admin);
}

void loop() {
  uint32_t now = millis();
  pollLink();
  pollInput();
  pollSerial();
  apply(flow.tick(now));
  ui::tick(now);

  static uint32_t lastLog = 0;
  if (now - lastLog >= 2000) {
    lastLog = now;
    board::FlushStats fs = board::takeFlushStats();
    Serial.printf("[link] frames=%lu crc_err=%lu up=%d screen=%u | draw frames=%lu maxArea=%.1f%% maxFlush=%.1fms\n",
                  parser.frames(), parser.crcErrors(), status.linkUp, flow.screen(), (unsigned long)fs.frames,
                  100.0f * fs.maxFramePixels / (480.0f * 480.0f), fs.maxFrameUs / 1000.0f);
  }

  lv_timer_handler();
  delay(1);
}
