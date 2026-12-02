# Guidy — 테마파크 나침반

임베디드 실습 팀 프로젝트. 설계 전체는 [`테마파크_나침반_개발_인수인계.md`](테마파크_나침반_개발_인수인계.md) 참고.
이 문서는 **코드 구조**와 **인수인계 문서 이후 확인·변경된 사항**만 정리합니다.

## 폴더 구조

```
firmware/
  lib/guidy/        공용 코드 (헤더만). 세 보드와 PC 테스트가 함께 씀
    guidy_protocol.h  Heltec↔CrowPanel UART 프레임 + 스트리밍 파서
    guidy_nav.h       하버사인 거리, 방위각, 자편각, 화살표 각도, 각도 필터
    guidy_peer.h      LoRa 일행 패킷 (16바이트)
    guidy_beacon.h    BLE 비콘 광고 형식
    guidy_arrival.h   비콘 RSSI 도착 판정
    guidy_navigator.h 센서 값 → NAV 메시지
    guidy_peer_table.h 일행 목록
    guidy_gps_avg.h   GPS 평균
  heltec/           Heltec WiFi LoRa 32 V4 (두뇌)
  crowpanel/        CrowPanel 2.1 (화면, LVGL 9)
  beacon/           XIAO ESP32C3 비콘 (env: beacon1/2/3)
  tests/            PC 에서 도는 단위 테스트 (42개)
```

> **되돌리기:** 새 화면(v3) 작업이 발표 전까지 안 끝나면 `git checkout v2-demo-safe` 후 세 보드를 다시 업로드하면 지금까지 확인된 동작으로 돌아감.

## 개발 환경

- **PlatformIO Core 6.2 이상** (VS Code PlatformIO 확장). 6.1 은 ESP32 플랫폼 설치가 거부됨.
- ESP32 플랫폼: **pioarduino 55.03.313** (Arduino Core 3.3.x). 세 프로젝트 모두 같은 버전으로 고정.

```bash
PIO=~/.platformio/penv/bin/pio

cd firmware/tests     && $PIO test -e native          # 공용 코드 단위 테스트
cd firmware/heltec    && $PIO run -t upload && $PIO device monitor   # 개발용(OLED 디버그). 실사용: -e heltec_v4_prod
cd firmware/crowpanel && $PIO run -t upload && $PIO device monitor
cd firmware/beacon    && $PIO run -e beacon1 -t upload
```

## 현재 상태: 전 기능 코드 작성 완료, 실물 미검증

실물 확인 순서는 [`docs/실물_확인_체크리스트.md`](docs/실물_확인_체크리스트.md) 를 따라가면 됩니다.

| 보드 | 기능 |
|---|---|
| Heltec | BNO085 방향(자편각·장착 보정), GNSS 위치(정지 시 평균), BLE 비콘 도착 판정(RSSI 필터+2초 유지+히스테리시스), LoRa 일행 위치 송수신(5초+무작위 지연, 송신 전 채널 감지(LBT), FEM 자동 판별·출력 제한), 목적지 좌표를 현장에서 버튼으로 저장(NVS), USB 시리얼 명령(`n` 북쪽 보정, `b` RSSI 로그, `t-60` 기준값, `ta` 현재 비콘 위치를 도착 경계로 자동 설정, `p`/`c` 좌표, `s` 상태) |
| CrowPanel | 화살표·거리·이름·모드·상태줄, 안내 문구(NO LINK / SIGNAL LOST / NO GPS / CALIBRATE), 도착 시 초록색. 링 회전·짧게·길게 누름을 Heltec 으로 전송. Heltec 없으면 데모 모드 |
| 비콘 | `GUIDY-0N` 이름 + 제조사 데이터로 BLE 광고 (env beacon1/2/3) |

**가상 IMU (2026-12-02~):** BNO085 납땜 전까지 개발용 빌드(`heltec_v4_dev`)는 실제 센서 대신 가상 센서를 씀.
항상 "연결됨·보정 완료" 상태이고 방향은 진북 0°에서 시작, 시리얼 `h90` 처럼 바꿀 수 있음 (OLED 에 `IMU VIRT` 표시).
센서를 납땜하면 `firmware/heltec/platformio.ini` 의 `-DGUIDY_VIRTUAL_IMU=1` 을 0 으로. 실사용(prod) 빌드에서는 켤 수 없음.

