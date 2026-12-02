// Guidy 나침반 - CrowPanel 2.1 (화면) 펌웨어
//
// 원칙: 계산은 Heltec 이 하고, 여기서는 받은 값을 그리고 입력만 돌려보냄.
// 마일스톤 1: Heltec 없이 켜면 "NO LINK - DEMO" 상태로 링을 돌려 화살표를 움직일 수 있음.
// Heltec 이 연결되면 NAV/STATUS/NAME 프레임 값으로 화살표·거리·이름·안내 문구를 그림.
#include <Arduino.h>
#include <lvgl.h>

#include "board.h"
#include "guidy_protocol.h"
#include "ui.h"

using namespace guidy;

static HardwareSerial heltecLink(1);
static FrameParser parser;

static constexpr uint32_t kLinkTimeoutMs = 1500;
static constexpr uint32_t kLongPressMs = 800;
static constexpr uint32_t kVeryLongPressMs = 3000;

static uint32_t lastNavAt = 0;
static bool linkUp = false;
static int16_t demoAngleDeci = 0;
static int demoSteps = 0;
static int demoClicks = 0;  // 데모 화면 가운데에 누적 칸 수 표시 (링 칸 수 측정용)
static uint8_t lastNavFlags = 0;
static uint8_t compassAccuracy = 3;

// 안내 문구 우선순위: 연결 끊김 > 일행 신호 끊김 > GPS 없음 > 나침반 보정 필요
static void updateNotice() {
  if (!linkUp) ui::setNotice("NO LINK - DEMO");
  else if (lastNavFlags & NAV_FLAG_TARGET_STALE) ui::setNotice("SIGNAL LOST");
  else if (!(lastNavFlags & NAV_FLAG_GPS_FIX)) ui::setNotice("NO GPS - SHOWING NORTH");
  else if (compassAccuracy < 2) ui::setNotice("CALIBRATE: FIGURE 8");
  else ui::setNotice("");
}

static void sendInput(InputEvent ev) {
  InputPayload in{};
  in.event = ev;
  uint8_t buf[kMaxFrame];
  size_t n = encodeMessage(MSG_INPUT, in, buf, sizeof(buf));
  heltecLink.write(buf, n);
}

static void handleFrame() {
  switch (parser.type()) {
    case MSG_NAV: {
      NavPayload nav{};
      if (!parser.payloadAs(nav)) return;
      lastNavAt = millis();
      lastNavFlags = nav.flags;
      ui::setMode(nav.mode);
      ui::setArrow(nav.relAngleDeci);
      ui::setArrived(nav.flags & NAV_FLAG_ARRIVED);
      if (!(nav.flags & NAV_FLAG_ARRIVED)) ui::setDistance(nav.distanceM);
      break;
    }
    case MSG_STATUS: {
      StatusPayload st{};
      if (!parser.payloadAs(st)) return;
      if (st.protocolVersion != PROTOCOL_VERSION) {
        Serial.printf("[link] protocol mismatch: heltec v%u, panel v%u\n", st.protocolVersion, PROTOCOL_VERSION);
      }
      compassAccuracy = st.compassAccuracy;
      ui::setStatus(st.batteryPct, st.gpsFix, st.satellites, st.compassAccuracy);
      if (st.debugFlags & DEBUG_SHOW_BEACON) {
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
    case MSG_NAME: {
      NamePayload np{};
      if (!parser.payloadAs(np)) return;
      np.name[kMaxName - 1] = '\0';
      ui::setName(np.name);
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
  bool up = lastNavAt != 0 && millis() - lastNavAt < kLinkTimeoutMs;
  if (up != linkUp) {
    linkUp = up;
    if (!up) {
      ui::setMode(0);
      ui::setArrived(false);
      ui::setDistance(0xFFFF);
    }
  }
  updateNotice();
}

static void pollInput() {
  int8_t step = board::pollEncoder();
  if (step) {
    sendInput(step > 0 ? INPUT_ROTATE_CW : INPUT_ROTATE_CCW);
    Serial.printf("[enc] step %+d net=%ld\n", step, (long)board::encoderNet());
    if (!linkUp) {  // 데모: 링 한 바퀴 = 화살표 한 바퀴
      demoSteps = (demoSteps + step + board::kEncoderDetentsPerRev) % board::kEncoderDetentsPerRev;
      demoAngleDeci = static_cast<int16_t>(demoSteps * 3600 / board::kEncoderDetentsPerRev);
      demoClicks += step;
      ui::setDistance(static_cast<uint16_t>(demoClicks < 0 ? -demoClicks : demoClicks));  // 데모: 가운데 숫자 = 누적 칸 수
      ui::setArrow(demoAngleDeci);
    }
  }

  // 짧게(<0.8초) = 모드 전환, 길게(0.8~3초, 뗄 때) = 현재 위치 저장, 3초 이상 = 실제/가상 GPS 전환
  static bool wasPressed = false;
  static bool veryLongSent = false;
  static uint32_t pressedAt = 0;
  bool pressed = board::buttonPressed();
  uint32_t held = millis() - pressedAt;
  if (pressed && !wasPressed) {
    pressedAt = millis();
    veryLongSent = false;
  }
  if (pressed && !veryLongSent && held >= kVeryLongPressMs) {
    veryLongSent = true;
    sendInput(INPUT_VERY_LONG_PRESS);
  }
  if (!pressed && wasPressed && !veryLongSent) sendInput(held >= kLongPressMs ? INPUT_LONG_PRESS : INPUT_SHORT_PRESS);
  wasPressed = pressed;
}

void setup() {
  Serial.begin(115200);
  board::begin();
  ui::create();
  updateNotice();
  heltecLink.begin(115200, SERIAL_8N1, board::PIN_LINK_RX, board::PIN_LINK_TX);
  Serial.println("[guidy] crowpanel boot");
}

void loop() {
  pollLink();
  pollInput();

  static uint32_t lastLog = 0;
  if (millis() - lastLog >= 2000) {
    lastLog = millis();
    Serial.printf("[link] frames=%lu crc_err=%lu len_err=%lu up=%d enc_transitions=%lu\n", parser.frames(),
                  parser.crcErrors(), parser.lenErrors(), linkUp, board::encoderTransitions());
  }

  lv_timer_handler();
  delay(1);
}
