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
    guidy_gps_sim.h   가상 GPS (실내 시연)
    guidy_flow.h      CrowPanel 화면 흐름 (시작→선택→안내→도착, 친구 목록, 재부팅 복원)
    guidy_arrow.h     화살표 32방향 번호 + 히스테리시스
    guidy_icons.h     놀이기구 아이콘 키
  heltec/           Heltec WiFi LoRa 32 V4 (두뇌), data/destinations.json = 목적지 목록
  crowpanel/        CrowPanel 2.1 (화면, LVGL 9), src/gen/ = 생성된 폰트·픽셀 그림
  beacon/           XIAO ESP32C3 비콘 (env: beacon1/2/3)
  sim/              Mac 화면 시뮬레이터 (로컬 전용, 저장소에는 없음)
  tests/            PC 에서 도는 단위 테스트 (93개)
  tools/            make_fonts.py (갈무리11 한글 폰트), make_sprites.py (화살표·아이콘), fonts/ (OFL)
```

> **되돌리기:** 새 화면 작업 이전 상태는 `v2-demo-safe` 태그. 문제가 생기면 `git checkout v2-demo-safe` 후 세 보드를 다시 업로드.

## 개발 환경

- **PlatformIO Core 6.2 이상** (VS Code PlatformIO 확장). 6.1 은 ESP32 플랫폼 설치가 거부됨.
- ESP32 플랫폼: **pioarduino 55.03.313** (Arduino Core 3.3.x). 세 프로젝트 모두 같은 버전으로 고정.

```bash
PIO=~/.platformio/penv/bin/pio

cd firmware/tests     && $PIO test -e native          # 공용 코드 단위 테스트
cd firmware/heltec    && $PIO run -t upload && $PIO device monitor   # 개발용(OLED 디버그). 실사용: -e heltec_v4_prod
cd firmware/heltec    && $PIO run -t uploadfs                        # 목적지 목록(JSON) 올리기
cd firmware/crowpanel && $PIO run -e crowpanel21 -t upload && $PIO device monitor
cd firmware/beacon    && $PIO run -e beacon1 -t upload

