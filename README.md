# Guidy — 테마파크 나침반

화면 속 화살표 하나로 **목적지와 친구를 찾아 주는 테마파크용 휴대 나침반**입니다. 임베디드 실습 팀 프로젝트로 만들었습니다.

- **길찾기**: GPS로 구한 목적지 방향과 9축 방향 센서로 잰 내가 보는 방향의 차이만큼 화살표를 돌립니다.
- **도착 확인**: 목적지에 둔 BLE 비콘의 신호 세기로 도착을 판정합니다.
- **친구 찾기**: 기기끼리 LoRa(922.1MHz)로 위치를 주고받습니다. 휴대폰이나 인터넷은 필요 없습니다.
- **조작**: 터치 대신 회전 링과 버튼을 씁니다.

저장소: https://github.com/arror1784/guidy

## 시스템 구성

```
GPS 모듈 (L76K)     ──UART──┐
9축 방향 센서 (BNO085) ──I2C───┤
비콘 (XIAO ESP32-C3) ──BLE───┼──▶ Heltec V4 ◀──UART──▶ CrowPanel 2.1
친구 나침반          ◀─LoRa─▶┘    (계산·통신)          (화면·링·버튼)
```

| 보드 | 역할 |
|---|---|
| Heltec WiFi LoRa 32 V4 | 센서 읽기, 방향·거리 계산, 비콘 도착 판정, LoRa 친구 통신 |
| CrowPanel 2.1 (480×480 원형) | LVGL 9 화면, 회전 링·버튼 입력. 받은 값을 그리기만 함 |
| XIAO ESP32-C3 × 3 | 목적지 비콘 (`GUIDY-01`~`03` BLE 광고) |

## 핀 배치 (Heltec V4)

실제 값은 [`firmware/heltec/include/pins.h`](firmware/heltec/include/pins.h)에 있습니다.

| 연결 | Heltec GPIO | 비고 |
|---|---|---|
| CrowPanel UART | TX 43 → CrowPanel RX, RX 44 ← CrowPanel TX | 115200bps, GND 공통 |
| BNO085 (I2C) | SDA 47, SCL 48 | 100kHz. RST·INT 는 연결 안 함 |
| GPS L76K (UART) | TX 38, RX 39, Wake 40, PPS 41, Reset 42, 전원 34 | 9600bps, 보드 GNSS 커넥터 |
| 배터리 전압 | 3 | 100kΩ:100kΩ 분압 |
| LoRa SX1262 | 8~14 (보드 내부 배선) | 증폭기 제어 2, 5, 7, 46 은 다른 용도로 쓰지 않음 |

- BNO085 를 처음 설계한 GPIO 5/6 에서 47/48 로 옮겼습니다. GPIO5 는 LoRa 증폭기 제어 핀이라 I2C 로 쓰면 LoRa 수신이 망가집니다.
- CrowPanel 쪽 UART 커넥터(1.25mm 4핀) 순서는 **RX | TX | 5V | GND** 입니다.

## LoRa 설정

실제 값은 [`firmware/heltec/include/config.h`](firmware/heltec/include/config.h)에 있습니다.

| 항목 | 값 |
|---|---|
| 주파수 | 922.1MHz (KR920) |
| 대역폭 / 확산 계수 / 부호율 | 125kHz / SF9 / 4/5 |
| 출력 | 안테나 단자 12dBm (안테나 이득을 더해 14dBm EIRP 이하). 보드 증폭기 이득을 부팅 때 판별해 빼서 설정 |
| 송신 주기 | 5초 + 무작위 0~1초 (충돌 방지), 보내기 전 채널 감지(CAD) |
| 그룹 | `GUIDY_GROUP_ID` 가 같은 기기끼리만 받음 |
| 끊김 판정 | 30초 넘게 소식이 없으면 "신호 끊김" |

패킷(16바이트): `그룹 ID | 기기 ID | 순번 | 플래그(GPS 고정 등) | 위도(int32, ×1e7) | 경도(int32, ×1e7) | 배터리 | 예비 2바이트 | CRC8`

