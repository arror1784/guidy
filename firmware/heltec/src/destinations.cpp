#include "destinations.h"

#include <Arduino.h>
#include <Preferences.h>

namespace dest {

// 시연용 목적지. 이름·비콘 번호는 바꿔도 되고, 좌표는 현장에서 저장하는 게 편함.
static Destination list[] = {
    {1, "Main Gate", 1, false, 0, 0},
    {2, "Water Slide", 2, false, 0, 0},
    {3, "Food Court", 3, false, 0, 0},
};
static constexpr size_t kCount = sizeof(list) / sizeof(list[0]);

static Preferences prefs;
static constexpr const char *kNs = "guidy";

static void key(char *out, size_t cap, uint8_t id) { snprintf(out, cap, "d%u", id); }

void begin() {
  prefs.begin(kNs, false);
  for (auto &d : list) {
    char k[8];
    key(k, sizeof(k), d.id);
    double ll[2];
    if (prefs.getBytes(k, ll, sizeof(ll)) == sizeof(ll)) {
      d.hasCoord = true;
      d.lat = ll[0];
      d.lon = ll[1];
    }
  }
  print();
}

size_t count() { return kCount; }
Destination &at(size_t i) { return list[i % kCount]; }

bool saveCoord(size_t i, double lat, double lon) {
  Destination &d = at(i);
  char k[8];
  key(k, sizeof(k), d.id);
  double ll[2] = {lat, lon};
  if (prefs.putBytes(k, ll, sizeof(ll)) != sizeof(ll)) return false;
  d.hasCoord = true;
  d.lat = lat;
  d.lon = lon;
  return true;
}

void clearCoords() {
  for (auto &d : list) {
    char k[8];
    key(k, sizeof(k), d.id);
    prefs.remove(k);
    d.hasCoord = false;
  }
}

void print() {
  Serial.println("[dest] id  name           beacon  coord");
  for (auto &d : list) {
    if (d.hasCoord)
      Serial.printf("[dest] %-3u %-14s %-7u %.7f, %.7f\n", d.id, d.name, d.beaconId, d.lat, d.lon);
    else
      Serial.printf("[dest] %-3u %-14s %-7u (not set)\n", d.id, d.name, d.beaconId);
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
