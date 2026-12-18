#include <TinyGPSPlus.h>

#include "guidy_gps_avg.h"
#include "pins.h"
#include "sensors.h"

#ifndef GNSS_ECHO
#define GNSS_ECHO 0  // 1 이면 NMEA 원문을 USB 시리얼로 출력
#endif

namespace gnss {

static HardwareSerial port(1);
static TinyGPSPlus gps;
static guidy::GpsAverager<8> avg;
static uint32_t bytes = 0;
static bool echo = GNSS_ECHO;
// GSV 문장의 '보이는 위성 수' 필드 (fix 전에도 하늘이 보이는지 알 수 있음). 시스템별(GP/GL/GB...) 최근 값 합산
static TinyGPSCustom gpsInView(gps, "GPGSV", 3);
static TinyGPSCustom bdsInView(gps, "BDGSV", 3);
static TinyGPSCustom bdsInView2(gps, "GBGSV", 3);
static TinyGPSCustom glnInView(gps, "GLGSV", 3);

void begin() {
  pinMode(PIN_GNSS_EN, OUTPUT);
  digitalWrite(PIN_GNSS_EN, LOW);  // VGNSS 켜기
  pinMode(PIN_GNSS_WAKE, OUTPUT);
  digitalWrite(PIN_GNSS_WAKE, HIGH);
  pinMode(PIN_GNSS_RST, OUTPUT);
  digitalWrite(PIN_GNSS_RST, HIGH);
  port.begin(GNSS_BAUD, SERIAL_8N1, PIN_GNSS_RX, PIN_GNSS_TX);
}

bool hasFix();
static bool hadFix = false;

void poll() {
  while (port.available()) {
    char c = static_cast<char>(port.read());
    bytes++;
    if (echo) Serial.write(c);
    gps.encode(c);
  }
  if (gps.location.isUpdated() && gps.location.isValid()) {
    // 걸을 때(약 2km/h 이상)는 평균을 쓰면 위치가 뒤처지므로 최신 값만 씀
    bool moving = gps.speed.isValid() && gps.speed.kmph() > 2.0;
    if (moving) avg.clear();
    avg.add(gps.location.lat(), gps.location.lng());
  }
  // 위치를 잃었다가 다시 잡으면 옛 위치와 섞이지 않게 평균을 비움
  bool fix = hasFix();
  if (hadFix && !fix) avg.clear();
  hadFix = fix;
}

bool hasFix() { return gps.location.isValid() && gps.location.age() < 3000; }

void position(double &lat, double &lon) {
  if (avg.ready()) {
    avg.get(lat, lon);
  } else {
    lat = gps.location.lat();
    lon = gps.location.lng();
  }
}

float hdop() { return gps.hdop.isValid() && gps.hdop.age() < 3000 ? static_cast<float>(gps.hdop.hdop()) : 99.0f; }
uint8_t stableSamples() { return static_cast<uint8_t>(avg.count()); }

uint8_t satellites() { return gps.satellites.isValid() ? static_cast<uint8_t>(gps.satellites.value()) : 0; }

uint8_t fixType() {
  if (!hasFix()) return 0;
  return satellites() >= 4 ? 2 : 1;
}

uint32_t bytesReceived() { return bytes; }
void setEcho(bool on) { echo = on; }
uint32_t sentencesOk() { return gps.passedChecksum(); }
uint32_t sentencesFailed() { return gps.failedChecksum(); }
uint32_t satellitesInView() {
  uint32_t n = 0;
  for (TinyGPSCustom *c : {&gpsInView, &bdsInView, &bdsInView2, &glnInView})
    if (c->isValid()) n += atoi(c->value());
  return n;
}

}  // namespace gnss
