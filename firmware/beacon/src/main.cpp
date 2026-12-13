// Guidy BLE 비콘 (Seeed XIAO ESP32C3)
// 연결 없이 광고만 송출. 좌표는 비콘이 보내지 않고 나침반 기기에 미리 저장되어 있음.
#include <Arduino.h>
#include <NimBLEDevice.h>

#include "guidy_beacon.h"

#ifndef BEACON_ID
#error "BEACON_ID 를 build_flags 로 지정하세요 (예: -DBEACON_ID=1)"
#endif

// 광고 간격 (0.625ms 단위). 160 = 100ms, 320 = 200ms
static constexpr uint16_t kAdvMinInterval = 160;
static constexpr uint16_t kAdvMaxInterval = 320;
// 송신 출력 (dBm). 도착 판정 RSSI 기준값은 이 값을 바꾸면 다시 실측해야 함.
static constexpr int kTxPowerDbm = 0;

void setup() {
  // 전력 절약: 기본 160MHz → 80MHz (BLE 가 동작하는 최저 클럭). 광고 간격·출력은 그대로라 도착 판정 기준값 영향 없음
  setCpuFrequencyMhz(80);
  Serial.begin(115200);

  char name[16];
  guidy::beaconName(BEACON_ID, name, sizeof(name));

  NimBLEDevice::init(name);
  NimBLEDevice::setPower(kTxPowerDbm);

  uint8_t mfg[guidy::kBeaconMfgSize];
  guidy::encodeBeaconMfg(BEACON_ID, mfg);

  NimBLEAdvertisementData adv;
  adv.setFlags(BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP);
  adv.setManufacturerData(mfg, sizeof(mfg));
  adv.setName(name);

  NimBLEAdvertising *advertising = NimBLEDevice::getAdvertising();
  advertising->setAdvertisementData(adv);
  advertising->setMinInterval(kAdvMinInterval);
  advertising->setMaxInterval(kAdvMaxInterval);
  advertising->start();

  Serial.printf("[beacon] %s advertising, tx=%d dBm, cpu=%luMHz\n", name, kTxPowerDbm, (unsigned long)getCpuFrequencyMhz());
}

void loop() {
  // 5초마다 살아 있음 표시 (USB 시리얼 모니터용)
  static uint32_t last = 0;
  if (millis() - last >= 5000) {
    last = millis();
    Serial.printf("[beacon] id=%d alive, uptime=%lus\n", BEACON_ID, millis() / 1000);
  }
  delay(100);
}
