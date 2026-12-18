# Guidy — 테마파크 나침반

화면 속 화살표 하나로 **목적지와 친구를 찾아 주는 테마파크용 휴대 나침반**입니다. 임베디드 실습 팀 프로젝트로 만들었습니다.

- **길찾기**: GPS로 구한 목적지 방향과 9축 방향 센서로 잰 내가 보는 방향의 차이만큼 화살표를 돌립니다.
- **도착 확인**: 목적지에 둔 BLE 비콘의 신호 세기로 도착을 판정합니다.
- **친구 찾기**: 기기끼리 LoRa(922.1MHz)로 위치를 주고받습니다. 휴대폰이나 인터넷은 필요 없습니다.
- **조작**: 터치 대신 회전 링과 버튼을 씁니다.

설계 전체는 [`테마파크_나침반_개발_인수인계.md`](테마파크_나침반_개발_인수인계.md)에 있습니다.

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
