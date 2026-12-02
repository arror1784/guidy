#include "destinations.h"

#include <Arduino.h>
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

// 기본 목록: 대전 오월드 놀이기구 (이름은 바꿔도 됨, id 는 바꾸지 말 것)
const Default kDefaults[] = {
    {1, "wildstorm", "와일드스톰", guidy::ICON_COASTER, 1},
    {2, "flume", "후룸라이드", guidy::ICON_FLUME, 2},
    {3, "viking", "슈퍼바이킹", guidy::ICON_VIKING, 3},
    {4, "drop", "자이언트드롭", guidy::ICON_DROP, 0},
};

Destination list[kMaxDestinations];
size_t listCount = 0;
Preferences prefs;
constexpr const char *kNs = "guidy";

// NVS 키는 15자 제한: "c_" + key(최대 13자)
void coordKey(char *out, size_t cap, const Destination &d) { snprintf(out, cap, "c_%.13s", d.key); }

}  // namespace

void begin() {
  prefs.begin(kNs, false);
  listCount = 0;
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

bool loadSimGps() { return prefs.getBool("gps_sim", false); }
void saveSimGps(bool on) { prefs.putBool("gps_sim", on); }

}  // namespace dest
