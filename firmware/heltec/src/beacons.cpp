#include <NimBLEDevice.h>

#include "config.h"
#include "guidy_arrival.h"
#include "guidy_beacon.h"
#include "sensors.h"

namespace beacons {

namespace {

struct Sighting {
  uint8_t id;
  int8_t rssi;
};

// BLE 콜백(NimBLE 태스크) → loop 로 넘기는 작은 링 버퍼
constexpr size_t kQueueSize = 32;
Sighting queue[kQueueSize];
volatile size_t head = 0, tail = 0;
portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;

guidy::ArrivalDetector detectors[kMaxBeaconId + 1] = {
    {BEACON_RSSI_THRESHOLD_DBM, BEACON_HOLD_MS}, {BEACON_RSSI_THRESHOLD_DBM, BEACON_HOLD_MS},
    {BEACON_RSSI_THRESHOLD_DBM, BEACON_HOLD_MS}, {BEACON_RSSI_THRESHOLD_DBM, BEACON_HOLD_MS},
    {BEACON_RSSI_THRESHOLD_DBM, BEACON_HOLD_MS}, {BEACON_RSSI_THRESHOLD_DBM, BEACON_HOLD_MS},
    {BEACON_RSSI_THRESHOLD_DBM, BEACON_HOLD_MS}, {BEACON_RSSI_THRESHOLD_DBM, BEACON_HOLD_MS},
    {BEACON_RSSI_THRESHOLD_DBM, BEACON_HOLD_MS},
};
int currentThreshold = BEACON_RSSI_THRESHOLD_DBM;
bool logging = false;

class ScanCallbacks : public NimBLEScanCallbacks {
  void onResult(const NimBLEAdvertisedDevice *dev) override {
    if (!dev->haveManufacturerData()) return;
    std::string mfg = dev->getManufacturerData();
    uint8_t id;
    if (!guidy::parseBeaconMfg(reinterpret_cast<const uint8_t *>(mfg.data()), mfg.size(), id)) return;
    if (id == 0 || id > kMaxBeaconId) return;
    portENTER_CRITICAL(&mux);
    size_t next = (head + 1) % kQueueSize;
    if (next != tail) {  // 가득 차면 버림
      queue[head] = {id, static_cast<int8_t>(dev->getRSSI())};
      head = next;
    }
    portEXIT_CRITICAL(&mux);
  }
} callbacks;

NimBLEScan *scan = nullptr;

}  // namespace

void begin() {
  NimBLEDevice::init("");
  scan = NimBLEDevice::getScan();
  scan->setScanCallbacks(&callbacks, true);  // 같은 비콘의 광고도 매번 받기 (RSSI 추적)
  scan->setActiveScan(false);
  scan->setInterval(100);
  scan->setWindow(90);
  scan->setMaxResults(0);  // 결과를 쌓지 않고 콜백 후 바로 버림 (안 하면 주변 폰 광고가 힙에 계속 쌓임)
  scan->start(0, false, true);  // 0 = 계속 스캔
  Serial.println("[ble] scanning for GUIDY beacons");
}

void poll(uint32_t now) {
  for (;;) {
    Sighting s;
    portENTER_CRITICAL(&mux);
    bool empty = head == tail;
    if (!empty) {
      s = queue[tail];
      tail = (tail + 1) % kQueueSize;
    }
    portEXIT_CRITICAL(&mux);
    if (empty) break;
    bool arrived = detectors[s.id].update(s.rssi, now);
    if (logging) {
      Serial.printf("[ble] beacon=%u rssi=%d filtered=%.1f threshold=%d arrived=%d\n", s.id, s.rssi,
                    detectors[s.id].filteredRssi(), detectors[s.id].threshold(), arrived);
    }
  }
  if (scan && !scan->isScanning()) scan->start(0, false, true);
}

bool arrived(uint8_t id, uint32_t now) { return id <= kMaxBeaconId && detectors[id].arrived(now); }
bool hasSignal(uint8_t id, uint32_t now) { return id <= kMaxBeaconId && detectors[id].hasSignal(now); }
float rssi(uint8_t id) { return id <= kMaxBeaconId ? detectors[id].filteredRssi() : -127; }

void setThreshold(int dbm) {
  currentThreshold = dbm;
  for (auto &d : detectors) d.setThreshold(dbm);
}
int threshold() { return currentThreshold; }
void setThreshold(uint8_t id, int dbm) {
  if (id <= kMaxBeaconId) detectors[id].setThreshold(dbm);
}
int threshold(uint8_t id) { return id <= kMaxBeaconId ? detectors[id].threshold() : currentThreshold; }
void setLogging(bool on) { logging = on; }

}  // namespace beacons
