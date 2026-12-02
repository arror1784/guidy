// Guidy 나침반 - Heltec V4 (두뇌) 펌웨어
//
// 하는 일: BNO085 방향 + GNSS 위치 + BLE 비콘 도착 판정 + LoRa 일행 위치 → CrowPanel 로 화살표 정보 송신
//
// 화면 흐름(선택·안내·도착)은 CrowPanel 이 결정. Heltec 은 목적지 목록(5초마다)·현재 안내 상태·NAV·STATUS·일행 목록을 보내고
// CrowPanel 의 MSG_SELECT(안내 대상 / MODE_IDLE), MSG_LIST_REQ, MSG_ADMIN(여기 저장 / GPS 전환)을 처리함.
//
// USB 시리얼 명령 (pio device monitor 에서 입력 후 Enter)
//   n      : 기기 정면을 진북으로 향한 채 입력 → 나침반 장착 보정 저장
//   b      : 비콘 RSSI 로그 켜기/끄기 (도착 기준값 측정용)
//   t-60   : 도착 기준 RSSI 를 -60dBm 으로 (저장됨)
//   g      : GPS NMEA 원문 출력 켜기/끄기
//   vg     : 실제 GPS <-> 가상 GPS 전환 (저장됨, CrowPanel 버튼 3초와 같음)
//   vr     : 가상 GPS 를 목적지에서 40m 떨어진 출발점으로 되돌림
//   ta     : 비콘을 '도착 경계' 위치에 두고 입력 → 5초 측정해서 그 자리를 경계로 기준값 자동 설정 (저장됨)
//   p      : 목적지 목록·좌표 출력
//   c      : 저장한 목적지 좌표 전부 지우기
//   s      : 상태 요약 출력
//   i      : BNO085 I2C 버스(SDA 47 / SCL 48) 스캔
//   h90    : (가상 IMU 빌드) 기기가 보는 방향을 진북 기준 90° 로 지정
#include <Arduino.h>
#include <Wire.h>

#include <algorithm>

#include "config.h"
#include "debug_oled.h"
#include "destinations.h"
#include "guidy_gps_sim.h"
#include "guidy_nav.h"
#include "guidy_navigator.h"
#include "guidy_peer_table.h"
#include "guidy_protocol.h"
#include "pins.h"
#include "sensors.h"

using namespace guidy;

static HardwareSerial &panel = Serial0;
static FrameParser panelParser;
static PeerTable peers;
static AngleFilter headingFilter(HEADING_FILTER_ALPHA);

static uint8_t mode = MODE_DESTINATION;
static size_t destIdx = 0;
static uint8_t peerId = 0;  // 0 = 아직 선택 안 함
static bool guideActive = false;  // CrowPanel 이 안내/도착 화면에 있음 (재부팅 복원용)
static uint8_t selfId = 0;
static bool loraOk = false;
static int16_t lastPeerRssi = 0;


// ---------------- 위치 소스: 실제 GPS / 가상 GPS ----------------

static bool simGps = false;
static GpsSim gpsSim(SIM_SPEED_MPS, SIM_STOP_DISTANCE_M);
static uint32_t lastSimUpdate = 0;

// 가상 목적지 기준점: 좌표 저장된 첫 목적지, 없으면 기본 좌표
static void simBase(double &lat, double &lon) {
  for (size_t i = 0; i < dest::count(); i++) {
    if (dest::at(i).hasCoord) {
      lat = dest::at(i).lat;
      lon = dest::at(i).lon;
      return;
    }
  }
  lat = SIM_DEFAULT_LAT;
  lon = SIM_DEFAULT_LON;
}

// 목적지 좌표. 저장 안 된 목적지는 가상 GPS 일 때만 가상 좌표를 씀
static bool destTarget(size_t i, double &lat, double &lon) {
  const dest::Destination &d = dest::at(i);
  if (d.hasCoord) {
    lat = d.lat;
    lon = d.lon;
    return true;
  }
  if (!simGps) return false;
  double bl, bo;
  simBase(bl, bo);
  virtualDestination(bl, bo, static_cast<int>(i), lat, lon);
  return true;
}

static bool posFix() { return simGps ? gpsSim.placed() : gnss::hasFix(); }

