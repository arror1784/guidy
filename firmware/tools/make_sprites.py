#!/usr/bin/env python3
"""CrowPanel 픽셀 그림 생성: 화살표 32방향 + 놀이기구 아이콘

  python3 firmware/tools/make_sprites.py

출력: firmware/crowpanel/src/gen/sprites.h / sprites.c
  - 그림은 팔레트 번호(1바이트/픽셀) 배열. 화면 코드가 실행 중에 정수배 확대해서 RGB565 버퍼로 펼침
    (LVGL 이미지 디코더를 거치지 않음 → lv_conf 의 이미지 캐시 0 영향 없음)
  - 화살표: 다각형을 돌린 뒤 24x24 격자에 다시 찍어서 어느 방향이든 선 굵기가 같은 픽셀 화살표
  - 아이콘: 아래 ICONS 의 16x16 텍스트 그림 (문자 = 팔레트)
"""
import math
import pathlib

HERE = pathlib.Path(__file__).resolve().parent
OUT = HERE.parent / "crowpanel" / "src" / "gen"

# 컨셉 팔레트 (docs/나침반.pdf 8쪽) + 음영용 어두운 색
PALETTE = [
    ("_", None),        # 0 투명
    ("R", 0xE2483D),    # 1 빨강
    ("r", 0x9C2A22),    # 2 어두운 빨강 (화살표 테두리)
    ("C", 0xFFF8E7),    # 3 크림
    ("Y", 0xF6C343),    # 4 노랑
    ("N", 0x1E2A4A),    # 5 남색
    ("B", 0x3E7CC9),    # 6 파랑
    ("T", 0x2BA59B),    # 7 청록
    ("G", 0x6BBF59),    # 8 초록
    ("K", 0x10162A),    # 9 아주 어두운 남색 (아이콘 테두리)
    ("y", 0xB98A1E),    # 10 어두운 노랑
]
CHAR_TO_INDEX = {c: i for i, (c, _) in enumerate(PALETTE)}

ARROW_FRAMES = 32
ARROW_GRID = 48  # 화면에서 x3 = 144px (24x6 은 픽셀이 커서 회전 시 우글우글해 보였음)


def arrow_polygon():
    """위쪽(0°)을 가리키는 화살표, 격자 중심 기준 좌표 (단위: 격자 칸, 48칸 기준)"""
    return [
        (0.0, -21.0),   # 끝
        (16.0, -3.0),
        (6.5, -3.0),
        (6.5, 19.0),
        (-6.5, 19.0),
        (-6.5, -3.0),
        (-16.0, -3.0),
    ]


def inside(poly, x, y):
    n = len(poly)
    c = False
    j = n - 1
    for i in range(n):
        xi, yi = poly[i]
        xj, yj = poly[j]
        if (yi > y) != (yj > y) and x < (xj - xi) * (y - yi) / (yj - yi) + xi:
            c = not c
        j = i
    return c


def arrow_frame(angle_deg):
    a = math.radians(angle_deg)
    ca, sa = math.cos(a), math.sin(a)
    poly = [(x * ca - y * sa, x * sa + y * ca) for x, y in arrow_polygon()]
    g = ARROW_GRID
    fill = [[False] * g for _ in range(g)]
    for py in range(g):
        for px in range(g):
            # 칸마다 4x4 표본 → 절반 이상 걸치면 칠함
            hits = 0
            for sy in range(4):
                for sx in range(4):
                    if inside(poly, px + (sx + 0.5) / 4 - g / 2, py + (sy + 0.5) / 4 - g / 2):
                        hits += 1
            fill[py][px] = hits >= 8
    # 남색 바탕에서 잘 보이도록: 빨강 몸통 + 바깥쪽 크림색 테두리(1칸, 8방향)
    out = [[0] * g for _ in range(g)]
    for py in range(g):
        for px in range(g):
            if fill[py][px]:
                out[py][px] = CHAR_TO_INDEX["R"]
            elif any(
                0 <= px + dx < g and 0 <= py + dy < g and fill[py + dy][px + dx]
                for dx in (-1, 0, 1)
                for dy in (-1, 0, 1)
            ):
                out[py][px] = CHAR_TO_INDEX["C"]
    return out


