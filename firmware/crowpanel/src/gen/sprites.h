// 생성 파일: firmware/tools/make_sprites.py 로 다시 만들 것 (직접 수정 금지)
#pragma once
#include <stdint.h>

#define SPRITE_PALETTE_SIZE 11
#define ARROW_FRAMES 32
#define ARROW_GRID 48
#define ICON_GRID 16
#define ICON_SPRITES 13

// 팔레트 RGB565, 0번은 투명
extern const uint16_t sprite_palette[SPRITE_PALETTE_SIZE];
// 화살표: [방향][ARROW_GRID*ARROW_GRID] 팔레트 번호, 0번 = 위쪽, 시계방향
extern const uint8_t arrow_frames[ARROW_FRAMES][ARROW_GRID * ARROW_GRID];
// 아이콘: guidy::Icon 순서 (pin, coaster, flume, viking, drop, ferris, carousel, castle, balloon, friend, gear, book, ball)
extern const uint8_t icon_sprites[ICON_SPRITES][ICON_GRID * ICON_GRID];