**가상 GPS (실내 시연·개발용):** 버튼 **3초** 누르기(또는 시리얼 `vg`)로 실제 GPS ↔ 가상 GPS 전환, 설정은 저장됨.
가상 GPS 는 선택한 목적지에서 40m 떨어진 곳에서 시작해 초속 1.2m 로 다가가다 3m 앞에서 멈춤 → 도착은 실제 비콘으로 판정.
좌표를 저장 안 한 목적지는 가상 좌표를 자동으로 씀. 화면 상태줄에 `GPS SIM` 표시. `vr` = 출발점으로 되돌리기.
dev·prod 빌드 모두 사용 가능 (실내 발표용).

**조작:** 링 = 목적지/일행 바꾸기, 짧게 누름 = 목적지 ↔ 일행 모드, 길게(0.8~3초) 누름 = 지금 위치를 목적지로 저장, 3초 이상 = 실제/가상 GPS 전환.
GPS 가 없을 때는 북쪽을 가리키는 일반 나침반으로 동작합니다.

세 보드 모두 **빌드와 PC 단위 테스트(42개)만 통과**한 상태이고, 실물 동작은 아직 확인하지 않았습니다.

## 목적지 목록 바꾸기 (JSON)

1. `firmware/heltec/data/destinations.json` 에서 `name`(한글 10자 이하)·`icon`(coaster, flume, viking, drop, ferris, carousel, castle, balloon, pin)·`beacon`(비콘 번호, 없으면 0)을 고침. `id`·`key` 는 바꾸지 말 것 (좌표 저장·통신에 씀), 새 항목은 새 `id`·`key` 로 추가 (최대 8개)
2. `cd firmware/heltec && pio run -e heltec_v4_dev -t uploadfs` (실사용 빌드면 `-e heltec_v4_prod`) — 펌웨어 재빌드 불필요
3. 파일이 없거나 형식이 틀리면 내장 기본 목록으로 동작하고 시리얼에 이유를 출력 (`p` 명령으로 현재 목록 확인)

 (중요)

### 1. BNO085 I2C 핀 변경: GPIO 5/6 → **47/48**
Heltec V4.3 보드에서 **GPIO5 는 LoRa 프런트엔드(KCT8103L) CTX 제어 핀**입니다 (Meshtastic `variants/esp32s3/heltec_v4/variant.h`).
I2C 로 쓰면 LoRa 수신 증폭 경로가 흔들립니다. 새 배치: SDA 47, SCL 48, RST 6(권장), INT 4(선택, 코드는 폴링 방식이라 안 씀).
V4.2 보드는 GPIO46 이 PA 제어라 46 도 쓰지 않습니다. → [`firmware/heltec/include/pins.h`](firmware/heltec/include/pins.h)

### 2. GNSS 핀 확정 (원래 V4 = ESP32-S3R2 기준)
| 기능 | GPIO |
|---|---|
| ESP32 TX → GNSS | 38 |
| GNSS → ESP32 RX | 39 |
| PPS | 41 |
| Wake (HIGH=깨움) | 40 |
| Reset (LOW 100ms) | 42 |
| VGNSS 전원 (LOW=켜짐) | 34 |

모듈은 **Quectel L76K, 9600bps** (Meshtastic 설정 기준). ⚠ **V4-R8 (ESP32-S3R8) 은 핀이 다릅니다** (Vext 40, VGNSS 42). 보드 칩 각인을 확인하세요.

### 3. LoRa 출력: 보드에 PA 가 있어 SX1262 설정값 ≠ 실제 출력
V4 는 SX1262 뒤에 프런트엔드 증폭기가 있어 약 **+11dB** 커집니다 (V4.2 실측, Meshtastic 주석). SX1262 를 14dBm 으로 설정하면 실제로는 ~25dBm 이 나갑니다.
국내 기준(LoRaWAN KR920 기본 EIRP: 920.9~921.9MHz 10dBm, 922.1~923.3MHz 14dBm)을 지키려면 SX1262 를 **3dBm 안팎**으로 설정해야 합니다. 법령 원문(과기정통부 「신고하지 아니하고 개설할 수 있는 무선국용 무선기기」 고시)은 아직 확인하지 않았습니다.