# 16x16 아이콘. 컨셉 문서 스타일을 참고해 새로 그림.
ICONS = {
    "pin": """
______KKKK______
____KKRRRRKK____
___KRRRRRRRRK___
__KRRRRCCRRRRK__
__KRRRCCCCRRRK__
__KRRRCCCCRRRK__
__KRRRRCCRRRRK__
___KRRRRRRRRK___
___KRRRRRRRRK___
____KRRRRRRK____
_____KRRRRK_____
_____KRRRRK_____
______KRRK______
______KRRK______
_______KK_______
________________""",
    "coaster": """
________________
_KK_________KK__
KRRK_______KRRK_
KRRRK_____KRRRK_
_KRRRK___KRRRK__
__KRRRKKKRRRK___
___KRRRRRRRK____
____KKRRRKK_____
___KYYKKKYYK____
__KYYYYYYYYYK___
__KBBKBBKBBKK___
__KYKKYKKYKKK___
_KYK__KK__KYK___
KYK___KK___KYK__
YK____KK____KY__
KKKKKKKKKKKKKKKK""",
    "flume": """
________________
_______KK_______
______KTTK______
_____KTTTTK_____
____KTTTTTTK____
___KTTTTTTTTK___
__KBBBBBBBBBBK__
_KBBBKYYYYKBBBK_
_KBBKYyYYyYKBBK_
_KBBKyyyyyyKBBK_
_KBBBKKKKKKBBBK_
KBCBBBBBBBBBCBBK
KBBCBBBCBBBCBBBK
KBBBCCCBCCCBBBBK
_KBBBBBBBBBBBBK_
__KKKKKKKKKKKK__""",
    "viking": """
_______KK_______
_______KK_______
______KRRK______
_____KR__RK_____
____KR____RK____
___KR______RK___
__KR________RK__
_KYYYYYYYYYYYYK_
_KyYYKYYKYYKYyK_
__KyyyyyyyyyyK__
___KKKKKKKKKK___
____KYK__KYK____
___KYK____KYK___
__KYK______KYK__
_KYK________KYK_
KKKKKKKKKKKKKKKK""",
    "drop": """
______KKKK______
______KYYK______
_____KRRRRK_____
_____KRCCRK_____
_____KRRRRK_____
______KYYK______
______KCCK______
______KCCK______
______KCCK______
______KCCK______
_____KKCCKK_____
____KBBCCBBK____
____KBBBBBBK____
____KBBBBBBK____
___KBBBBBBBBK___
KKKKKKKKKKKKKKKK""",
    "ferris": """
_____KKKKKK_____
___KKRK__KYKK___
__KR_K____K_YK__
_K___K____K___K_
_KK___K__K___KK_
KTK____KK____KBK
K___KKKKKKKK___K
K______KK______K
KGK____KK____KYK
_K____K__K____K_
_K___K____K___K_
__KR_K____K_BK__
___KKK____KKK___
_____K____K_____
____K______K____
KKKKKKKKKKKKKKKK""",
    "carousel": """
_______KK_______
______KTTK______
_____KRYRYK_____
___KKRYRYRYKK___
__KRYRYRYRYRYK__
_KKKKKKKKKKKKKK_
__K__K____K__K__
__K_KK____KK_K__
__KKRK____KBKK__
__K_KK____KK_K__
__K__K____K__K__
_KBBBBBBBBBBBBK_
_KYKYKYKYKYKYKK_
_KKKKKKKKKKKKKK_
________________
________________""",
    "castle": """
_K__K______K__K_
KRK_KRK__KRK_KRK
KKKKKKK__KKKKKKK
_KBBBK____KBBBK_
_KBBBKKKKKKBBBK_
_KBBBKBBBBKBBBK_
_KBKBKBKKBKBKBK_
_KBBBKBBBBKBBBK_
_KBBBKBBBBKBBBK_
_KBBBKBKKBKBBBK_
_KBBBKBKKBKBBBK_
_KBBBKKYYKKBBBK_
_KBBBKYYYYKBBBK_
_KBBBKYYYYKBBBK_
_KKKKKKKKKKKKKK_
________________""",
    "balloon": """
_____KKKKKK_____
___KKRYRYRYKK___
__KRYRYRYRYRYK__
_KRYRYRYRYRYRYK_
_KRYRYRYRYRYRYK_
_KRYRYRYRYRYRYK_
__KRYRYRYRYRYK__
___KRYRYRYRYK___
____KK_KK_KK____
_____K_KK_K_____
______KKKK______
_____KyyyyK_____
_____KYYYYK_____
_____KyyyyK_____
______KKKK______
________________""",
    "friend": """
________________
_____KKKKKK_____
____KCCCCCCK____
___KCCCCCCCCK___
___KCKCCCCKCK___
___KCCCCCCCCK___
___KCCKKKKCCK___
____KCCCCCCK____
_____KKKKKK_____
___KKTTTTTTKK___
__KTTTTTTTTTTK__
_KTTTKTTTTKTTTK_
_KTTTKTTTTKTTTK_
_KCCKKTTTTKKCCK_
__KK_KBBBBK_KK__
_____KK__KK_____""",
    # 학교 시연용 (2026-12-13): 공대 = 톱니바퀴, 교양동 = 책, 운동장 = 축구공
    "gear": """
______KKKK______
___KK_KYYK_KK___
__KYYKKYYKKYYK__
__KYYYYYYYYYYK__
___KYYYYYYYYK___
_KKKYYYKKYYYKKK_
KYYYYYKCCKYYYYYK
KYYYYKCCCCKYYYYK
KYYYYKCCCCKYYYYK
KYYYYYKCCKYYYYYK
_KKKYYYKKYYYKKK_
___KYYYYYYYYK___
__KYyYYYYYYyYK__
__KyyKKyyKKyyK__
___KK_KyyK_KK___
______KKKK______""",
    "book": """
________________
________________
_KKKKKK__KKKKKK_
KBBBBBBKKBBBBBBK
KBCCCCCBBCCCCCBK
KBCKKKCBBCKKKCBK
KBCCCCCBBCCCCCBK
KBCKKKCBBCKKKCBK
KBCCCCCBBCCCCCBK
KBCKKCCBBCKKKCBK
KBCCCCCBBCCCCCBK
KBCCCCCBBCCCCCBK
KBBBBBBKKBBBBBBK
_KKKKKKBBKKKKKK_
_______KK_______
________________""",
    "ball": """
_____KKKKKK_____
___KKCCKKCCKK___
__KCCCCKKCCCCK__
_KCCCCCCCCCCCCK_
_KKCCCCKKCCCCKK_
KKKCCCKKKKCCCKKK
KKKCCKKKKKKCCKKK
KKCCCKKKKKKCCCKK
KCCCCCKKKKCCCCCK
KCCCCCCCCCCCCCCK
KCCCCCCCCCCCCCCK
_KKCCCCCCCCCCKK_
_KKKCCCCCCCCKKK_
__KKKCCKKCCKKK__
___KKCKKKKCKK___
_____KKKKKK_____""",
}
ICON_ORDER = ["pin", "coaster", "flume", "viking", "drop", "ferris", "carousel", "castle", "balloon", "friend",
              "gear", "book", "ball"]