static void posGet(double &lat, double &lon) {
  if (simGps)
    gpsSim.position(lat, lon);
  else
    gnss::position(lat, lon);
}

static void simRestart() {
  double tl, to;
  if (!destTarget(destIdx, tl, to)) simBase(tl, to);
  gpsSim.startNear(tl, to, SIM_START_DISTANCE_M, SIM_START_FROM_BEARING);
  lastSimUpdate = millis();
}

static void showNotice(const char *text, uint32_t ms);

static void setSimGps(bool on) {
  simGps = on;
  dest::saveSimGps(on);
  if (on) simRestart();
  Serial.printf("[gps] source = %s\n", on ? "SIMULATED" : "real GNSS");
  showNotice(on ? "가상 GPS 켜짐" : "실제 GPS 켜짐", 0);
}

static const struct PeerTable::Entry *selectedPeer();

static void simUpdate(uint32_t now) {
  if (!simGps) return;
  uint32_t dt = now - lastSimUpdate;
  if (dt < 100) return;
  lastSimUpdate = now;
  double tl = 0, to = 0;
  bool has = false;
  if (mode == MODE_DESTINATION) {
    has = destTarget(destIdx, tl, to);
  } else if (const PeerTable::Entry *p = selectedPeer()) {
    has = p->flags & PEER_FLAG_GPS_FIX;
    tl = p->latE7 / 1e7;
    to = p->lonE7 / 1e7;
  }
  gpsSim.update(dt, has, tl, to);
}

// ---------------- CrowPanel 송신 ----------------

template <typename T>
static void sendMessage(MsgType type, const T &msg) {
  uint8_t buf[kMaxFrame];
  size_t n = encodeMessage(type, msg, buf, sizeof(buf));
  if (n) panel.write(buf, n);
}

static const PeerTable::Entry *selectedPeer() { return peerId ? peers.find(peerId) : nullptr; }

// CrowPanel 에 짧은 알림을 한 번 띄움 (MSG_NAME = 알림 문구)
static void showNotice(const char *text, uint32_t) {
  NamePayload np{};
  copyUtf8(np.name, sizeof(np.name), text);
  sendMessage(MSG_NAME, np);
  Serial.printf("[notice] %s\n", text);
}

// 현재 안내 상태 + 목적지 목록 전체 송신 (5초마다 + CrowPanel 이 요청할 때).
// 상태를 목록보다 먼저 보냄 → CrowPanel 이 재부팅 후 목록을 다 받는 순간 안내를 복원할 수 있음
static void sendList() {
  CurrentPayload cur{};
  cur.mode = mode;
  cur.targetId = mode == MODE_DESTINATION ? dest::at(destIdx).id : peerId;
  cur.active = guideActive ? 1 : 0;
  sendMessage(MSG_CURRENT, cur);
  uint8_t n = static_cast<uint8_t>(dest::count());
  for (uint8_t i = 0; i < n; i++) {
    const dest::Destination &d = dest::at(i);
    ListItemPayload it{};
    it.index = i;
    it.count = n;
    it.id = d.id;
    it.icon = d.icon;
    it.beaconId = d.beaconId;
    snprintf(it.name, sizeof(it.name), "%s", d.name);
    sendMessage(MSG_LIST_ITEM, it);
  }
}

// 일행 목록 (친구 찾기 화면용, 1초마다)
static void sendPeers(uint32_t now) {
  PeersPayload pp{};
  double myLat = 0, myLon = 0;
  bool fix = posFix();
  if (fix) posGet(myLat, myLon);
  for (size_t i = 0; i < peers.count() && pp.count < kMaxPeers; i++) {
    const PeerTable::Entry &e = peers.at(i);
    PeerEntry &pe = pp.peers[pp.count++];
    pe.deviceId = e.deviceId;
    pe.ageS = peers.ageS(e, now);
    pe.distanceM = 0xFFFF;
    if (fix && (e.flags & PEER_FLAG_GPS_FIX)) {
      NavInput in{};
      in.hasFix = true;
      in.myLat = myLat;
      in.myLon = myLon;
      in.hasTarget = true;
      in.targetLat = e.latE7 / 1e7;
      in.targetLon = e.lonE7 / 1e7;
      in.headingDeg = headingFilter.value();
      NavPayload np = computeNav(in);
      pe.relAngleDeci = np.relAngleDeci;
      pe.distanceM = np.distanceM;
    }
  }
  sendMessage(MSG_PEERS, pp);
}

