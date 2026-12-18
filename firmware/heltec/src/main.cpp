// Guidy 나침반 - Heltec V4 (두뇌) 펌웨어
//
// 하는 일: BNO085 방향 + GNSS 위치 + BLE 비콘 도착 판정 + LoRa 일행 위치 → CrowPanel 로 화살표 정보 송신
//
// 화면 흐름(선택·안내·도착)은 CrowPanel 이 결정. Heltec 은 목적지 목록(5초마다)·현재 안내 상태·NAV·STATUS·일행 목록을 보내고
// CrowPanel 의 MSG_SELECT(안내 대상 / MODE_IDLE), MSG_LIST_REQ, MSG_ADMIN(여기 저장 / GPS 전환 / 보정)을 처리함.
//
// 보정 (CrowPanel 관리자 메뉴에서, 결과는 NVS·센서에 저장)
//   [최초 1회] 나침반 보정 : 8자로 돌려 정확도 3 이 2초 유지되면 BNO085 내부 플래시에 저장
//   [최초 1회] 북쪽 맞추기 : 기기 정면이 진북일 때 장착 방향 보정값 저장
//   [최초 1회] 위치 저장   : 목적지 앞에서 GPS 좌표 저장
//   [최초 1회] 도착 거리   : 도착 경계에서 비콘 RSSI 5초 측정 → 목적지별 기준값 저장
//   [켤 때마다] 나침반 깨우기 : CrowPanel 이 정확도 2 이상이 될 때까지 8자 안내 (Heltec 은 정확도만 보냄)
//
// USB 시리얼 명령 (pio device monitor 에서 입력 후 Enter)
//   n      : 기기 정면을 진북으로 향한 채 입력 → 나침반 장착 보정 저장
//   b      : 비콘 RSSI 로그 켜기/끄기 (도착 기준값 측정용)
//   t-60   : 모든 비콘의 도착 기준 RSSI 를 -60dBm 으로 (저장됨, 목적지별 보정값은 지움)
//   g      : GPS NMEA 원문 출력 켜기/끄기
//   vg     : 실제 GPS <-> 가상 GPS 전환 (저장됨, CrowPanel 관리자 메뉴 'GPS 전환'과 같음)
//   vr     : 가상 GPS 를 목적지에서 40m 떨어진 출발점으로 되돌림
//   ta     : 지금 목적지의 '도착 경계'에서 입력 → 5초 측정해서 이 목적지 기준값 저장 (관리자 '도착 거리'와 같음)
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
#include "guidy_calib.h"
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

// ---------------- 보정 상태 ----------------

static uint8_t calKind = CAL_NONE;
static uint8_t calPhase = CAL_IDLE;
static uint8_t calTargetIdx = 0;  // 비콘 보정 대상 목록 index
static CompassCalibrator compassCal;
static BeaconCalibrator beaconCal;
static bool compassSaved = false;  // 나침반 보정을 센서에 저장한 적 있음 (NVS)
static bool northSaved = false;    // 북쪽 보정값 있음 (NVS)
static uint8_t beaconCalMask = 0;  // 목적지별 비콘 기준값 보정 여부 (bit = 목록 index)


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

static const struct PeerTable::Entry *selectedPeer();

// 지금 안내 대상의 좌표 (목적지 또는 선택한 친구)
static bool currentTarget(double &lat, double &lon) {
  if (mode == MODE_DESTINATION) return destTarget(destIdx, lat, lon);
  const PeerTable::Entry *p = selectedPeer();
  if (!p || !(p->flags & PEER_FLAG_GPS_FIX)) return false;
  lat = p->latE7 / 1e7;
  lon = p->lonE7 / 1e7;
  return true;
}

static void simRestart() {
  double tl, to;
  if (!currentTarget(tl, to)) simBase(tl, to);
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
  const dest::Destination &d = dest::at(destIdx);
  st.beaconThreshold = static_cast<int8_t>(d.beaconId ? beacons::threshold(d.beaconId) : beacons::threshold());
  st.beaconRssi = kNoRssi;
  uint32_t now = millis();
  if (mode == MODE_DESTINATION && d.beaconId && beacons::hasSignal(d.beaconId, now))
    st.beaconRssi = static_cast<int8_t>(lroundf(beacons::rssi(d.beaconId)));
#if GUIDY_DEBUG_OLED
  st.debugFlags |= DEBUG_SHOW_BEACON;  // 개발용 빌드에서만 CrowPanel 에 비콘 RSSI 표시
#endif
  sendMessage(MSG_STATUS, st);
}

