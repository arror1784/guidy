#!/usr/bin/env python3
"""CrowPanel 한글 픽셀 폰트 생성 (갈무리11, OFL)

  python3 firmware/tools/make_fonts.py        (Node 의 npx 필요)

- font_ko_24: 본문용 24px (갈무리11 의 12px 격자 x2 → 픽셀이 고르게 나옴)
              KS X 1001 한글 2,350자 + ASCII → 목적지 이름을 바꿔도 폰트를 다시 만들 필요 없음
- font_ko_48: 제목·거리용 48px (x4). 숫자·단위와 화면 고정 문구(FIXED_PHRASES)에 쓰는 글자만
              → 고정 문구를 바꾸면 이 스크립트를 다시 실행
출력: firmware/crowpanel/src/gen/font_ko_24.c, font_ko_48.c
"""
import pathlib
import subprocess
import sys

HERE = pathlib.Path(__file__).resolve().parent
OUT = HERE.parent / "crowpanel" / "src" / "gen"
FONT = HERE / "fonts" / "Galmuri11.ttf"
FONT_BOLD = HERE / "fonts" / "Galmuri11-Bold.ttf"

# 48px 로 그리는 고정 문구 (화면 코드 ui.cpp 의 큰 글자와 맞출 것)
FIXED_PHRASES = [
    "어디로 갈까?",
    "도착 완료!!",
    "다음 목적지는?",
    "친구 찾기",
    "현재 위치 찾는 중",
    "Guidy",
    # 나침반 깨우기 / 관리자 메뉴 / 보정 화면
    "나침반 준비",
    "관리자 메뉴",
    "나침반 보정",
    "북쪽 맞추기",
    "위치 저장",
    "도착 거리",
    "GPS 전환",
    "나가기",
]


def ksx1001_hangul() -> str:
    """KS X 1001(완성형) 한글 2,350자: EUC-KR 0xB0A1 ~ 0xC8FE"""
    chars = []
    for hi in range(0xB0, 0xC9):
        for lo in range(0xA1, 0xFF):
            try:
                chars.append(bytes([hi, lo]).decode("euc-kr"))
            except UnicodeDecodeError:
                pass
    return "".join(chars)


def run(font: pathlib.Path, size: int, name: str, symbols: str, ranges: str) -> None:
    out = OUT / f"{name}.c"
    # 생성 파일 주석에 절대 경로(사용자 이름)가 남지 않도록 tools/ 기준 상대 경로로 실행
    rel_font = font.relative_to(HERE)
    rel_out = pathlib.Path("..") / out.relative_to(HERE.parent)
    cmd = [
        "npx", "--yes", "lv_font_conv@1.5.3",
        "--font", str(rel_font),
        "--size", str(size),
        "--bpp", "1",
        "--no-compress",
        "--format", "lvgl",
        "--lv-include", "lvgl.h",
        "--lv-font-name", name,
        "-r", ranges,
        "--symbols", symbols,
        "-o", str(rel_out),
    ]
    print(" ".join(cmd[:8]), "...", name)
    subprocess.run(cmd, check=True, cwd=HERE)
    print(f"  -> {out} ({out.stat().st_size // 1024} KB source)")


def main() -> int:
    OUT.mkdir(parents=True, exist_ok=True)
    hangul = ksx1001_hangul()
    assert len(hangul) == 2350, len(hangul)
    run(FONT, 24, "font_ko_24", hangul + "·▶◀…", "0x20-0x7E")
    fixed = "".join(sorted(set("".join(FIXED_PHRASES)) - set(" ")))
    run(FONT_BOLD, 48, "font_ko_48", fixed + "▶", "0x20-0x7E")
    return 0


if __name__ == "__main__":
    sys.exit(main())