## 길찾기 계산

[`firmware/lib/guidy/src/guidy_nav.h`](firmware/lib/guidy/src/guidy_nav.h) · [`guidy_navigator.h`](firmware/lib/guidy/src/guidy_navigator.h)

1. **거리**: 내 GPS 위치와 목표(목적지 또는 친구) 좌표 사이를 하버사인 공식으로 계산합니다. 멈춰 있을 때는 최근 위치를 평균해 흔들림을 줄입니다.
2. **목표 방위각**: 내 위치에서 목표를 바라보는 방향 (진북 0°, 시계방향).
3. **내가 보는 방향**: BNO085 가 주는 자북 기준 방향에 자편각(-8.5°)과 장착 방향 보정값을 더해 진북 기준으로 바꿉니다.
4. **화살표 각도** = 목표 방위각 − 내가 보는 방향. 0° 는 기기 정면입니다.
5. 내가 보는 방향은 필터(α 0.3)로 부드럽게 합니다. 359°→1° 처럼 0° 를 지날 때 반대로 돌지 않도록 각도 차이를 ±180° 로 접어서 더합니다.
6. 위치를 모르면 화살표는 북쪽을 가리키는 일반 나침반이 됩니다. 도착은 GPS 가 아니라 비콘 신호 세기로 판정합니다.

## UART 프레임 (Heltec ↔ CrowPanel)

[`firmware/lib/guidy/src/guidy_protocol.h`](firmware/lib/guidy/src/guidy_protocol.h) · 115200bps 8N1 · 프로토콜 v5

```
| 0xAA | 0x55 | TYPE (1B) | LEN (1B) | PAYLOAD (LEN B, 최대 64) | CRC8 (1B) |
CRC8 = CRC-8/SMBUS(TYPE, LEN, PAYLOAD...)
```

| 방향 | TYPE | 이름 | 내용 · 주기 |
|---|---|---|---|
| Heltec → CrowPanel | 0x01 | NAV | 화살표 각도(0.1°), 거리(m), 상태 플래그 · 약 15Hz |
| | 0x02 | PEERS | 친구 목록 (최대 8명, 경과 시간) · 1초 |
| | 0x03 | STATUS | 배터리, GPS 상태, 나침반 정확도 · 0.5초 |
| | 0x04 | NAME | 안내 중인 대상 이름, 알림 문구 |
| | 0x05 | LIST_ITEM | 목적지 목록 한 항목 · 5초마다 전체 |
| | 0x06 | CURRENT | 현재 안내 상태 (CrowPanel 재부팅 복원용) |
| | 0x07 | CAL_INFO | 보정 상태 (관리자 화면용) |
| CrowPanel → Heltec | 0x81 | INPUT | 링·버튼 입력 (디버그용) |
| | 0x82 | SELECT | 안내 대상 선택 / 안내 끝 |
| | 0x83 | LIST_REQ | 목록 다시 요청 |
| | 0x84 | ADMIN | 위치 저장, GPS 전환, 보정 |

화면 흐름은 CrowPanel 이 정하고, 계산은 Heltec 이 합니다. 페이로드는 packed struct 를 그대로 보내므로, 구조를 바꾸면 두 보드를 함께 다시 빌드합니다.

## 전원 배선

```
LiPo 3.7V 3000mAh ── 충전·방전 모듈 (USB-C 충전, 3.7V → 5V 승압)
                              │ 5V
                        [로커 스위치]        ← 5V 출력 쪽에 있어 꺼도 충전됨
                              │
                       Heltec 5V 핀 ─────── CrowPanel UART 커넥터 5V
                       Heltec 3V3 ───────── BNO085 VIN
              GND: 충전·방전 모듈 · Heltec · CrowPanel · BNO085 모두 공통

LiPo + ── 100kΩ ──┬── 100kΩ ── GND
                  └── Heltec GPIO3 (배터리 전압 측정)
```