### 4. CrowPanel 2.1 사양 확정 (Elecrow 공식 저장소 예제 코드 기준)
- 480×480, ST7701 RGB 인터페이스, 터치 CST8xx(I2C 0x15), IO 확장 PCF8574(0x21)
- 엔코더 A=GPIO42, B=GPIO4, **버튼은 PCF8574 P5** (직접 GPIO 아님)
- UART: GPIO43(TX)/44(RX), 커넥터는 **1.25mm 4핀(ZX-MX 1.25-4P)**. GPIO43 은 보드 LED 와 같은 선
- 라이브러리: **LVGL 9.1.0**, GFX Library for Arduino 1.6.7, PCF8574 2.3.7
- Elecrow README 의 "ESP32 core 2.0.14" 안내는 **옛 내용**입니다. 현재 예제 코드는 core 3.x API 를 씁니다.
- UART 커넥터 핀 순서(실물 확인): **RX | TX | 5V | GND**. 배선은 CrowPanel RX←Heltec 43, CrowPanel TX→Heltec 44, GND 공통. 커넥터의 5V 는 Heltec 에 잇지 않음

### 5. UART 체크섬: XOR → CRC-8
비용은 같고 오류 검출은 훨씬 강합니다. 파서는 부트 로그 속 가짜 `AA 55` 가 진짜 프레임을 삼켜도 다시 훑어서 복구합니다 (테스트 포함).

### 6. Vext(GPIO36) 는 LOW = 켜짐 (실물 확인)
데이터시트는 "HIGH" 라고 적혀 있지만 실물에서 LOW 일 때 OLED 가 켜졌습니다 (Meshtastic 과 같음).

## 남은 확인 항목

- [x] 발표: **2026-12-15**
- [ ] Heltec S3R2 / R8 구분: 펌웨어 부팅 로그 `[board]` 줄로 자동 판별 (PSRAM 2MB = V4 원본). V4.2/V4.3 차이(FEM)는 부팅 때 자동 판별 (`[lora] ... FEM=` 로그)
- [x] CrowPanel UART 커넥터 핀 순서: RX TX 5V GND
- [ ] LoRa 국내 출력 규정 원문, 사용할 채널
- [ ] 배터리 보호회로·극성 (실물)
- [ ] 화면 한글 폰트: Montserrat 에는 한글이 없어 목적지 이름은 지금 영문. 한글이 필요하면 `lv_font_conv` 로 쓸 글자만 뽑은 폰트를 만들어야 함
- [ ] 시연 장소 좌표, 비콘 RSSI 기준값 (실측)

## 참고 출처

- Heltec WiFi LoRa 32 V4.3.1 데이터시트: https://s.heltec.cn/download/WiFi_LoRa_32_V4/datasheet/WiFi_LoRa_32_V4.3.1_Datasheet.pdf
- Heltec V4-R8 위키 (핀 변경표): https://wiki.heltec.org/docs/devices/open-source-hardware/esp32-series/lora-32/wifi-lora-32-v4_r8_board/
- Meshtastic Heltec V4 variant: https://github.com/meshtastic/firmware/tree/develop/variants/esp32s3/heltec_v4
- Elecrow CrowPanel 2.1 저장소: https://github.com/Elecrow-RD/CrowPanel-2.1inch-HMI-ESP32-Rotary-Display-480-480-IPS-Round-Touch-Knob-Screen
- Elecrow 위키: https://elecrow.com/wiki/CrowPanel_2.1inch-HMI_ESP32_Rotary_Display_480_IPS_Round_Touch_Knob_Screen.html
- KR920 LoRaWAN 파라미터: https://www.rfwireless-world.com/terminology/lorawan-frequency-bands-korea-kr