static uint8_t batteryPercent() {
  float v = analogReadMilliVolts(PIN_BAT_ADC) * BAT_DIVIDER / 1000.0f;
  float pct = (v - 3.3f) / (4.2f - 3.3f) * 100.0f;
  return static_cast<uint8_t>(constrain(pct, 0.0f, 100.0f));
}

static void sendStatus() {
  StatusPayload st{};
  st.protocolVersion = PROTOCOL_VERSION;
  st.batteryPct = batteryPercent();
  st.gpsFix = simGps ? GPS_FIX_SIM : gnss::fixType();
  st.satellites = simGps ? 0 : gnss::satellites();
  st.compassAccuracy = imu::accuracy();
  st.beaconThreshold = static_cast<int8_t>(beacons::threshold());
  st.beaconRssi = kNoRssi;
  const dest::Destination &d = dest::at(destIdx);
  uint32_t now = millis();
  if (mode == MODE_DESTINATION && d.beaconId && beacons::hasSignal(d.beaconId, now))
    st.beaconRssi = static_cast<int8_t>(lroundf(beacons::rssi(d.beaconId)));
#if GUIDY_DEBUG_OLED
  st.debugFlags |= DEBUG_SHOW_BEACON;  // 개발용 빌드에서만 CrowPanel 에 비콘 RSSI 표시
#endif
  sendMessage(MSG_STATUS, st);
}

static void sendNav(uint32_t now) {
  NavInput in{};
  in.mode = mode;
  in.hasFix = posFix();
  if (in.hasFix) posGet(in.myLat, in.myLon);
  in.headingDeg = headingFilter.value();
  in.headingOk = imu::ok() && imu::accuracy() >= 2;

  if (mode == MODE_DESTINATION) {
    const dest::Destination &d = dest::at(destIdx);
    in.targetId = d.id;
    in.hasTarget = destTarget(destIdx, in.targetLat, in.targetLon);
    in.arrived = d.beaconId && beacons::arrived(d.beaconId, now);
  } else if (const PeerTable::Entry *p = selectedPeer()) {
    in.targetId = p->deviceId;
    in.hasTarget = p->flags & PEER_FLAG_GPS_FIX;
    in.targetLat = p->latE7 / 1e7;
    in.targetLon = p->lonE7 / 1e7;
    in.targetStale = peers.stale(*p, now);
  }
  sendMessage(MSG_NAV, computeNav(in));
}

// ---------------- CrowPanel 요청 처리 ----------------

static void saveHere(size_t idx) {
  if (simGps) {
    showNotice("가상 GPS라 저장 안 함", 0);  // 가상 위치를 실제 목적지 좌표로 저장하지 않음
    return;
  }
  if (!gnss::hasFix()) {
    showNotice("GPS 없음 · 저장 못 함", 0);
    return;
  }
  double lat, lon;
  gnss::position(lat, lon);
  if (dest::saveCoord(idx, lat, lon)) {
    Serial.printf("[dest] saved %s = %.7f, %.7f\n", dest::at(idx).key, lat, lon);
    showNotice("여기 저장됨!", 0);
  } else {
    showNotice("저장 실패", 0);
  }
}

static void handlePanelFrame() {
  switch (panelParser.type()) {
    case MSG_SELECT: {
      SelectPayload sel{};
      if (!panelParser.payloadAs(sel)) return;
      if (sel.mode == MODE_IDLE) {  // CrowPanel 이 선택 화면으로 돌아감 (안내 대상은 그대로 둠)
        guideActive = false;
      } else if (sel.mode == MODE_DESTINATION) {
        int idx = dest::indexOfId(sel.targetId);
        if (idx < 0) return;
        guideActive = true;
        mode = MODE_DESTINATION;
        destIdx = static_cast<size_t>(idx);
        if (simGps) simRestart();  // 가상 GPS 는 새 목적지에서 40m 떨어진 곳부터 다시 걸음
      } else if (sel.mode == MODE_PARTY) {
        guideActive = true;
        mode = MODE_PARTY;
        peerId = sel.targetId;
      }
      Serial.printf("[panel] select mode=%u id=%u\n", sel.mode, sel.targetId);
      break;
    }
    case MSG_LIST_REQ:
      sendList();
      break;
    case MSG_ADMIN: {
      AdminPayload ad{};
      if (!panelParser.payloadAs(ad)) return;
      if (ad.action == ADMIN_TOGGLE_SIM) {
        setSimGps(!simGps);
      } else if (ad.action == ADMIN_SAVE_HERE) {
        int idx = dest::indexOfId(ad.targetId);
        if (idx >= 0) saveHere(static_cast<size_t>(idx));
      }
      break;
    }
    default:
      break;
  }
}