- 펌웨어를 올릴 때(Heltec, CrowPanel 모두)는 **로커 스위치를 끄고** USB 를 꽂습니다. 외부 5V 와 PC 의 5V 가 부딪칠 수 있습니다.
- Heltec 자체 배터리 커넥터는 쓰지 않습니다 (5V 가 나오지 않아 CrowPanel 을 켤 수 없음).
- 비콘: LiPo 500mAh → 슬라이드 스위치 → XIAO 뒷면 BAT+/BAT−. USB-C 로 충전합니다.

## 폴더 구조

```
firmware/
├─ lib/guidy/      공용 코드 (헤더만). Heltec·CrowPanel·PC 테스트가 함께 씀
├─ heltec/         메인 보드 펌웨어
├─ crowpanel/      디스플레이 보드 펌웨어
├─ beacon/         비콘 펌웨어 (env: beacon1/2/3)
├─ tests/          PC에서 도는 단위 테스트 (PlatformIO native)
└─ tools/          폰트·픽셀 그림 생성 스크립트
```

## 코드 구조

### `firmware/lib/guidy/src/` — 공용 로직
| 파일 | 내용 |
|---|---|
| `guidy_protocol.h` | Heltec↔CrowPanel UART 프레임(`AA 55 · 종류 · 길이 · 내용 · CRC8`)과 파서 |
| `guidy_crc.h` | CRC-8 |
| `guidy_nav.h` | 하버사인 거리·방위각, 자편각 보정, 화살표 각도, 각도 필터 |
| `guidy_navigator.h` | 센서 값 → 안내 메시지(방향·거리) |
| `guidy_arrival.h` | 비콘 RSSI 도착 판정 (필터 + 1초 유지 + 히스테리시스) |
| `guidy_beacon.h` | 비콘 BLE 광고 형식 |
| `guidy_peer.h` / `guidy_peer_table.h` | LoRa 친구 패킷(16바이트)과 친구 목록 |
| `guidy_gps_avg.h` / `guidy_gps_sim.h` | GPS 평균, 실내 시연용 가상 GPS |
| `guidy_calib.h` | 보정 상태 (나침반·북쪽·위치·도착 거리) |
| `guidy_flow.h` | 화면 흐름 (시작 → 선택 → 안내 → 도착, 친구 목록, 관리자 메뉴) |
| `guidy_arrow.h` / `guidy_icons.h` | 화살표 32방향 번호 선택, 아이콘 키 |

### `firmware/heltec/` — 메인 보드
| 파일 | 내용 |
|---|---|
| `src/main.cpp` | 메인 루프, CrowPanel 통신, 시리얼 명령 |
| `src/gnss.cpp` | GPS(L76K) 읽기 |
| `src/imu.cpp` | 9축 방향 센서(BNO085, I2C 100kHz) |
| `src/beacons.cpp` | BLE 비콘 스캔 |
| `src/lora_link.cpp` | LoRa 송수신 (SX1262) |
| `src/destinations.cpp` | 목적지 목록 읽기 (`data/destinations.json`) |
| `src/debug_oled.cpp` | 개발용 OLED 디버그 화면 |
| `include/pins.h`, `config.h` | 핀 배치, LoRa·타이밍 설정 |

### `firmware/crowpanel/` — 디스플레이 보드
| 파일 | 내용 |
|---|---|
| `src/main.cpp` | 메인 루프, UART 수신, 링·버튼 입력, 화면 흐름 연결 |
| `src/ui.cpp` | LVGL 화면 구성과 갱신 |
| `src/board.cpp` | 화면·LVGL 초기화, 엔코더·버튼 드라이버 |
| `src/pixelart.cpp` | 픽셀 아트 화살표·아이콘 그리기 |
| `src/gen/` | 생성된 한글 폰트(갈무리11)와 스프라이트. 직접 고치지 않음 |

### `firmware/tools/`
| 파일 | 내용 |
|---|---|
| `make_fonts.py` | 한글 폰트 → `crowpanel/src/gen/font_ko_*.c` |
| `make_sprites.py` | 화살표·아이콘 → `crowpanel/src/gen/sprites.c` |