// 보정 화면용 상태 (STATUS 와 같은 주기)
static void sendCalInfo(uint32_t now) {
  CalInfoPayload ci{};
  ci.kind = calKind;
  ci.phase = calPhase;
  if (calPhase == CAL_RUNNING)
    ci.progress = calKind == CAL_COMPASS ? compassCal.progress(now) : beaconCal.progress(now);
  else
    ci.progress = calPhase == CAL_DONE ? 100 : 0;
  ci.targetId = dest::at(calTargetIdx).id;
  if (compassSaved) ci.flags |= CALF_COMPASS_SAVED;
  if (northSaved) ci.flags |= CALF_NORTH_SAVED;
  if (imu::isVirtual()) ci.flags |= CALF_IMU_VIRTUAL;
  if (gnss::hasFix()) ci.flags |= CALF_GPS_FIX;
  if (simGps) ci.flags |= CALF_GPS_SIM;
  ci.satellites = gnss::satellites();
  ci.headingDeci = static_cast<int16_t>(lroundf(headingFilter.value() * 10.0f) % 3600);
  ci.beaconCalMask = beaconCalMask;
  for (size_t i = 0; i < dest::count() && i < kMaxListItems; i++) {
    const dest::Destination &d = dest::at(i);
    if (d.hasCoord) ci.coordMask |= static_cast<uint8_t>(1u << i);
    ci.rssi[i] = kNoRssi;
    ci.threshold[i] = static_cast<int8_t>(d.beaconId ? beacons::threshold(d.beaconId) : beacons::threshold());
    if (d.beaconId && beacons::hasSignal(d.beaconId, now))
      ci.rssi[i] = static_cast<int8_t>(lroundf(beacons::rssi(d.beaconId)));
  }
  sendMessage(MSG_CAL_INFO, ci);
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

// 위치 저장 품질 조건: 위성이 막 잡혔거나 흔들릴 때 저장하면 수십 m 어긋남 (실물 2026-12-14)
constexpr uint8_t SAVE_MIN_SATS = 5;
constexpr float SAVE_MAX_HDOP = 2.5f;
constexpr uint8_t SAVE_MIN_STABLE = 8;  // 멈춰서 8초 동안 모은 평균으로 저장

// 저장해도 되는 GPS 상태인지. 아니면 화면에 이유를 띄우고 false
static bool gpsReadyToSave() {
  if (simGps) {
    showNotice("가상 GPS라 저장 안 함", 0);
    return false;
  }
  if (!gnss::hasFix()) {
    showNotice("GPS 없음 · 저장 못 함", 0);
    return false;
  }
  if (gnss::satellites() < SAVE_MIN_SATS || gnss::hdop() > SAVE_MAX_HDOP) {
    Serial.printf("[dest] save refused: sats=%u hdop=%.1f\n", gnss::satellites(), gnss::hdop());
    showNotice("GPS 약함 · 잠시 후 다시", 0);
    return false;
  }
  if (gnss::stableSamples() < SAVE_MIN_STABLE) {
    showNotice("8초 가만히 선 뒤 다시", 0);
    return false;
  }
  return true;
}

static void saveHere(size_t idx) {
  if (!gpsReadyToSave()) return;  // 가상 GPS·GPS 없음·약함·움직임이면 저장 안 함
  double lat, lon;
  gnss::position(lat, lon);
  if (dest::saveCoord(idx, lat, lon)) {
    Serial.printf("[dest] saved %s = %.7f, %.7f (sats=%u hdop=%.1f)\n", dest::at(idx).key, lat, lon, gnss::satellites(),
                  gnss::hdop());
    showNotice("여기 저장됨!", 0);
  } else {
    showNotice("저장 실패", 0);
  }
}

// ---------------- 보정 ----------------

// 목적지별 비콘 기준값(NVS)을 비콘 판정기에 적용
static void applyBeaconThresholds() {
  beaconCalMask = 0;
  for (size_t i = 0; i < dest::count() && i < kMaxListItems; i++) {
    int thr;
    const dest::Destination &d = dest::at(i);
    if (d.beaconId && dest::loadBeaconThreshold(i, thr)) {
      beacons::setThreshold(d.beaconId, thr);
      beaconCalMask |= static_cast<uint8_t>(1u << i);
      Serial.printf("[ble] %s (beacon %u) threshold %d dBm\n", d.key, d.beaconId, thr);
    }
  }
}

static void calFinish(bool ok, const char *notice) {
  calPhase = ok ? CAL_DONE : CAL_FAILED;
  showNotice(notice, 0);
}

static void startCompassCal() {
  calKind = CAL_COMPASS;
  calPhase = CAL_RUNNING;
  beaconCal.stop();
  compassCal.start();
  Serial.println("[cal] compass: 기기를 8자로 천천히 돌리세요 (정확도 3 이 2초 유지되면 저장)");
}

// 지금 기기 정면 = 진북 → 장착 방향 보정값 저장
static void setNorthHere() {
  calKind = CAL_NORTH;
  if (imu::isVirtual()) {
    calFinish(true, "가상 센서 · 생략");
    return;
  }
  if (!imu::ok()) {
    calFinish(false, "나침반 응답 없음");
    return;
  }
  if (imu::accuracy() < 2) {
    calFinish(false, "나침반 보정 먼저");
    return;
  }
  float offset = northOffset(imu::rawHeadingDeg(), DECLINATION_DEG);
  imu::setMountOffset(offset);
  dest::saveHeadingOffset(offset);
  headingFilter.reset();
  northSaved = true;
  Serial.printf("[cal] north: mount offset saved %.1f deg\n", offset);
  calFinish(true, "북쪽 저장됨");
}

// 목적지 idx 비콘이 놓인 자리 기준으로 도착 경계 측정 시작 (5초, 루프를 막지 않음)
static void startBeaconCal(size_t idx) {
  const dest::Destination &d = dest::at(idx);
  calKind = CAL_BEACON;
  calTargetIdx = static_cast<uint8_t>(idx);
  if (!d.beaconId) {
    calFinish(false, "비콘 없는 목적지");
    return;
  }
  compassCal.stop();
  beaconCal.start(millis());
  calPhase = CAL_RUNNING;
  Serial.printf("[cal] beacon %u (%s): 5초 측정, 비콘과 기기를 움직이지 마세요\n", d.beaconId, d.key);
}

static void stopCal() {
  if (calPhase == CAL_RUNNING) {
    calPhase = CAL_IDLE;
    Serial.println("[cal] stopped");
  }
  compassCal.stop();
  beaconCal.stop();
}

static void calUpdate(uint32_t now) {
  if (calPhase != CAL_RUNNING) return;
  if (calKind == CAL_COMPASS) {
    if (!compassCal.update(imu::accuracy(), now)) return;
    if (!imu::saveCalibration()) {
      calFinish(false, "센서 저장 실패");
      return;
    }
    if (!imu::isVirtual()) {  // 가상 센서로는 '보정함' 기록을 남기지 않음
      dest::saveCompassCalibrated();
      compassSaved = true;
    }
    Serial.println("[cal] compass: calibration saved to sensor");
    calFinish(true, imu::isVirtual() ? "가상 센서 · 저장 생략" : "나침반 보정 저장됨");
  } else if (calKind == CAL_BEACON) {
    const dest::Destination &d = dest::at(calTargetIdx);
    static uint32_t lastSample = 0;
    if (now - lastSample >= 80 && beacons::hasSignal(d.beaconId, now)) {
      lastSample = now;
      beaconCal.add(beacons::rssi(d.beaconId));
    }
    if (!beaconCal.finished(now)) return;
    int thr;
    float median;
    if (!beaconCal.result(thr, median)) {
      Serial.printf("[cal] beacon %u: 신호 부족 (%u개). 비콘 전원/거리 확인\n", d.beaconId,
                    static_cast<unsigned>(beaconCal.samples()));
      calFinish(false, "신호 부족 · 비콘 확인");
      return;
    }
    beacons::setThreshold(d.beaconId, thr);
    dest::saveBeaconThreshold(calTargetIdx, thr);
    beaconCalMask |= static_cast<uint8_t>(1u << calTargetIdx);
    Serial.printf("[cal] beacon %u (%s): median %.1f dBm -> threshold %d dBm (saved, 해제는 %d dBm 아래)\n",
                  d.beaconId, d.key, median, thr, thr - 5);
    char msg[32];
    snprintf(msg, sizeof(msg), "기준 %d 저장됨", thr);
    calFinish(true, msg);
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
        if (simGps) simRestart();  // 가상 GPS 는 친구에게서 40m 떨어진 곳부터 다시 걸음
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
      int idx = dest::indexOfId(ad.targetId);
      switch (ad.action) {
        case ADMIN_TOGGLE_SIM:
          setSimGps(!simGps);
          break;
        case ADMIN_SAVE_HERE:
          if (idx >= 0) saveHere(static_cast<size_t>(idx));
          break;
        case ADMIN_COMPASS_CAL:
          startCompassCal();
          break;
        case ADMIN_NORTH_SET:
          setNorthHere();
          break;
        case ADMIN_BEACON_CAL:
          if (idx >= 0) startBeaconCal(static_cast<size_t>(idx));
          break;
        case ADMIN_CAL_STOP:
          stopCal();
          break;
        default:
          break;
      }
      break;
    }
    default:
      break;
  }
}

