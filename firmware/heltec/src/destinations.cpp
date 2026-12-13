#include "destinations.h"

#include <Arduino.h>
#include <ArduinoJson.h>
#include <LittleFS.h>
#include <Preferences.h>

#include "guidy_icons.h"

namespace dest {

namespace {

struct Default {
  uint8_t id;
  const char *key;
  const char *name;
  guidy::Icon icon;
  uint8_t beaconId;
};

// 기본 목록: 학교 시연 3곳 (2026-12-13, 이전: 오월드 놀이기구). 이름은 바꿔도 됨, id 는 바꾸지 말 것
const Default kDefaults[] = {
    {1, "eng", "공대", guidy::ICON_GEAR, 1},
    {2, "liberal", "인사례 교양동", guidy::ICON_BOOK, 2},
    {3, "field", "운동장", guidy::ICON_BALL, 3},
};

Destination list[kMaxDestinations];
size_t listCount = 0;
Preferences prefs;
constexpr const char *kNs = "guidy";

// data/destinations.json (LittleFS) 읽기. 형식 오류·파일 없음이면 false → 내장 기본 목록 사용
//   { "destinations": [ { "id": 1, "key": "wildstorm", "name": "와일드스톰", "icon": "coaster",
//                         "beacon": 1, "lat": 36.1, "lon": 127.4 }, ... ] }   (lat/lon 은 선택)
bool loadJson() {
  if (!LittleFS.begin(false)) {
    Serial.println("[dest] LittleFS 없음 → 내장 목록 사용 (pio run -t uploadfs 로 올릴 수 있음)");
    return false;
  }
  File f = LittleFS.open("/destinations.json", "r");
  if (!f) {
    Serial.println("[dest] /destinations.json 없음 → 내장 목록 사용");
    return false;
  }
  JsonDocument doc;
  DeserializationError err = deserializeJson(doc, f);
  f.close();
  if (err) {
    Serial.printf("[dest] !! JSON 형식 오류: %s → 내장 목록 사용\n", err.c_str());
    return false;
  }
  JsonArray arr = doc["destinations"].as<JsonArray>();
  if (arr.isNull() || arr.size() == 0) {
    Serial.println("[dest] !! \"destinations\" 배열이 비어 있음 → 내장 목록 사용");
    return false;
  }
  Destination tmp[kMaxDestinations];
  size_t n = 0;
  for (JsonObject o : arr) {
    if (n >= kMaxDestinations) {
      Serial.printf("[dest] !! 목적지는 최대 %u개, 나머지는 무시\n", (unsigned)kMaxDestinations);
      break;
    }
    int id = o["id"] | -1;
    const char *key = o["key"] | "";
    const char *name = o["name"] | "";
    if (id <= 0 || id > 255 || !*key || strlen(key) > 13 || !*name) {
      Serial.printf("[dest] !! %u번째 항목: id(1~255)·key(영문 13자 이하)·name 이 필요함 → 내장 목록 사용\n",
                    (unsigned)n + 1);
      return false;
    }
    for (size_t j = 0; j < n; j++) {
      if (tmp[j].id == id || strcmp(tmp[j].key, key) == 0) {
        Serial.printf("[dest] !! id %d 또는 key %s 가 중복 → 내장 목록 사용\n", id, key);
        return false;
      }
    }
    int beacon = o["beacon"] | 0;
    if (beacon < 0 || beacon > 255) {
      Serial.printf("[dest] !! %s: beacon 은 0~255 → 내장 목록 사용\n", key);
      return false;
    }
    Destination &d = tmp[n++];
    d = {};
    d.id = static_cast<uint8_t>(id);
    snprintf(d.key, sizeof(d.key), "%s", key);
    if (guidy::copyUtf8(d.name, sizeof(d.name), name)) Serial.printf("[dest] 이름이 길어서 잘림: %s\n", d.name);
    d.icon = guidy::iconFromKey(o["icon"] | "pin");
    d.beaconId = static_cast<uint8_t>(beacon);
    if (o["lat"].is<double>() && o["lon"].is<double>()) {
      d.hasCoord = true;
      d.lat = o["lat"];
      d.lon = o["lon"];
    }
  }
  memcpy(list, tmp, sizeof(Destination) * n);
  listCount = n;
  Serial.printf("[dest] /destinations.json 에서 %u개 읽음\n", (unsigned)n);
  return true;
}

// NVS 키는 15자 제한: "c_" / "t_" + key(최대 13자)
void coordKey(char *out, size_t cap, const Destination &d) { snprintf(out, cap, "c_%.13s", d.key); }
void thresholdKey(char *out, size_t cap, const Destination &d) { snprintf(out, cap, "t_%.13s", d.key); }

}  // namespace

void begin() {
  prefs.begin(kNs, false);
  listCount = 0;
  if (!loadJson()) {
    for (const Default &df : kDefaults) {
      if (listCount >= kMaxDestinations) break;
      Destination &d = list[listCount++];
      d = {};
      d.id = df.id;
      snprintf(d.key, sizeof(d.key), "%s", df.key);
      snprintf(d.name, sizeof(d.name), "%s", df.name);
      d.icon = df.icon;
      d.beaconId = df.beaconId;
    }
  }
  // 관리자가 현장에서 저장한 좌표(NVS)가 JSON 좌표보다 우선
  for (size_t i = 0; i < listCount; i++) {
    char k[16];
    coordKey(k, sizeof(k), list[i]);
    double ll[2];
    if (prefs.isKey(k) && prefs.getBytes(k, ll, sizeof(ll)) == sizeof(ll)) {
      list[i].hasCoord = true;
      list[i].lat = ll[0];
      list[i].lon = ll[1];
    }
  }
  print();
}

size_t count() { return listCount; }
Destination &at(size_t i) { return list[listCount ? i % listCount : 0]; }

int indexOfId(uint8_t id) {
  for (size_t i = 0; i < listCount; i++)
    if (list[i].id == id) return static_cast<int>(i);
  return -1;
}

bool saveCoord(size_t i, double lat, double lon) {
  Destination &d = at(i);
  char k[16];
  coordKey(k, sizeof(k), d);
  double ll[2] = {lat, lon};
  if (prefs.putBytes(k, ll, sizeof(ll)) != sizeof(ll)) return false;
  d.hasCoord = true;
  d.lat = lat;
  d.lon = lon;
  return true;
}

void clearCoords() {
  for (size_t i = 0; i < listCount; i++) {
    char k[16];
    coordKey(k, sizeof(k), list[i]);
    prefs.remove(k);
    list[i].hasCoord = false;
  }
}

void print() {
  Serial.println("[dest] id  key          beacon icon      coord   name");
  for (size_t i = 0; i < listCount; i++) {
    const Destination &d = list[i];
    if (d.hasCoord)
      Serial.printf("[dest] %-3u %-12s %-6u %-9s %.6f,%.6f %s\n", d.id, d.key, d.beaconId, guidy::iconKey(d.icon), d.lat,
                    d.lon, d.name);
    else
      Serial.printf("[dest] %-3u %-12s %-6u %-9s (없음)  %s\n", d.id, d.key, d.beaconId, guidy::iconKey(d.icon), d.name);
  }
}

bool loadHeadingOffset(float &deg) {
  if (!prefs.isKey("hdg_off")) return false;
  deg = prefs.getFloat("hdg_off", 0);
  return true;
}

void saveHeadingOffset(float deg) { prefs.putFloat("hdg_off", deg); }

bool loadBeaconThreshold(int &dbm) {
  if (!prefs.isKey("bcn_thr")) return false;
  dbm = prefs.getInt("bcn_thr", -65);
  return true;
}

void saveBeaconThreshold(int dbm) { prefs.putInt("bcn_thr", dbm); }

bool loadBeaconThreshold(size_t i, int &dbm) {
  if (i >= listCount) return false;
  char k[16];
  thresholdKey(k, sizeof(k), list[i]);
  if (!prefs.isKey(k)) return false;
  dbm = prefs.getInt(k, -65);
  return true;
}

void saveBeaconThreshold(size_t i, int dbm) {
  if (i >= listCount) return;
  char k[16];
  thresholdKey(k, sizeof(k), list[i]);
  prefs.putInt(k, dbm);
}

void clearBeaconThresholds() {
  for (size_t i = 0; i < listCount; i++) {
    char k[16];
    thresholdKey(k, sizeof(k), list[i]);
    prefs.remove(k);
  }
}

bool loadCompassCalibrated() { return prefs.getBool("imu_cal", false); }
void saveCompassCalibrated() { prefs.putBool("imu_cal", true); }

bool loadSimGps() { return prefs.getBool("gps_sim", false); }
void saveSimGps(bool on) { prefs.putBool("gps_sim", on); }

}  // namespace dest