def parse_icon(name, text):
    rows = [r for r in text.strip("\n").split("\n")]
    assert len(rows) == 16, (name, len(rows))
    out = []
    for r in rows:
        assert len(r) == 16, (name, r)
        out.append([CHAR_TO_INDEX[c] for c in r])
    return out


def rgb565(c):
    r, g, b = (c >> 16) & 0xFF, (c >> 8) & 0xFF, c & 0xFF
    return ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3)


def c_bytes(rows):
    flat = [v for row in rows for v in row]
    return ", ".join(str(v) for v in flat)


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    frames = [arrow_frame(i * 360.0 / ARROW_FRAMES) for i in range(ARROW_FRAMES)]
    icons = [parse_icon(n, ICONS[n]) for n in ICON_ORDER]

    h = [
        "// 생성 파일: firmware/tools/make_sprites.py 로 다시 만들 것 (직접 수정 금지)",
        "#pragma once",
        "#include <stdint.h>",
        "",
        f"#define SPRITE_PALETTE_SIZE {len(PALETTE)}",
        f"#define ARROW_FRAMES {ARROW_FRAMES}",
        f"#define ARROW_GRID {ARROW_GRID}",
        f"#define ICON_GRID 16",
        f"#define ICON_SPRITES {len(ICON_ORDER)}",
        "",
        "// 팔레트 RGB565, 0번은 투명",
        "extern const uint16_t sprite_palette[SPRITE_PALETTE_SIZE];",
        "// 화살표: [방향][ARROW_GRID*ARROW_GRID] 팔레트 번호, 0번 = 위쪽, 시계방향",
        "extern const uint8_t arrow_frames[ARROW_FRAMES][ARROW_GRID * ARROW_GRID];",
        f"// 아이콘: guidy::Icon 순서 ({', '.join(ICON_ORDER)})",
        "extern const uint8_t icon_sprites[ICON_SPRITES][ICON_GRID * ICON_GRID];",
        "",
    ]
    c = [
        "// 생성 파일: firmware/tools/make_sprites.py 로 다시 만들 것 (직접 수정 금지)",
        '#include "sprites.h"',
        "",
        "const uint16_t sprite_palette[SPRITE_PALETTE_SIZE] = {"
        + ", ".join("0x%04X" % (rgb565(col) if col is not None else 0) for _, col in PALETTE)
        + "};",
        "",
        "const uint8_t arrow_frames[ARROW_FRAMES][ARROW_GRID * ARROW_GRID] = {",
    ]
    for f in frames:
        c.append("  {" + c_bytes(f) + "},")
    c.append("};")
    c.append("")
    c.append("const uint8_t icon_sprites[ICON_SPRITES][ICON_GRID * ICON_GRID] = {")
    for name, ic in zip(ICON_ORDER, icons):
        c.append(f"  /* {name} */ {{" + c_bytes(ic) + "},")
    c.append("};")
    (OUT / "sprites.h").write_text("\n".join(h) + "\n")
    (OUT / "sprites.c").write_text("\n".join(c) + "\n")
    print(f"sprites: {ARROW_FRAMES} arrow frames, {len(icons)} icons -> {OUT}")

    # 미리보기 (터미널): 0°, 45°, 90° 화살표
    for idx in (0, 4, 8):
        print(f"--- arrow frame {idx} ({idx * 360 / ARROW_FRAMES:.2f} deg)")
        for row in frames[idx]:
            print("".join(PALETTE[v][0] if v else "." for v in row))


if __name__ == "__main__":
    main()
