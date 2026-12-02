#include "debug_oled.h"

#if GUIDY_DEBUG_OLED

#include <Adafruit_SSD1306.h>
#include <Arduino.h>
#include <Wire.h>

#include "pins.h"

namespace debugoled {

namespace {
// 보드 OLED: SSD1315 (SSD1306 호환) 128x64, 전용 I2C(GPIO17 SDA / 18 SCL), 리셋 GPIO21, 전원 Vext(GPIO36)
constexpr int kSda = 17;
constexpr int kScl = 18;
constexpr int kRst = 21;
constexpr uint8_t kAddr = 0x3C;

Adafruit_SSD1306 oled(128, 64, &Wire1, kRst);
bool ready = false;
uint32_t lastDraw = 0;

bool probe() {
  Wire1.beginTransmission(kAddr);
  return Wire1.endTransmission() == 0;
}
}  // namespace

void begin() {
  Wire1.begin(kSda, kScl, 400000);
  // Vext 동작 레벨이 출처마다 달라서(Meshtastic: LOW=켜짐, 데이터시트: HIGH) 둘 다 시도해서 OLED 가 응답하는 쪽 사용
  pinMode(PIN_VEXT, OUTPUT);
  for (int level : {LOW, HIGH}) {
    digitalWrite(PIN_VEXT, level);
    delay(50);
    pinMode(kRst, OUTPUT);
    digitalWrite(kRst, LOW);
    delay(5);
    digitalWrite(kRst, HIGH);
    delay(20);
    if (probe()) {
      Serial.printf("[oled] found, Vext active %s\n", level == LOW ? "LOW" : "HIGH");
      // periphBegin=false: Wire1 은 위에서 핀 지정해서 이미 시작함
      ready = oled.begin(SSD1306_SWITCHCAPVCC, kAddr, true, false);
      if (ready) {
        oled.setTextColor(SSD1306_WHITE);
        oled.setTextSize(1);
        oled.clearDisplay();
        oled.setCursor(0, 0);
        oled.print("GUIDY dev boot...");
        oled.display();
      }
      return;
    }
  }
  Serial.println("[oled] !! not found (debug display off)");
}

void update(const Info &in, uint32_t now) {
  if (!ready || now - lastDraw < 500) return;
  lastDraw = now;

  oled.clearDisplay();
  oled.setCursor(0, 0);
  oled.printf("GUIDY dev id%02X %3u%%\n", in.selfId, in.batteryPct);
  oled.printf("%s:%.13s%s\n", in.mode, in.target, in.arrived ? " ARR" : "");
  if (in.gpsSim)
    oled.printf("GPS SIMULATED\n");
  else if (in.gpsFix)
    oled.printf("GPS fix %u sat\n", in.sats);
  else
    oled.printf("GPS nofix view%lu %luk\n", static_cast<unsigned long>(in.gpsInView),
                static_cast<unsigned long>(in.gpsBytes / 1000));
  if (in.imuVirtual)
    oled.printf("IMU VIRT %3.0f deg\n", in.headingDeg);
  else if (in.imuOk)
    oled.printf("IMU %3.0f deg acc%u\n", in.headingDeg, in.imuAcc);
  else
    oled.printf("IMU not found\n");
  oled.printf("LoRa %s%s p%u", in.loraOk ? "ok" : "FAIL", in.loraTx ? "" : " noTX", in.peers);
  if (in.lastPeerRssi) oled.printf(" %d", in.lastPeerRssi);
  oled.printf("\n");
  if (in.beaconRssi)
    oled.printf("BLE %d / %d dBm\n", in.beaconRssi, in.beaconThreshold);
  else
    oled.printf("BLE none / %d dBm\n", in.beaconThreshold);
  oled.printf("Panel rx%lu err%lu\n", static_cast<unsigned long>(in.panelFrames),
              static_cast<unsigned long>(in.panelErrors));
  oled.display();
}

}  // namespace debugoled

#else

namespace debugoled {
void begin() {}
void update(const Info &, uint32_t) {}
}  // namespace debugoled

#endif