python3 firmware/tools/make_fonts.py     # 고정 큰 문구(make_fonts.py 의 FIXED_PHRASES)를 바꿨을 때만 (Node 필요)
python3 firmware/tools/make_sprites.py   # 화살표·아이콘 그림을 고쳤을 때만
```

> **업로드 순서:** 통신 형식(`PROTOCOL_VERSION`, 지금 v4)이 바뀌면 Heltec 과 CrowPanel 을 **둘 다** 다시 올릴 것.
> 한쪽만 올리면 CrowPanel 위쪽에 빨간 "버전이 달라요" 가 뜸.

## 현재 상태 (2026-12-03, 실물 확인 완료 항목 위주)

실물 확인 기록은 `docs/실물_확인_체크리스트.md` (로컬 전용, 저장소에는 없음).

### 화면 (CrowPanel)
| 화면 | 내용 | 조작 |
|---|---|---|
| 시작 | Guidy 로고, "현재 위치 찾는 중" | 목록·나침반 상태를 받으면(최대 3초) 자동으로 다음 화면. Heltec 이 안내 중이었으면 그 안내로 바로 복원 |
| 나침반 준비 (켤 때마다) | "기기를 8자로 천천히 돌려 주세요", 정확도 막대 3칸 | 정확도 2 이상이 1초 유지되면 자동으로 선택 화면. 짧게 = 건너뛰기 |
| 선택 "어디로 갈까?" | 놀이기구 아이콘·이름·`< >`·페이지 점, 마지막 항목 "친구 찾기" | 링 = 넘기기, 짧게 = 확정 |
| 친구 찾기 | LoRa 로 받은 일행 목록 + "뒤로" | 링 = 넘기기, 짧게 = 확정 |
| 안내 | 가운데 큰 빨간 픽셀 화살표(32방향), 링 위 노란 마커, 남은 거리 | 짧게 = 선택 화면 |
| 도착 "도착 완료!!" | 초록 배경, 반짝이, "다음 목적지는? ▶" | 짧게 = 다음 목적지에 커서 |

- **터치는 꺼 둠** (2026-12-14, 잡을 때 손가락이 닿아 미스터치가 많음). 다시 켜려면 `crowpanel/platformio.ini` 의 `-DGUIDY_TOUCH=1`
- 위쪽 상태 표시는 가장 중요한 한 가지만: 버전이 달라요 > 연결 끊김 > 관리자 > 가상 GPS > GPS 찾는 중 > 8자로 돌려 주세요
- **관리자 모드:** 버튼을 누른 채 CrowPanel 전원을 켬 → **관리자 메뉴** (아래 보정 표). 메뉴 "나가기" 로 일반 화면,
  일반 화면에서 길게(0.8~3초) = 지금 위치를 커서/안내 중 목적지 좌표로 저장, 3초 이상 = 관리자 메뉴로. 방문객 모드에서는 길게 = 짧게

### 보정 (최초 1회 / 켤 때마다)
| 보정 | 언제 | 어디서 | 하는 법 | 저장 |
|---|---|---|---|---|
| 나침반 센서 보정 | **최초 1회** (센서를 새로 붙였을 때) | 관리자 메뉴 "나침반 보정" | 기기를 8자로 천천히, 여러 방향으로 기울이며 돌림 → 정확도 3 이 2초 유지되면 자동 저장 | BNO085 내부 플래시 |
| 북쪽 맞추기 (장착 방향) | **최초 1회** (센서를 다시 붙이면 다시) | 관리자 메뉴 "북쪽 맞추기" / 시리얼 `n` | 나침반 보정 후, 휴대폰 나침반으로 진북을 확인하고 기기 정면(화살표 위쪽)을 맞춘 뒤 "여기가 북쪽 · 저장" | Heltec NVS |
| 목적지 위치 | **최초 1회** (현장 설치) | 관리자 메뉴 "위치 저장" / 일반 화면 길게 | 목적지 앞에 서서 GPS 가 잡힌 상태로 목적지를 골라 버튼 | Heltec NVS |
| 도착 거리 (비콘 경계) | **최초 1회** (현장 설치, 목적지별) | 관리자 메뉴 "도착 거리" / 시리얼 `ta` | "도착"으로 칠 경계에 서서 목적지를 골라 버튼 → 5초 측정, 중앙값 - 3dB 를 그 목적지 기준값으로 | Heltec NVS (목적지별) |
| 나침반 깨우기 | **켤 때마다** | 전원을 켜면 자동 "나침반 준비" 화면 | 8자로 몇 번 돌리면 정확도 2 이상 → 자동으로 다음 화면 (저장된 센서 보정 덕분에 몇 초면 됨) | 저장 안 함 |

- 관리자 메뉴의 각 항목 아래에 "최초 1회 · 완료/필요" 가 표시됨. 목적지 위치·도착 거리는 "3/4 완료" 처럼 개수로
- 가상 IMU 빌드에서는 나침반 보정·북쪽 맞추기가 "가상 센서 · 필요 없음"
- 시리얼 `t-60` 은 모든 비콘 기준값을 -60 으로 바꾸고 목적지별 보정값을 지움
- 재부팅 복원: CrowPanel 을 리셋하면 Heltec 에서 현재 안내 상태를 받아 이어서 안내. Heltec 을 리셋하면 CrowPanel 이 선택을 다시 보내서 복구
- 한글: 갈무리11(OFL) 24px 는 KS X 1001 2,350자 전체 → 목적지 이름은 자유롭게 바꿔도 됨

### Heltec
GNSS(정지 시 평균), 비콘 도착 판정(RSSI 필터 + 1초 유지 + 히스테리시스, 목적지별 기준값 NVS 저장), LoRa 일행(5초 + 무작위 지연, 채널 감지, FEM 자동 판별·출력 제한),
목적지 목록 JSON, USB 시리얼 명령(`s` 상태, `p` 목록, `b` RSSI 로그, `ta`/`t-60` 도착 기준, `vg`/`vr` 가상 GPS, `g` NMEA, `h90` 가상 방향, `n` 북쪽 보정, `i`/`r` IMU 진단)

**좌표 직접 입력 (핸드폰으로 잰 좌표 등):** `dp <목적지 id> <위도>,<경도>` 예) `dp 1 36.3565,127.4198` (id 는 `p` 로 확인).
관리자 메뉴 "위치 저장"은 위성 5개 이상 · HDOP 2.5 이하 · 8초 정지일 때만 저장됨.

**가상 IMU:** BNO085 납땜 전까지 개발용 빌드(`heltec_v4_dev`)는 가상 센서(`-DGUIDY_VIRTUAL_IMU=1`, 진북 0° 시작, `h90` 으로 변경).
센서를 납땜하면 0 으로. 실사용(prod) 빌드에서는 켤 수 없음.

**가상 GPS (실내 시연):** 관리자 메뉴 "GPS 전환" 또는 시리얼 `vg`. 선택한 목적지에서 40m 떨어진 곳에서 출발해 초속 1.2m 로 다가가다 3m 앞에서 멈춤
→ 도착은 실제 비콘으로 판정. 설정은 저장됨. dev·prod 빌드 모두 사용 가능.

## 목적지 목록 바꾸기 (JSON)

1. `firmware/heltec/data/destinations.json` 에서 `name`(한글 10자 이하)·`icon`(coaster, flume, viking, drop, ferris, carousel, castle, balloon, pin)·`beacon`(비콘 번호, 없으면 0)을 고침. `id`·`key` 는 바꾸지 말 것 (좌표 저장·통신에 씀), 새 항목은 새 `id`·`key` 로 추가 (최대 8개)
2. `cd firmware/heltec && pio run -e heltec_v4_dev -t uploadfs` (실사용 빌드면 `-e heltec_v4_prod`) — 펌웨어 재빌드 불필요
3. 파일이 없거나 형식이 틀리면 내장 기본 목록으로 동작하고 시리얼에 이유를 출력 (`p` 명령으로 현재 목록 확인)

 (중요)

### 1. BNO085 I2C 핀 변경: GPIO 5/6 → **47/48**
Heltec V4.3 보드에서 **GPIO5 는 LoRa 프런트엔드(KCT8103L) CTX 제어 핀**입니다 (Meshtastic `variants/esp32s3/heltec_v4/variant.h`).
I2C 로 쓰면 LoRa 수신 증폭 경로가 흔들립니다. 새 배치: SDA 47, SCL 48 (I2C 100kHz). RST·INT 는 연결 안 함 (2026-12-12 실험: 건드리면 센서가 I2C 에서 사라짐).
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
- UART 커넥터 핀 순서(실물 확인): **RX | TX | 5V | GND**. 배선은 CrowPanel RX←Heltec 43, CrowPanel TX→Heltec 44, GND 공통. 커넥터의 5V 는 **Heltec 5V 핀**에서 받아서 CrowPanel 전원으로 씀 (Heltec 5V 핀 = 스위치 뒤 5V 레일) (2026-12-13 변경, USB-5V-IN 커넥터는 업로드 전용). CrowPanel 업로드할 때도 스위치 끌 것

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