// ---------------- 시리얼 명령 ----------------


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
  Serial.printf("[sum] gps quality hdop=%.1f stable=%u/8 (저장 조건: 위성 %u+ · hdop %.1f 이하 · 8초 정지)\n", gnss::hdop(),
                gnss::stableSamples(), SAVE_MIN_SATS, SAVE_MAX_HDOP);
  Serial.printf("[sum] imu ok=%d acc=%u raw=%.1f offset=%.1f true=%.1f recoveries=%lu\n", imu::ok(),
                imu::accuracy(), imu::rawHeadingDeg(), imu::mountOffset(), headingFilter.value(),
                static_cast<unsigned long>(imu::recoveries()));
  uint32_t pinMv = analogReadMilliVolts(PIN_BAT_ADC);
  Serial.printf("[sum] lora=%s fem=%s self=%02X  beacon threshold=%d bat=%u%% (GPIO3 %lumV -> %.2fV)\n",
                loraOk ? "ok" : "FAIL", loralink::femName(), selfId, beacons::threshold(), batteryPercent(),
                static_cast<unsigned long>(pinMv), pinMv * BAT_DIVIDER / 1000.0f);
  Serial.printf("[sum] cal compass_saved=%d north_saved=%d beacon_mask=0x%02X\n", compassSaved, northSaved,
                beaconCalMask);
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
  if (cmd.startsWith("dp ")) {  // dp <목적지 id> <위도>,<경도> : 핸드폰 등으로 잰 좌표를 직접 저장
    String rest = cmd.substring(3);
    rest.trim();
    int sp = rest.indexOf(' '), comma = rest.indexOf(',');
    int idx = sp > 0 ? dest::indexOfId(static_cast<uint8_t>(rest.substring(0, sp).toInt())) : -1;
    double lat = rest.substring(sp + 1, comma).toDouble(), lon = rest.substring(comma + 1).toDouble();
    if (idx < 0 || comma < sp || lat < -90 || lat > 90 || lon < -180 || lon > 180 || (lat == 0 && lon == 0)) {
      Serial.println("[dest] !! 형식: dp <id> <위도>,<경도>  예) dp 1 36.3565,127.4198  (id 는 p 로 확인)");
      return;
    }
    if (dest::saveCoord(static_cast<size_t>(idx), lat, lon))
      Serial.printf("[dest] saved %s = %.7f, %.7f (직접 입력)\n", dest::at(static_cast<size_t>(idx)).key, lat, lon);
    dest::print();
    return;
  }
  if (cmd == "n") {
    setNorthHere();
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
    startBeaconCal(destIdx);
  } else if (cmd.startsWith("t")) {
    int v = cmd.substring(1).toInt();
    if (v < -20 && v > -110) {
      beacons::setThreshold(v);
      dest::saveBeaconThreshold(v);
      dest::clearBeaconThresholds();
      beaconCalMask = 0;
      Serial.printf("[ble] all thresholds = %d dBm (saved, per-destination values cleared)\n", v);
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
  d.beaconThreshold = ds.beaconId ? beacons::threshold(ds.beaconId) : beacons::threshold();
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
    northSaved = true;
    Serial.printf("[imu] mount offset loaded: %.1f\n", off);
  }
  compassSaved = dest::loadCompassCalibrated();

  gnss::begin();
  imu::begin();
  beacons::begin();
  beacons::setThreshold(thr);
  applyBeaconThresholds();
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
  calUpdate(now);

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
    sendCalInfo(now);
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