// ---------------- 시리얼 명령 ----------------

// 지금 선택한 목적지의 비콘이 놓인 자리를 "도착 경계"로 삼아 기준값을 정함.
// 5초 동안 걸러진 RSSI 의 중앙값 - 3dB (경계에 서 있어도 도착으로 잡히도록 약간 여유)
static void calibrateBeaconThreshold() {
  const dest::Destination &d = dest::at(destIdx);
  if (!d.beaconId) {
    Serial.println("[ble] 이 목적지에는 비콘이 없음");
    return;
  }
  Serial.printf("[ble] calibrating beacon %u for 5 s... 비콘과 기기를 움직이지 마세요\n", d.beaconId);
  float samples[60];
  int n = 0;
  uint32_t start = millis();
  while (millis() - start < 5000) {
    uint32_t now = millis();
    beacons::poll(now);
    if (beacons::hasSignal(d.beaconId, now) && n < 60) samples[n++] = beacons::rssi(d.beaconId);
    delay(80);
  }
  if (n < 10) {
    Serial.printf("[ble] !! 신호가 부족함 (%d개). 비콘 전원/거리 확인\n", n);
    return;
  }
  std::sort(samples, samples + n);
  int threshold = static_cast<int>(lroundf(samples[n / 2])) - 3;
  beacons::setThreshold(threshold);
  dest::saveBeaconThreshold(threshold);
  Serial.printf("[ble] median %.1f dBm -> threshold %d dBm (saved, 해제는 %d dBm 아래)\n", samples[n / 2], threshold,
                threshold - 5);
}


static void printSummary() {
  double lat = 0, lon = 0;
  if (gnss::hasFix()) gnss::position(lat, lon);
  Serial.printf("[sum] mode=%s dest=%s peer=%02X peers=%u\n", mode == MODE_DESTINATION ? "dest" : "party",
                dest::at(destIdx).name, peerId, static_cast<unsigned>(peers.count()));
  if (simGps) {
    double sl, so;
    gpsSim.position(sl, so);
    Serial.printf("[sum] gps SOURCE=SIMULATED pos=%.7f,%.7f\n", sl, so);
  }
  Serial.printf("[sum] gps(real) fix=%d sats=%u in_view=%lu pos=%.7f,%.7f bytes=%lu nmea_ok=%lu nmea_bad=%lu\n",
                gnss::hasFix(), gnss::satellites(), static_cast<unsigned long>(gnss::satellitesInView()), lat, lon,
                static_cast<unsigned long>(gnss::bytesReceived()), static_cast<unsigned long>(gnss::sentencesOk()),
                static_cast<unsigned long>(gnss::sentencesFailed()));
  Serial.printf("[sum] imu ok=%d acc=%u raw=%.1f offset=%.1f true=%.1f recoveries=%lu\n", imu::ok(),
                imu::accuracy(), imu::rawHeadingDeg(), imu::mountOffset(), headingFilter.value(),
                static_cast<unsigned long>(imu::recoveries()));
  Serial.printf("[sum] lora=%s fem=%s self=%02X  beacon threshold=%d bat=%u%%\n", loraOk ? "ok" : "FAIL",
                loralink::femName(), selfId, beacons::threshold(), batteryPercent());
  loralink::printStats(millis());
  Serial.printf("[sum] panel frames=%lu crc_err=%lu\n", panelParser.frames(), panelParser.crcErrors());
}

