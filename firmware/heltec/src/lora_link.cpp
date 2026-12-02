#include <RadioLib.h>
#include <SPI.h>

#include "config.h"
#include "pins.h"
#include "sensors.h"

// 0 이면 송신하지 않음 (안테나 없이 켤 때 증폭기 보호용). 예: PLATFORMIO_BUILD_FLAGS=-DGUIDY_LORA_TX=0
#ifndef GUIDY_LORA_TX
#define GUIDY_LORA_TX 1
#endif

namespace loralink {

namespace {

SX1262 radio = new Module(PIN_LORA_NSS, PIN_LORA_DIO1, PIN_LORA_RST, PIN_LORA_BUSY);

volatile bool irq = false;
void IRAM_ATTR onDio1() { irq = true; }

bool started = false;
bool transmitting = false;
uint32_t txStartedAt = 0;
uint32_t nextTxAt = 0;
uint8_t seq = 0;
uint8_t busyStreak = 0;
uint32_t cadForced = 0;
uint32_t txCount = 0, cadBusy = 0, rxCount = 0, rxBad = 0, txFail = 0;
int16_t lastCad = 0, lastTxErr = 0;
uint8_t group = 0;
uint8_t self = 0;
const char *fem = "unknown";
int lnaGainDb = 0;  // 수신 앞단 증폭기 이득. RSSI 를 안테나 기준으로 보정할 때 뺌
float lastSnr = 0;
float lastRawRssi = 0;

// V4 보드의 LoRa 증폭기(FEM) 판별과 제어 핀 설정.
// Meshtastic(src/mesh/LoRaFEMInterface.cpp)과 같은 방법: FEM 전원을 켠 뒤 GPIO2 를 읽어
// HIGH 면 KCT8103L(V4.3), LOW 면 GC1109(V4.2).
// 송신 중에만 HIGH 가 되어야 하는 핀(TX enable)을 돌려줌. 송신 이득(dB)도 함께.
int setupFem(int &gainDb) {
  pinMode(PIN_FEM_POWER, OUTPUT);
  digitalWrite(PIN_FEM_POWER, HIGH);
  delay(1);
  pinMode(PIN_FEM_EN, INPUT);
  delay(1);
  bool kct = digitalRead(PIN_FEM_EN) == HIGH;
  pinMode(PIN_FEM_EN, OUTPUT);
  digitalWrite(PIN_FEM_EN, HIGH);  // CSD: 칩 활성
  if (kct) {
    fem = "KCT8103L (V4.3)";
    gainDb = 13;
    lnaGainDb = 23;  // Meshtastic KCT8103L_LNA_GAIN_DB
    return PIN_FEM_CTX_V43;  // 송신 HIGH, 수신 LOW(LNA 사용)
  }
  fem = "GC1109 (V4.2)";
  gainDb = 11;
  lnaGainDb = 17;  // GC1109 데이터시트 LNA 이득 (Meshtastic variant.h 주석)
  return PIN_FEM_CPS_V42;  // 송신 HIGH(PA 사용), 수신 LOW
}

void scheduleNextTx(uint32_t now) { nextTxAt = now + PEER_TX_INTERVAL_MS + random(PEER_TX_JITTER_MS + 1); }

}  // namespace

bool begin(uint8_t groupId, uint8_t deviceId) {
  group = groupId;
  self = deviceId;

  int gainDb = 0;
  int txEnPin = setupFem(gainDb);
  int8_t sxPower = static_cast<int8_t>(LORA_TARGET_DBM - gainDb);
  if (sxPower < -9) sxPower = -9;

  SPI.begin(PIN_LORA_SCK, PIN_LORA_MISO, PIN_LORA_MOSI, PIN_LORA_NSS);
  int16_t st = radio.begin(LORA_FREQ_MHZ, LORA_BW_KHZ, LORA_SF, LORA_CR, LORA_SYNC_WORD, sxPower, LORA_PREAMBLE,
                           LORA_TCXO_V);
  if (st != RADIOLIB_ERR_NONE) {
    Serial.printf("[lora] !! begin failed, code %d\n", st);
    return false;
  }
  radio.setDio2AsRfSwitch(true);
  radio.setRfSwitchPins(RADIOLIB_NC, txEnPin);
  radio.setCRC(true);
  radio.setDio1Action(onDio1);
  st = radio.startReceive();
  if (st != RADIOLIB_ERR_NONE) {
    Serial.printf("[lora] !! startReceive failed, code %d\n", st);
    return false;
  }
  started = true;
  scheduleNextTx(millis());
  if (!GUIDY_LORA_TX) Serial.println("[lora] TX DISABLED (GUIDY_LORA_TX=0), receive only");
  Serial.printf("[lora] %.1fMHz SF%u BW%.0f, FEM=%s, SX1262 %d dBm (+%d dB) = 약 %d dBm, group=0x%02X id=0x%02X\n",
                LORA_FREQ_MHZ, LORA_SF, LORA_BW_KHZ, fem, sxPower, gainDb, sxPower + gainDb, group, self);
  return true;
}

bool poll(uint32_t now, const guidy::PeerPacket &mine, guidy::PeerPacket &received, int16_t &rssi) {
  if (!started) return false;
  bool got = false;

  if (irq) {
    irq = false;
    if (transmitting) {
      // 송신 완료가 맞는지 확인 (송신 시작 직전에 남은 수신 인터럽트로 송신을 끊지 않도록)
      if (!(radio.getIrqFlags() & RADIOLIB_SX126X_IRQ_TX_DONE)) return got;
      radio.finishTransmit();
      transmitting = false;
    } else {
      // RSSI 는 readData 전에 읽어야 함 (readData 뒤에 읽으면 0 이 나옴, 실물 확인)
      lastRawRssi = radio.getRSSI();
      lastSnr = radio.getSNR();
      // 칩이 잰 값에는 앞단 증폭기 이득이 더해져 있으므로 빼서 안테나 기준으로 맞춤.
      // 아주 가까우면(1~2m) 칩 측정이 0 근처에서 포화돼서 실제보다 세게 안 나옴
      int16_t pktRssi = static_cast<int16_t>(lroundf(lastRawRssi)) - lnaGainDb;
      size_t len = radio.getPacketLength();
      uint8_t buf[guidy::kPeerPacketSize + 8];
      if (len <= sizeof(buf) && radio.readData(buf, len) == RADIOLIB_ERR_NONE) {
        guidy::PeerPacket p;
        rxCount++;
        if (!(guidy::decodePeer(buf, len, p) && p.groupId == group && p.deviceId != self)) rxBad++;
        if (guidy::decodePeer(buf, len, p) && p.groupId == group && p.deviceId != self) {
          received = p;
          rssi = pktRssi;
          got = true;
        }
      }
    }
    radio.startReceive();
  }

  if (transmitting && now - txStartedAt > 2000) {  // 송신 완료 인터럽트를 놓쳤을 때 복구
    Serial.println("[lora] tx timeout, back to rx");
    transmitting = false;
    radio.finishTransmit();
    radio.startReceive();
  }

  if (GUIDY_LORA_TX && !transmitting && static_cast<int32_t>(now - nextTxAt) >= 0) {
    guidy::PeerPacket p = mine;
    p.groupId = group;
    p.deviceId = self;
    p.seq = seq++;
    uint8_t buf[guidy::kPeerPacketSize];
    guidy::encodePeer(p, buf);

    // Listen-before-talk: 채널에 다른 LoRa 신호가 있으면 잠깐 뒤로 미룸 (충돌 감소, 국내 LBT 규정 대응)
    radio.standby();
    ChannelScanConfig_t cfg = {};
    cfg.cad.symNum = RADIOLIB_SX126X_CAD_ON_2_SYMB;
    cfg.cad.detPeak = LORA_CAD_DET_PEAK;
    cfg.cad.detMin = LORA_CAD_DET_MIN;
    cfg.cad.exitMode = RADIOLIB_SX126X_CAD_GOTO_STDBY;
    cfg.cad.timeout = 0;
    // 0 으로 두면 CAD 완료 인터럽트가 DIO1 에 안 나와서 scanChannel 이 영원히 기다림 (실물에서 멈춤 확인)
    cfg.cad.irqFlags = RADIOLIB_IRQ_CAD_DEFAULT_FLAGS;
    cfg.cad.irqMask = RADIOLIB_IRQ_CAD_DEFAULT_MASK;
    int16_t cad = radio.scanChannel(cfg);
    lastCad = cad;
    irq = false;  // CAD 가 일으킨 인터럽트와 직전 수신 인터럽트 흔적을 지움
    if (cad == RADIOLIB_LORA_DETECTED && busyStreak < LORA_CAD_MAX_BUSY) {
      cadBusy++;
      busyStreak++;
      nextTxAt = now + 200 + random(600);
      radio.startReceive();
      return got;
    }
    if (cad == RADIOLIB_LORA_DETECTED) cadForced++;
    busyStreak = 0;
    int16_t txSt = radio.startTransmit(buf, sizeof(buf));
    if (txSt == RADIOLIB_ERR_NONE) {
      txCount++;
      transmitting = true;
      txStartedAt = now;
      Serial.printf("[lora] tx t=%lu\n", static_cast<unsigned long>(now));
    } else {
      txFail++;
      lastTxErr = txSt;
      radio.startReceive();
    }
    scheduleNextTx(now);
  }
  return got;
}

const char *femName() { return fem; }
bool txEnabled() { return GUIDY_LORA_TX; }
void printStats(uint32_t now) {
  Serial.printf("[lora] lastRawRssi=%.1f snr=%.1f lna=%ddB | txEn=%d transmitting=%d tx=%lu txFail=%lu(err %d) cadBusy=%lu cadForced=%lu lastCad=%d rx=%lu rxBad=%lu next_tx_in=%ld ms\n",
                lastRawRssi, lastSnr, lnaGainDb, GUIDY_LORA_TX, transmitting, (unsigned long)txCount, (unsigned long)txFail, lastTxErr,
                (unsigned long)cadBusy, (unsigned long)cadForced, lastCad, (unsigned long)rxCount, (unsigned long)rxBad,
                (long)(int32_t)(nextTxAt - now));
}

}  // namespace loralink