static void handleCommand(const String &cmd) {
  if (cmd.startsWith("h") && cmd.length() > 1) {
    if (!imu::isVirtual()) {
      Serial.println("[imu] h 명령은 가상 IMU 빌드에서만 동작");
      return;
    }
    // 입력은 진북 기준 → 가상 센서 raw(자북, 장착 보정 전)로 변환
    float trueDeg = cmd.substring(1).toFloat();
    imu::setVirtualHeading(static_cast<float>(wrap360(trueDeg - DECLINATION_DEG - imu::mountOffset())));
    headingFilter.reset();
    Serial.printf("[imu] virtual heading = %.1f deg (true north)\n", trueDeg);
    return;
  }
  if (cmd == "n") {
    if (imu::isVirtual()) {
      Serial.println("[imu] 가상 IMU 라 북쪽 보정 불필요 (h0 = 북쪽)");
      return;
    }
    if (!imu::ok()) {
      Serial.println("[imu] !! 센서 응답 없음, 보정 취소");
      return;
    }
    if (imu::accuracy() < 2) Serial.println("[imu] 경고: 자력계 보정 정확도가 낮음. 8자로 돌린 뒤 다시 하는 게 좋음");
    // 지금 기기 정면이 진북 → 자북 heading 은 -편각 이어야 함
    float offset = static_cast<float>(wrap180(-DECLINATION_DEG - imu::rawHeadingDeg()));
    imu::setMountOffset(offset);
    dest::saveHeadingOffset(offset);
    headingFilter.reset();
    Serial.printf("[imu] mount offset saved: %.1f deg\n", offset);
  } else if (cmd == "b") {
    static bool on = false;
    on = !on;
    beacons::setLogging(on);
    Serial.printf("[ble] logging %s\n", on ? "on" : "off");
  } else if (cmd == "vg") {
    setSimGps(!simGps);
  } else if (cmd == "vr") {
    if (simGps) {
      simRestart();
      Serial.println("[gps] sim restarted 40 m away");
    }
  } else if (cmd == "g") {
    static bool on = false;
    on = !on;
    gnss::setEcho(on);
    Serial.printf("[gps] NMEA echo %s\n", on ? "on" : "off");
  } else if (cmd == "ta") {
    calibrateBeaconThreshold();
  } else if (cmd.startsWith("t")) {
    int v = cmd.substring(1).toInt();
    if (v < -20 && v > -110) {
      beacons::setThreshold(v);
      dest::saveBeaconThreshold(v);
      Serial.printf("[ble] threshold = %d dBm (saved)\n", v);
    }
  } else if (cmd == "p") {
    dest::print();
  } else if (cmd == "c") {
    dest::clearCoords();
    Serial.println("[dest] all coordinates cleared");
  } else if (cmd == "s") {
    printSummary();
  } else if (cmd == "r") {
    // BNO085 원시 진단: RST 로 리셋한 뒤 SHTP 헤더(4바이트)를 직접 읽어 봄
    Serial.println("[raw] RST low 10ms -> high, then read SHTP headers from 0x4A/0x4B");
    if (PIN_IMU_RST >= 0) {
      pinMode(PIN_IMU_RST, OUTPUT);
      digitalWrite(PIN_IMU_RST, LOW);
      delay(10);
      digitalWrite(PIN_IMU_RST, HIGH);
    }
    for (int i = 0; i < 15; i++) {
      delay(i < 5 ? 20 : 100);
      for (uint8_t addr : {(uint8_t)0x4A, (uint8_t)0x4B}) {
        uint8_t n = Wire.requestFrom(addr, (uint8_t)4);
        if (n == 4) {
          uint8_t h[4];
          for (int k = 0; k < 4; k++) h[k] = Wire.read();
          uint16_t len = (h[0] | (h[1] << 8)) & 0x7FFF;
          Serial.printf("[raw] t+%4d 0x%02X hdr=%02X %02X %02X %02X len=%u ch=%u\n", i < 5 ? (i + 1) * 20 : 100 + (i - 4) * 100,
                        addr, h[0], h[1], h[2], h[3], len, h[2]);
        }
      }
    }
    if (PIN_IMU_RST >= 0) Serial.printf("[raw] RST pin now reads %d (1 이어야 정상)\n", digitalRead(PIN_IMU_RST));
  } else if (cmd == "i") {
    Serial.printf("[i2c] scanning SDA=%d SCL=%d ...\n", PIN_IMU_SDA, PIN_IMU_SCL);
    Serial.printf("[i2c] idle levels: SDA=%d SCL=%d (1 이어야 정상, 0 이면 풀업 없음/단락)\n", digitalRead(PIN_IMU_SDA),
                  digitalRead(PIN_IMU_SCL));
    int found = 0;
    for (uint8_t a = 1; a < 127; a++) {
      Wire.beginTransmission(a);
      if (Wire.endTransmission() == 0) {
        Serial.printf("[i2c] device at 0x%02X%s\n", a, (a == 0x4A || a == 0x4B) ? " (BNO085)" : "");
        found++;
      }
    }
    Serial.printf("[i2c] %d device(s)\n", found);
    if (found == 0) {  // SDA/SCL 을 바꿔 꽂았는지 확인
      Wire.end();
      Wire.begin(PIN_IMU_SCL, PIN_IMU_SDA);
      int swapped = 0;
      for (uint8_t a = 1; a < 127; a++) {
        Wire.beginTransmission(a);
        if (Wire.endTransmission() == 0) {
          Serial.printf("[i2c] SWAPPED: device at 0x%02X -> SDA/SCL 선이 바뀌어 있음\n", a);
          swapped++;
        }
      }
      Wire.end();
      Wire.begin(PIN_IMU_SDA, PIN_IMU_SCL);
      if (!swapped) Serial.println("[i2c] 바꿔서도 없음 -> 전원(VIN 3.3V)/GND/납땜/PS0·PS1(I2C 모드) 확인");
    }
  } else if (cmd.length()) {
    Serial.println("commands: n b t-60 ta g vg vr p c s i r h90");
  }
}

static void pollSerialCommands() {
  static String line;
  while (Serial.available()) {
    char c = static_cast<char>(Serial.read());
    if (c == '\n' || c == '\r') {
      line.trim();
      handleCommand(line);
      line = "";
    } else if (line.length() < 32) {
      line += c;
    }
  }
}

// ---------------- 개발용 OLED ----------------

static void updateDebugOled(uint32_t now) {
#if GUIDY_DEBUG_OLED
  debugoled::Info d{};
  // OLED 기본 글꼴은 영문만 되므로 한글 이름 대신 영문 key 표시
  char target[24];
  if (mode == MODE_DESTINATION)
    snprintf(target, sizeof(target), "%s", dest::at(destIdx).key);
  else
    snprintf(target, sizeof(target), "friend %02X", peerId);
  const dest::Destination &ds = dest::at(destIdx);
  d.selfId = selfId;
  d.mode = mode == MODE_DESTINATION ? "DEST" : "FRND";
  d.target = target;
  d.gpsSim = simGps;
  d.gpsFix = gnss::hasFix();
  d.sats = gnss::satellites();
  d.gpsBytes = gnss::bytesReceived();
  d.gpsInView = gnss::satellitesInView();
  d.imuOk = imu::ok();
  d.imuVirtual = imu::isVirtual();
  d.imuAcc = imu::accuracy();
  d.headingDeg = headingFilter.value();
  d.loraOk = loraOk;
  d.loraTx = loralink::txEnabled();
  d.peers = static_cast<uint8_t>(peers.count());
  d.lastPeerRssi = lastPeerRssi;
  d.beaconRssi = (mode == MODE_DESTINATION && ds.beaconId && beacons::hasSignal(ds.beaconId, now))
                     ? static_cast<int>(beacons::rssi(ds.beaconId))
                     : 0;
  d.arrived = mode == MODE_DESTINATION && ds.beaconId && beacons::arrived(ds.beaconId, now);
  d.panelFrames = panelParser.frames();
  d.panelErrors = panelParser.crcErrors();
  d.batteryPct = batteryPercent();
  d.beaconThreshold = beacons::threshold();
  debugoled::update(d, now);
#else
  (void)now;
#endif
}

// ---------------- 부팅 ----------------

static void printBoardInfo() {
  uint32_t psram = ESP.getPsramSize();
  Serial.printf("[board] chip=%s rev=%d flash=%luMB psram=%luKB\n", ESP.getChipModel(), ESP.getChipRevision(),
                ESP.getFlashChipSize() / (1024 * 1024), psram / 1024);
  if (psram >= 1024 * 1024 && psram <= 4 * 1024 * 1024) {
    Serial.println("[board] OK: Heltec V4 (S3R2). pins.h 핀 배치가 맞음");
  } else {
    Serial.println("[board] !! PSRAM 이 2MB 가 아님 -> V4-R8 일 가능성. pins.h 의 Vext/GNSS 핀을 바꿔야 함");
  }
}

void setup() {
  Serial.begin(115200);
  Serial.setTxTimeoutMs(0);  // USB 가 꽂혀 있지만 모니터를 안 열었을 때 출력 대기로 루프가 멈추지 않게
  panel.begin(115200, SERIAL_8N1, PIN_PANEL_RX, PIN_PANEL_TX);
  pinMode(PIN_LED, OUTPUT);
  analogReadResolution(12);
  delay(1500);  // USB 시리얼 모니터가 붙을 시간

  Serial.printf("[guidy] heltec boot, protocol v%u\n", PROTOCOL_VERSION);
  printBoardInfo();

  selfId = static_cast<uint8_t>(ESP.getEfuseMac() >> 40);  // MAC 마지막 바이트
  if (selfId == 0) selfId = 1;

  debugoled::begin();
  dest::begin();
  simGps = dest::loadSimGps();
  if (simGps) {
    simRestart();
    Serial.println("[gps] source = SIMULATED (saved setting)");
  }
  float off;
  int thr;
  if (dest::loadBeaconThreshold(thr)) Serial.printf("[ble] threshold loaded: %d dBm\n", thr);
  else thr = BEACON_RSSI_THRESHOLD_DBM;
  if (!imu::isVirtual() && dest::loadHeadingOffset(off)) {
    imu::setMountOffset(off);
    Serial.printf("[imu] mount offset loaded: %.1f\n", off);
  }

  gnss::begin();
  imu::begin();
  beacons::begin();
  beacons::setThreshold(thr);
  loraOk = loralink::begin(GUIDY_GROUP_ID, selfId);
  sendList();
}

void loop() {
  const uint32_t now = millis();

  gnss::poll();
  simUpdate(now);
  bool freshHeading = imu::poll();
  beacons::poll(now);
  pollSerialCommands();

  // 필터는 새 샘플이 들어왔을 때만 갱신 (루프마다 갱신하면 필터 효과가 사라짐)
  if (freshHeading) headingFilter.update(static_cast<float>(trueHeading(imu::magneticHeadingDeg(), DECLINATION_DEG)));

  // LoRa: 내 위치 송신 + 일행 수신
  PeerPacket mine{};
  if (posFix()) {
    double lat, lon;
    posGet(lat, lon);
    mine.latE7 = static_cast<int32_t>(lat * 1e7);
    mine.lonE7 = static_cast<int32_t>(lon * 1e7);
    mine.flags |= PEER_FLAG_GPS_FIX;
  }
  mine.battery = batteryPercent();
  PeerPacket rx;
  int16_t rssi;
  if (loralink::poll(now, mine, rx, rssi)) {
    peers.upsert(rx, rssi, now);
    lastPeerRssi = rssi;
    Serial.printf("[lora] rx from %02X seq=%u fix=%d rssi=%d\n", rx.deviceId, rx.seq, rx.flags & PEER_FLAG_GPS_FIX,
                  rssi);
  }

  // CrowPanel 입력
  while (panel.available()) {
    if (panelParser.feed(static_cast<uint8_t>(panel.read()))) handlePanelFrame();
    while (panelParser.poll()) handlePanelFrame();
  }

  // CrowPanel 출력
  static uint32_t lastNav = 0, lastStatus = 0;
  if (now - lastNav >= NAV_PERIOD_MS) {
    lastNav = now;
    sendNav(now);
  }
  if (now - lastStatus >= STATUS_PERIOD_MS) {
    lastStatus = now;
    sendStatus();
    digitalWrite(PIN_LED, !digitalRead(PIN_LED));
  }
  static uint32_t lastList = 0, lastPeers = 0;
  if (now - lastList >= LIST_PERIOD_MS) {
    lastList = now;
    sendList();
  }
  if (now - lastPeers >= PEERS_PERIOD_MS) {
    lastPeers = now;
    sendPeers(now);
  }

  updateDebugOled(now);
}
