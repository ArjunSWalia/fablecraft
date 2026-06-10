// Procedurally generated 16x16 pixel-art tiles, bitmap font and cloud map.
#include "textures.h"
#include "noise.h"
#include "mathx.h"
#include <stdlib.h>
#include <string.h>

static uint8_t atlas[ATLAS_W * ATLAS_H * 4];
static bool atlas_ready = false;

static void px(int tile, int x, int y, int r, int g, int b, int a) {
    int ax = (tile % ATLAS_TILES_PER_ROW) * ATLAS_TILE + x;
    int ay = (tile / ATLAS_TILES_PER_ROW) * ATLAS_TILE + y;
    uint8_t *p = atlas + (ay * ATLAS_W + ax) * 4;
    p[0] = (uint8_t)(r < 0 ? 0 : r > 255 ? 255 : r);
    p[1] = (uint8_t)(g < 0 ? 0 : g > 255 ? 255 : g);
    p[2] = (uint8_t)(b < 0 ? 0 : b > 255 ? 255 : b);
    p[3] = (uint8_t)a;
}

// deterministic per-pixel jitter in [-1, 1)
static float jit(int tile, int x, int y, int salt) {
    return hash3f(x, y, tile * 64 + salt, 0xA71A50u) * 2.0f - 1.0f;
}

static void fill_noise(int t, int r, int g, int b, int amp) {
    for (int y = 0; y < 16; y++)
        for (int x = 0; x < 16; x++) {
            float j = jit(t, x, y, 0);
            px(t, x, y, r + (int)(j * amp), g + (int)(j * amp), b + (int)(j * amp), 255);
        }
}

// scatter a few darker/lighter specks
static void specks(int t, int r, int g, int b, float chance, int salt) {
    for (int y = 0; y < 16; y++)
        for (int x = 0; x < 16; x++)
            if (hash3f(x, y, t * 64 + salt, 0x5BEC5u) < chance)
                px(t, x, y, r, g, b, 255);
}

static void make_grass_top(int t) {
    for (int y = 0; y < 16; y++)
        for (int x = 0; x < 16; x++) {
            float j = jit(t, x, y, 0);
            int g = 150 + (int)(j * 22);
            px(t, x, y, (int)(g * 0.55f), g, (int)(g * 0.34f), 255);
        }
    specks(t, 64, 110, 38, 0.10f, 1);
}

static void make_dirt(int t) {
    fill_noise(t, 134, 96, 67, 16);
    specks(t, 110, 76, 48, 0.12f, 1);
    specks(t, 155, 118, 82, 0.08f, 2);
}

static void make_grass_side(int t) {
    make_dirt(t);
    for (int x = 0; x < 16; x++) {
        int depth = 2 + (int)(hash2f(x, 0, t + 77) * 3.0f);   // 2..4
        for (int y = 0; y < depth; y++) {
            float j = jit(t, x, y, 9);
            int g = 145 + (int)(j * 20);
            px(t, x, y, (int)(g * 0.55f), g, (int)(g * 0.34f), 255);
        }
    }
}

static void make_stone(int t) {
    for (int y = 0; y < 16; y++)
        for (int x = 0; x < 16; x++) {
            float blotch = hash3f(x >> 2, y >> 2, t * 64, 0xB10Cu) * 2.0f - 1.0f;
            float j = jit(t, x, y, 0);
            int v = 128 + (int)(blotch * 10) + (int)(j * 9);
            px(t, x, y, v, v, v, 255);
        }
}

static void make_cobble(int t) {
    for (int y = 0; y < 16; y++)
        for (int x = 0; x < 16; x++) {
            // 4x4-ish stones with jittered borders
            int cx = (x + (int)(jit(t, y, x, 3) * 1.5f)) >> 2;
            int cy = (y + (int)(jit(t, x, y, 4) * 1.5f)) >> 2;
            float shade = hash3f(cx, cy, t, 0xC0B1u);
            int v = 105 + (int)(shade * 55);
            bool border = ((x + (int)(jit(t, y, x, 3) * 1.5f)) & 3) == 0 ||
                          ((y + (int)(jit(t, x, y, 4) * 1.5f)) & 3) == 0;
            if (border) v = 70 + (int)(shade * 20);
            px(t, x, y, v, v, v, 255);
        }
}

static void make_bedrock(int t) {
    for (int y = 0; y < 16; y++)
        for (int x = 0; x < 16; x++) {
            float blotch = hash3f(x >> 1, y >> 1, t * 64, 0xBEDu) * 2.0f - 1.0f;
            int v = 78 + (int)(blotch * 38);
            px(t, x, y, v, v, v, 255);
        }
}

static void make_sand(int t) {
    fill_noise(t, 219, 207, 162, 10);
    specks(t, 196, 182, 134, 0.10f, 1);
    specks(t, 233, 224, 186, 0.08f, 2);
}

static void make_gravel(int t) {
    for (int y = 0; y < 16; y++)
        for (int x = 0; x < 16; x++) {
            float blotch = hash3f((x + 1) >> 1, (y + 1) >> 1, t * 64, 0x96A1u);
            int v = 110 + (int)(blotch * 45);
            int br = v + (int)(jit(t, x, y, 0) * 10);
            px(t, x, y, br, (int)(br * 0.94f), (int)(br * 0.88f), 255);
        }
}

static void make_log_side(int t) {
    for (int x = 0; x < 16; x++) {
        float col = hash2f(x, 0, t + 5);
        int base = 96 + (int)(col * 26);
        bool groove = (hash2u(x, 1, t + 9) % 4) == 0;
        for (int y = 0; y < 16; y++) {
            int v = base + (int)(jit(t, x, y, 0) * 8);
            if (groove) v -= 28;
            px(t, x, y, v, (int)(v * 0.78f), (int)(v * 0.47f), 255);
        }
    }
}

static void make_log_top(int t) {
    for (int y = 0; y < 16; y++)
        for (int x = 0; x < 16; x++) {
            float dx = x - 7.5f, dy = y - 7.5f;
            float d = sqrtf(dx * dx + dy * dy);
            bool ring = ((int)(d * 1.4f) & 1) == 0;
            int v = ring ? 168 : 132;
            v += (int)(jit(t, x, y, 0) * 8);
            if (x == 0 || y == 0 || x == 15 || y == 15 || d > 7.6f) v = 96;
            px(t, x, y, v, (int)(v * 0.80f), (int)(v * 0.50f), 255);
        }
}

static void make_leaves(int t) {
    for (int y = 0; y < 16; y++)
        for (int x = 0; x < 16; x++) {
            float h = hash3f(x, y, t, 0x1EAFu);
            if (h < 0.22f) { px(t, x, y, 0, 0, 0, 0); continue; }
            float j = jit(t, x, y, 2);
            int g = 102 + (int)(j * 26);
            px(t, x, y, (int)(g * 0.42f), g, (int)(g * 0.30f), 255);
        }
}

static void make_planks(int t) {
    for (int y = 0; y < 16; y++) {
        int board = y >> 2;
        float bs = hash2f(board, 0, t + 3);
        int seam_x = (int)(hash2f(board, 7, t + 11) * 16.0f);
        for (int x = 0; x < 16; x++) {
            int v = 168 + (int)(bs * 18) + (int)(jit(t, x, y, 0) * 9);
            if ((y & 3) == 3) v -= 45;                  // horizontal seam
            if (x == seam_x && (y & 3) != 3) v -= 38;   // staggered vertical seam
            px(t, x, y, v, (int)(v * 0.80f), (int)(v * 0.48f), 255);
        }
    }
}

static void make_water(int t) {
    for (int y = 0; y < 16; y++)
        for (int x = 0; x < 16; x++) {
            float j = jit(t, x, y, 0);
            int b = 200 + (int)(j * 18);
            int g = 92 + (int)(j * 12);
            bool streak = ((y + (int)(hash2f(x >> 2, y >> 2, t) * 4.0f)) & 7) == 0 &&
                          hash3f(x, y, t, 0xAA0u) < 0.5f;
            if (streak) { g += 36; b = 235; }
            px(t, x, y, 38, g, b, 168);
        }
}

static void make_glass(int t) {
    for (int y = 0; y < 16; y++)
        for (int x = 0; x < 16; x++) {
            bool frame = x == 0 || y == 0 || x == 15 || y == 15;
            bool streak = (x + y == 20) || (x + y == 21) || (x - y == 6 && x > 8);
            if (frame) px(t, x, y, 198, 220, 226, 255);
            else if (streak) px(t, x, y, 235, 245, 248, 190);
            else px(t, x, y, 0, 0, 0, 0);
        }
}

static void make_brick(int t) {
    for (int y = 0; y < 16; y++)
        for (int x = 0; x < 16; x++) {
            int row = y >> 2;
            int xx = (row & 1) ? x + 4 : x;
            bool mortar = ((y & 3) == 3) || ((xx & 7) == 7);
            if (mortar) {
                int v = 168 + (int)(jit(t, x, y, 0) * 10);
                px(t, x, y, v, (int)(v * 0.93f), (int)(v * 0.88f), 255);
            } else {
                float bs = hash3f(xx >> 3, row, t, 0xB41Cu);
                int r = 148 + (int)(bs * 26) + (int)(jit(t, x, y, 1) * 8);
                px(t, x, y, r, (int)(r * 0.42f), (int)(r * 0.34f), 255);
            }
        }
}

static void make_stonebrick(int t) {
    for (int y = 0; y < 16; y++)
        for (int x = 0; x < 16; x++) {
            bool mortar = ((y & 7) == 7) || ((x & 7) == 7);
            float bs = hash3f(x >> 3, y >> 3, t, 0x57B1u);
            int v = mortar ? 82 : 125 + (int)(bs * 22) + (int)(jit(t, x, y, 0) * 9);
            if (!mortar && hash3f(x, y, t, 0xC4Aceu & 0xFFFFu) < 0.06f) v -= 22;  // small cracks
            px(t, x, y, v, v, v, 255);
        }
}

static void make_ore(int t, int orr, int org, int orb) {
    make_stone(t);
    // a few diamond-shaped nuggets
    for (int k = 0; k < 5; k++) {
        int cx = 2 + (int)(hash2f(k, 0, t + 31) * 12.0f);
        int cy = 2 + (int)(hash2f(k, 1, t + 32) * 12.0f);
        int sz = 1 + (int)(hash2f(k, 2, t + 33) * 2.0f);
        for (int dy = -sz; dy <= sz; dy++)
            for (int dx = -sz; dx <= sz; dx++) {
                if (abs(dx) + abs(dy) > sz) continue;
                int x = cx + dx, y = cy + dy;
                if (x < 0 || x > 15 || y < 0 || y > 15) continue;
                float j = jit(t, x, y, 5);
                px(t, x, y, orr + (int)(j * 20), org + (int)(j * 20), orb + (int)(j * 20), 255);
            }
    }
}

static void make_snow_top(int t) {
    fill_noise(t, 241, 246, 250, 6);
    specks(t, 222, 230, 240, 0.10f, 1);
}

static void make_snow_side(int t) {
    make_dirt(t);
    for (int x = 0; x < 16; x++) {
        int depth = 3 + (int)(hash2f(x, 0, t + 78) * 3.0f);
        for (int y = 0; y < depth; y++) {
            float j = jit(t, x, y, 9);
            int v = 238 + (int)(j * 8);
            px(t, x, y, v, v + 4, 250, 255);
        }
    }
}

static void make_glowstone(int t) {
    for (int y = 0; y < 16; y++)
        for (int x = 0; x < 16; x++) {
            float blotch = hash3f(x >> 1, y >> 1, t, 0x910Du);
            if (blotch > 0.45f) {
                int v = 240 + (int)(jit(t, x, y, 0) * 12);
                px(t, x, y, v, (int)(v * 0.86f), 96, 255);
            } else {
                int v = 150 + (int)(jit(t, x, y, 1) * 14);
                px(t, x, y, v, (int)(v * 0.72f), 52, 255);
            }
        }
}

static void make_crack(int t, int stage) {
    for (int y = 0; y < 16; y++)
        for (int x = 0; x < 16; x++) px(t, x, y, 0, 0, 0, 0);
    int nlines = 3 + stage * 2;
    float maxlen = 4.0f + stage * 3.0f;
    for (int k = 0; k < nlines; k++) {
        float ang = (float)k / nlines * 2.0f * PI_F + hash2f(k, stage, t) * 1.2f;
        float fx = 7.5f, fy = 7.5f;
        for (float d = 0; d < maxlen; d += 0.7f) {
            ang += (hash3f(k, (int)(d * 2), stage, t) - 0.5f) * 0.9f;
            fx += cosf(ang) * 0.7f;
            fy += sinf(ang) * 0.7f;
            int x = (int)fx, y = (int)fy;
            if (x >= 0 && x < 16 && y >= 0 && y < 16) px(t, x, y, 12, 12, 12, 185);
        }
    }
}

static void make_white(int t) {
    for (int y = 0; y < 16; y++)
        for (int x = 0; x < 16; x++) px(t, x, y, 255, 255, 255, 255);
}

// 8x8 icon art scaled 2x into a 16x16 tile
static void icon8(int t, const char *rows[8], int r, int g, int b) {
    for (int y = 0; y < 16; y++)
        for (int x = 0; x < 16; x++) px(t, x, y, 0, 0, 0, 0);
    for (int y = 0; y < 8; y++)
        for (int x = 0; x < 8; x++) {
            char ch = rows[y][x];
            if (ch == '.') continue;
            int rr = r, gg = g, bb = b;
            if (ch == 'o') { rr = mini(255, r + 90); gg = mini(255, g + 90); bb = mini(255, b + 90); }
            if (ch == 'd') { rr = r / 2; gg = g / 2; bb = b / 2; }
            for (int sy = 0; sy < 2; sy++)
                for (int sx = 0; sx < 2; sx++)
                    px(t, x * 2 + sx, y * 2 + sy, rr, gg, bb, 255);
        }
}

static const char *HEART_ART[8] = {
    ".XX..XX.",
    "XoXXXXXX",
    "XXXXXXXX",
    "XXXXXXXX",
    ".XXXXXX.",
    "..XXXX..",
    "...XX...",
    "........",
};
static const char *BUBBLE_ART[8] = {
    "..XXXX..",
    ".X....X.",
    "X..o...X",
    "X.o....X",
    "X......X",
    "X......X",
    ".X....X.",
    "..XXXX..",
};

static void make_heart_half(int t) {
    icon8(t, HEART_ART, 60, 60, 60);
    // left half red on top
    for (int y = 0; y < 8; y++)
        for (int x = 0; x < 4; x++) {
            char ch = HEART_ART[y][x];
            if (ch == '.') continue;
            int r = 235, g = 40, b = 40;
            if (ch == 'o') { r = 255; g = 130; b = 130; }
            for (int sy = 0; sy < 2; sy++)
                for (int sx = 0; sx < 2; sx++)
                    px(t, x * 2 + sx, y * 2 + sy, r, g, b, 255);
        }
}

static void make_torch(int t) {
    for (int y = 0; y < 16; y++)
        for (int x = 0; x < 16; x++) px(t, x, y, 0, 0, 0, 0);
    for (int y = 6; y < 16; y++)
        for (int x = 7; x <= 8; x++) {
            int v = 150 + (int)(jit(t, x, y, 0) * 14);
            px(t, x, y, v, (int)(v * 0.72f), (int)(v * 0.40f), 255);
        }
    px(t, 7, 4, 255, 220, 80, 255);  px(t, 8, 4, 255, 200, 60, 255);
    px(t, 7, 5, 255, 170, 40, 255);  px(t, 8, 5, 250, 150, 30, 255);
    px(t, 7, 3, 255, 245, 160, 255); px(t, 8, 3, 255, 240, 140, 255);
}

static void make_wool(int t) {
    for (int y = 0; y < 16; y++)
        for (int x = 0; x < 16; x++) {
            float j = jit(t, x, y, 0);
            int v = 234 + (int)(j * 12);
            bool curl = hash3f(x >> 1, y >> 1, t, 0x3001u) > 0.72f;
            if (curl) v -= 22;
            px(t, x, y, v, v, (int)(v * 0.97f), 255);
        }
}

static void make_metal(int t, int r, int g, int b) {
    for (int y = 0; y < 16; y++)
        for (int x = 0; x < 16; x++) {
            float f = 1.0f;
            if (x == 0 || y == 0 || x == 15 || y == 15) f = 0.55f;       // border
            else if (x <= 2 || y <= 2) f = 1.18f;                         // top-left bevel
            else if (x >= 13 || y >= 13) f = 0.80f;                       // bottom-right bevel
            else if ((x + y) % 7 == 0) f = 1.10f;                         // sheen stripes
            f += jit(t, x, y, 0) * 0.03f;
            px(t, x, y, (int)(r * f), (int)(g * f), (int)(b * f), 255);
        }
}

// ---------------- item sprites ----------------

typedef struct { int r, g, b; } Col;

// chars: H bright head, h dark head, S stick, s dark stick, '.' empty
static void sprite16(int t, const char *rows[16], Col H, Col h, Col S, Col s) {
    for (int y = 0; y < 16; y++)
        for (int x = 0; x < 16; x++) {
            char c = rows[y][x];
            Col col;
            switch (c) {
                case 'H': col = H; break;
                case 'h': col = h; break;
                case 'S': col = S; break;
                case 's': col = s; break;
                default: px(t, x, y, 0, 0, 0, 0); continue;
            }
            int jr = (int)(jit(t, x, y, 7) * 8);
            px(t, x, y, col.r + jr, col.g + jr, col.b + jr, 255);
        }
}

static const Col STICK_C = {136, 102, 48}, STICK_D = {100, 72, 30};

static const char *ART_PICK[16] = {
    "....HHHHHHH.....",
    "...HHhhhhhHHH...",
    "..HH.......hHH..",
    ".HH.........hH..",
    ".H...........HH.",
    ".h....SS......H.",
    "......sS......H.",
    ".....SS.......H.",
    "....SSs.......h.",
    "...SSs..........",
    "..SSs...........",
    ".SSs............",
    ".Ss.............",
    ".s..............",
    "................",
    "................",
};
static const char *ART_AXE[16] = {
    ".....HHHH.......",
    "....HhhhHH......",
    "...HHh..hHH.....",
    "...Hh.SS.hH.....",
    "...HhsSs.hh.....",
    "....HSSH........",
    "....SSs.........",
    "...SSs..........",
    "..SSs...........",
    ".SSs............",
    ".Ss.............",
    ".s..............",
    "................",
    "................",
    "................",
    "................",
};
static const char *ART_SHOVEL[16] = {
    ".....HHH........",
    "....HHhHH.......",
    "....HhhhH.......",
    "....HhhhH.......",
    ".....SSs........",
    "....SSs.........",
    "...SSs..........",
    "..SSs...........",
    ".SSs............",
    ".Ss.............",
    ".s..............",
    "................",
    "................",
    "................",
    "................",
    "................",
};
static const char *ART_SWORD[16] = {
    "...........HH...",
    "..........HhH...",
    ".........HhH....",
    "........HhH.....",
    ".......HhH......",
    "......HhH.......",
    ".....HhH........",
    ".S..HhH.........",
    "..SShH..........",
    "...SS...........",
    "..Ss.S..........",
    ".Ss...s.........",
    ".s..............",
    "................",
    "................",
    "................",
};

static const char *ART_STICK[16] = {
    "................",
    "................",
    "...........SS...",
    "..........SSs...",
    ".........SSs....",
    "........SSs.....",
    ".......SSs......",
    "......SSs.......",
    ".....SSs........",
    "....SSs.........",
    "...SSs..........",
    "...Ss...........",
    "................",
    "................",
    "................",
    "................",
};
static const char *ART_LUMP[16] = {
    "................",
    "................",
    "................",
    ".....HHHH.......",
    "....HHHHHH......",
    "...HHHHhhHH.....",
    "...HHHhhhhH.....",
    "..HHHHhhhhHH....",
    "..HHHHHhhhhH....",
    "...HHHHhhhH.....",
    "....HHHhhH......",
    ".....HHHH.......",
    "................",
    "................",
    "................",
    "................",
};
static const char *ART_INGOT[16] = {
    "................",
    "................",
    "................",
    "................",
    "................",
    ".....HHHHHHH....",
    "....HHHHHHHHh...",
    "...HHHHHHHHHh...",
    "..HHHHHHHHHhh...",
    "..hhhhhhhhhhh...",
    "................",
    "................",
    "................",
    "................",
    "................",
    "................",
};
static const char *ART_GEM[16] = {
    "................",
    "................",
    "................",
    "....HHHHHH......",
    "...HHHHHHHH.....",
    "...HhHHHHhH.....",
    "....hHHHHh......",
    ".....hHHh.......",
    "......hh........",
    "................",
    "................",
    "................",
    "................",
    "................",
    "................",
    "................",
};
static const char *ART_PORKCHOP[16] = {
    "................",
    "................",
    "......HHHH......",
    ".....HHHHHH.....",
    "....HHhHHHHH....",
    "....HHHHHHHH....",
    "....HHHHHhHH....",
    ".....HHHHHH.....",
    "......HHHH......",
    ".......SS.......",
    ".......Ss.......",
    ".......sS.......",
    "................",
    "................",
    "................",
    "................",
};
static const char *ART_APPLE[16] = {
    "................",
    "................",
    ".......s........",
    "......s.........",
    "....HHsHH.......",
    "...HHHHHHH......",
    "...HhHHHHH......",
    "...HhHHHHH......",
    "...HHHHHHH......",
    "....HHHHH.......",
    ".....HHH........",
    "................",
    "................",
    "................",
    "................",
    "................",
};

static void make_item_sprites(void) {
    Col wood = {164, 120, 60}, woodd = {118, 84, 40};
    Col stone = {142, 142, 142}, stoned = {100, 100, 100};
    Col iron = {220, 220, 228}, irond = {152, 152, 164};
    Col diam = {110, 232, 222}, diamd = {62, 172, 166};
    Col gold = {250, 222, 70}, goldd = {190, 158, 40};

    const char **tools[4] = {ART_PICK, ART_AXE, ART_SHOVEL, ART_SWORD};
    int base[4] = {SPR_PICK_WOOD, SPR_AXE_WOOD, SPR_SHOVEL_WOOD, SPR_SWORD_WOOD};
    Col mats[4][2] = {{wood, woodd}, {stone, stoned}, {iron, irond}, {diam, diamd}};
    for (int k = 0; k < 4; k++)
        for (int m = 0; m < 4; m++)
            sprite16(base[k] + m, tools[k], mats[m][0], mats[m][1], STICK_C, STICK_D);

    sprite16(SPR_STICK, ART_STICK, wood, woodd, STICK_C, STICK_D);
    sprite16(SPR_COAL, ART_LUMP, (Col){52, 52, 56}, (Col){28, 28, 32}, STICK_C, STICK_D);
    sprite16(SPR_IRON, ART_INGOT, iron, irond, STICK_C, STICK_D);
    sprite16(SPR_GOLD, ART_INGOT, gold, goldd, STICK_C, STICK_D);
    sprite16(SPR_DIAMOND, ART_GEM, diam, diamd, STICK_C, STICK_D);
    sprite16(SPR_PORKCHOP, ART_PORKCHOP, (Col){235, 130, 130}, (Col){200, 90, 90},
             (Col){245, 238, 220}, (Col){215, 205, 185});
    sprite16(SPR_APPLE, ART_APPLE, (Col){218, 48, 40}, (Col){160, 30, 26},
             (Col){90, 140, 50}, (Col){80, 60, 30});

    // arm/skin tile for the first-person hand
    for (int y = 0; y < 16; y++)
        for (int x = 0; x < 16; x++) {
            float j = jit(SPR_ARM, x, y, 0);
            int r = 226 + (int)(j * 8), g = 172 + (int)(j * 7), b = 138 + (int)(j * 6);
            if (y < 3) { r = (int)(r * 0.82f); g = (int)(g * 0.86f); b = (int)(b * 0.9f); }
            px(SPR_ARM, x, y, r, g, b, 255);
        }
}

// ---------------- entity skins ----------------

static void spx(int sx, int sy, int x, int y, int r, int g, int b) {
    uint8_t *p = atlas + ((sy + y) * ATLAS_W + sx + x) * 4;
    p[0] = (uint8_t)(r < 0 ? 0 : r > 255 ? 255 : r);
    p[1] = (uint8_t)(g < 0 ? 0 : g > 255 ? 255 : g);
    p[2] = (uint8_t)(b < 0 ? 0 : b > 255 ? 255 : b);
    p[3] = 255;
}

// absolute atlas pixel
static void apx(int ax, int ay, int r, int g, int b) { spx(ax, ay, 0, 0, r, g, b); }

static void skin_fill(int sx, int sy, int w, int h, int r, int g, int b, int amp, uint32_t salt) {
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            int j = (int)((hash3f(x, y, (int)salt, 0x5C1Au) * 2 - 1) * amp);
            spx(sx, sy, x, y, r + j, g + j, b + j);
        }
}

static void make_skins(void) {
    // -------- pig: head unwrap at (0,0) 8px boxes, body (0,16), legs (0,40)
    skin_fill(SKIN_PIG_X, SKIN_PIG_Y, 64, 64, 238, 150, 144, 12, 1);
    // face on head front (head size 8 -> front at (8,8))
    int fx = SKIN_PIG_X + 8, fy = SKIN_PIG_Y + 8;
    apx(fx + 1, fy + 2, 250, 250, 250); apx(fx + 1, fy + 3, 30, 30, 60);
    apx(fx + 6, fy + 2, 250, 250, 250); apx(fx + 6, fy + 3, 30, 30, 60);
    for (int y = 4; y <= 6; y++)
        for (int x = 2; x <= 5; x++) apx(fx + x, fy + y, 248, 178, 170);
    apx(fx + 3, fy + 5, 180, 90, 90); apx(fx + 4, fy + 5, 180, 90, 90);

    // -------- sheep: wool body, skin face
    skin_fill(SKIN_SHEEP_X, SKIN_SHEEP_Y, 64, 64, 235, 235, 230, 14, 2);
    fx = SKIN_SHEEP_X + 8; fy = SKIN_SHEEP_Y + 8;   // head front (8px head)
    for (int y = 0; y < 8; y++)
        for (int x = 0; x < 8; x++) apx(fx + x, fy + y, 222, 190, 160);
    apx(fx + 1, fy + 3, 250, 250, 250); apx(fx + 1, fy + 4, 20, 20, 40);
    apx(fx + 6, fy + 3, 250, 250, 250); apx(fx + 6, fy + 4, 20, 20, 40);
    apx(fx + 3, fy + 6, 200, 150, 140); apx(fx + 4, fy + 6, 200, 150, 140);

    // -------- zombie: green skin head/arms, teal shirt body, dark pants legs
    skin_fill(SKIN_ZOMBIE_X, SKIN_ZOMBIE_Y, 64, 16, 96, 146, 84, 10, 3);    // head strip
    skin_fill(SKIN_ZOMBIE_X, SKIN_ZOMBIE_Y + 16, 24, 16, 62, 124, 138, 8, 4);  // body
    skin_fill(SKIN_ZOMBIE_X + 24, SKIN_ZOMBIE_Y + 16, 16, 16, 96, 146, 84, 10, 5); // arms
    skin_fill(SKIN_ZOMBIE_X + 40, SKIN_ZOMBIE_Y + 16, 16, 16, 52, 58, 92, 8, 6);   // legs
    fx = SKIN_ZOMBIE_X + 8; fy = SKIN_ZOMBIE_Y + 8;
    apx(fx + 1, fy + 2, 20, 26, 20); apx(fx + 2, fy + 2, 20, 26, 20);
    apx(fx + 5, fy + 2, 20, 26, 20); apx(fx + 6, fy + 2, 20, 26, 20);
    for (int x = 2; x <= 5; x++) apx(fx + x, fy + 5, 30, 40, 30);

    // -------- creeper: camo head + body + legs
    for (int y = 0; y < 48; y++)
        for (int x = 0; x < 64; x++) {
            uint32_t h = hash3u(x >> 1, y >> 1, 7, 0xC4EEu);
            static const int cam[4][3] = {{84, 162, 72}, {114, 192, 92}, {62, 124, 56}, {142, 212, 122}};
            const int *c = cam[h & 3];
            spx(SKIN_CREEPER_X, SKIN_CREEPER_Y, x, y, c[0], c[1], c[2]);
        }
    fx = SKIN_CREEPER_X + 8; fy = SKIN_CREEPER_Y + 8;   // the face
    for (int y = 1; y <= 3; y++) {
        apx(fx + 1, fy + y, 12, 16, 12); apx(fx + 2, fy + y, 12, 16, 12);
        apx(fx + 5, fy + y, 12, 16, 12); apx(fx + 6, fy + y, 12, 16, 12);
    }
    for (int y = 4; y <= 7; y++) { apx(fx + 3, fy + y, 12, 16, 12); apx(fx + 4, fy + y, 12, 16, 12); }
    for (int y = 5; y <= 7; y++) { apx(fx + 2, fy + y, 12, 16, 12); apx(fx + 5, fy + y, 12, 16, 12); }
}

// ---------------- font (5x7 in a 6x8 cell), chars 32..95; lowercase mapped up ----------------

static const uint8_t FONT[64][8] = {
    [0]  = {0, 0, 0, 0, 0, 0, 0, 0},                                  // space
    [1]  = {0x04, 0x04, 0x04, 0x04, 0x04, 0x00, 0x04, 0},             // !
    [2]  = {0x0A, 0x0A, 0x0A, 0x00, 0x00, 0x00, 0x00, 0},             // "
    [3]  = {0x0A, 0x0A, 0x1F, 0x0A, 0x1F, 0x0A, 0x0A, 0},             // #
    [4]  = {0x04, 0x0F, 0x14, 0x0E, 0x05, 0x1E, 0x04, 0},             // $
    [5]  = {0x18, 0x19, 0x02, 0x04, 0x08, 0x13, 0x03, 0},             // %
    [6]  = {0x0C, 0x12, 0x14, 0x08, 0x15, 0x12, 0x0D, 0},             // &
    [7]  = {0x04, 0x04, 0x00, 0x00, 0x00, 0x00, 0x00, 0},             // '
    [8]  = {0x02, 0x04, 0x08, 0x08, 0x08, 0x04, 0x02, 0},             // (
    [9]  = {0x08, 0x04, 0x02, 0x02, 0x02, 0x04, 0x08, 0},             // )
    [10] = {0x00, 0x04, 0x15, 0x0E, 0x15, 0x04, 0x00, 0},             // *
    [11] = {0x00, 0x04, 0x04, 0x1F, 0x04, 0x04, 0x00, 0},             // +
    [12] = {0x00, 0x00, 0x00, 0x00, 0x00, 0x0C, 0x04, 0x08},          // ,
    [13] = {0x00, 0x00, 0x00, 0x1F, 0x00, 0x00, 0x00, 0},             // -
    [14] = {0x00, 0x00, 0x00, 0x00, 0x00, 0x0C, 0x0C, 0},             // .
    [15] = {0x01, 0x01, 0x02, 0x04, 0x08, 0x10, 0x10, 0},             // /
    [16] = {0x0E, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0E, 0},             // 0
    [17] = {0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E, 0},             // 1
    [18] = {0x0E, 0x11, 0x01, 0x02, 0x04, 0x08, 0x1F, 0},             // 2
    [19] = {0x1F, 0x02, 0x04, 0x02, 0x01, 0x11, 0x0E, 0},             // 3
    [20] = {0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02, 0},             // 4
    [21] = {0x1F, 0x10, 0x1E, 0x01, 0x01, 0x11, 0x0E, 0},             // 5
    [22] = {0x06, 0x08, 0x10, 0x1E, 0x11, 0x11, 0x0E, 0},             // 6
    [23] = {0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08, 0},             // 7
    [24] = {0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E, 0},             // 8
    [25] = {0x0E, 0x11, 0x11, 0x0F, 0x01, 0x02, 0x0C, 0},             // 9
    [26] = {0x00, 0x0C, 0x0C, 0x00, 0x0C, 0x0C, 0x00, 0},             // :
    [27] = {0x00, 0x0C, 0x0C, 0x00, 0x0C, 0x04, 0x08, 0},             // ;
    [28] = {0x02, 0x04, 0x08, 0x10, 0x08, 0x04, 0x02, 0},             // <
    [29] = {0x00, 0x00, 0x1F, 0x00, 0x1F, 0x00, 0x00, 0},             // =
    [30] = {0x08, 0x04, 0x02, 0x01, 0x02, 0x04, 0x08, 0},             // >
    [31] = {0x0E, 0x11, 0x01, 0x02, 0x04, 0x00, 0x04, 0},             // ?
    [32] = {0x0E, 0x11, 0x01, 0x0D, 0x15, 0x15, 0x0E, 0},             // @
    [33] = {0x0E, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11, 0},             // A
    [34] = {0x1E, 0x11, 0x11, 0x1E, 0x11, 0x11, 0x1E, 0},             // B
    [35] = {0x0E, 0x11, 0x10, 0x10, 0x10, 0x11, 0x0E, 0},             // C
    [36] = {0x1E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x1E, 0},             // D
    [37] = {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x1F, 0},             // E
    [38] = {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x10, 0},             // F
    [39] = {0x0E, 0x11, 0x10, 0x17, 0x11, 0x11, 0x0F, 0},             // G
    [40] = {0x11, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11, 0},             // H
    [41] = {0x0E, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0E, 0},             // I
    [42] = {0x07, 0x02, 0x02, 0x02, 0x02, 0x12, 0x0C, 0},             // J
    [43] = {0x11, 0x12, 0x14, 0x18, 0x14, 0x12, 0x11, 0},             // K
    [44] = {0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1F, 0},             // L
    [45] = {0x11, 0x1B, 0x15, 0x15, 0x11, 0x11, 0x11, 0},             // M
    [46] = {0x11, 0x19, 0x15, 0x13, 0x11, 0x11, 0x11, 0},             // N
    [47] = {0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E, 0},             // O
    [48] = {0x1E, 0x11, 0x11, 0x1E, 0x10, 0x10, 0x10, 0},             // P
    [49] = {0x0E, 0x11, 0x11, 0x11, 0x15, 0x12, 0x0D, 0},             // Q
    [50] = {0x1E, 0x11, 0x11, 0x1E, 0x14, 0x12, 0x11, 0},             // R
    [51] = {0x0F, 0x10, 0x10, 0x0E, 0x01, 0x01, 0x1E, 0},             // S
    [52] = {0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0},             // T
    [53] = {0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E, 0},             // U
    [54] = {0x11, 0x11, 0x11, 0x11, 0x11, 0x0A, 0x04, 0},             // V
    [55] = {0x11, 0x11, 0x11, 0x15, 0x15, 0x15, 0x0A, 0},             // W
    [56] = {0x11, 0x11, 0x0A, 0x04, 0x0A, 0x11, 0x11, 0},             // X
    [57] = {0x11, 0x11, 0x0A, 0x04, 0x04, 0x04, 0x04, 0},             // Y
    [58] = {0x1F, 0x01, 0x02, 0x04, 0x08, 0x10, 0x1F, 0},             // Z
    [59] = {0x0E, 0x08, 0x08, 0x08, 0x08, 0x08, 0x0E, 0},             // [
    [60] = {0x10, 0x10, 0x08, 0x04, 0x02, 0x01, 0x01, 0},             // backslash
    [61] = {0x0E, 0x02, 0x02, 0x02, 0x02, 0x02, 0x0E, 0},             // ]
    [62] = {0x04, 0x0A, 0x11, 0x00, 0x00, 0x00, 0x00, 0},             // ^
    [63] = {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x1F, 0},             // _
};

static void bake_font(void) {
    for (int i = 0; i < 64; i++) {
        int gx = (i % FONT_COLS) * FONT_GW;
        int gy = FONT_ATLAS_Y + (i / FONT_COLS) * FONT_GH;
        for (int y = 0; y < 8; y++)
            for (int x = 0; x < 5; x++) {
                bool on = (FONT[i][y] >> (4 - x)) & 1;
                uint8_t *p = atlas + ((gy + y) * ATLAS_W + gx + x) * 4;
                p[0] = p[1] = p[2] = 255;
                p[3] = on ? 255 : 0;
            }
    }
}

const uint8_t *atlas_build(void) {
    if (atlas_ready) return atlas;
    memset(atlas, 0, sizeof atlas);
    make_grass_top(T_GRASS_TOP);
    make_grass_side(T_GRASS_SIDE);
    make_dirt(T_DIRT);
    make_stone(T_STONE);
    make_cobble(T_COBBLE);
    make_bedrock(T_BEDROCK);
    make_sand(T_SAND);
    make_gravel(T_GRAVEL);
    make_log_side(T_LOG_SIDE);
    make_log_top(T_LOG_TOP);
    make_leaves(T_LEAVES);
    make_planks(T_PLANKS);
    make_water(T_WATER);
    make_glass(T_GLASS);
    make_brick(T_BRICK);
    make_stonebrick(T_STONEBRICK);
    make_ore(T_COAL, 38, 38, 42);
    make_ore(T_IRON, 222, 170, 135);
    make_ore(T_GOLD, 250, 234, 80);
    make_ore(T_DIAMOND, 98, 233, 222);
    make_snow_top(T_SNOW_TOP);
    make_snow_side(T_SNOW_SIDE);
    make_glowstone(T_GLOWSTONE);
    make_crack(T_CRACK0, 0);
    make_crack(T_CRACK1, 1);
    make_crack(T_CRACK2, 2);
    make_crack(T_CRACK3, 3);
    make_white(T_WHITE);
    icon8(T_HEART, HEART_ART, 235, 40, 40);
    make_heart_half(T_HEART_HALF);
    icon8(T_HEART_EMPTY, HEART_ART, 58, 58, 58);
    icon8(T_BUBBLE, BUBBLE_ART, 120, 190, 250);
    make_torch(T_TORCH);
    make_wool(T_WOOL);
    make_metal(T_IRON_BLOCK, 222, 222, 228);
    make_metal(T_GOLD_BLOCK, 246, 208, 61);
    make_metal(T_DIAMOND_BLOCK, 102, 226, 215);
    make_item_sprites();
    make_skins();
    bake_font();
    atlas_ready = true;
    return atlas;
}

bool atlas_px_opaque(int tile, int x, int y) {
    atlas_build();
    int ax = (tile % ATLAS_TILES_PER_ROW) * ATLAS_TILE + x;
    int ay = (tile / ATLAS_TILES_PER_ROW) * ATLAS_TILE + y;
    return atlas[(ay * ATLAS_W + ax) * 4 + 3] > 128;
}

// ---------------- cloud map (tiling value-noise blobs) ----------------

static uint8_t cloud[CLOUD_W * CLOUD_W * 4];
static bool cloud_ready = false;

static float pvnoise(float x, float y, int period, uint32_t seed) {
    int x0 = (int)floorf(x), y0 = (int)floorf(y);
    float fx = x - x0, fy = y - y0;
    float u = fx * fx * (3 - 2 * fx), v = fy * fy * (3 - 2 * fy);
    #define PW(ix, iy) hash2f(((ix) % period + period) % period, ((iy) % period + period) % period, seed)
    float a = PW(x0, y0), b = PW(x0 + 1, y0), c = PW(x0, y0 + 1), d = PW(x0 + 1, y0 + 1);
    #undef PW
    return lerpf(lerpf(a, b, u), lerpf(c, d, u), v);
}

const uint8_t *cloudtex_build(void) {
    if (cloud_ready) return cloud;
    for (int y = 0; y < CLOUD_W; y++)
        for (int x = 0; x < CLOUD_W; x++) {
            float n = 0;
            n += pvnoise(x * (16.0f / CLOUD_W), y * (16.0f / CLOUD_W), 16, 0xC10Du) * 0.6f;
            n += pvnoise(x * (32.0f / CLOUD_W), y * (32.0f / CLOUD_W), 32, 0xC20Du) * 0.3f;
            n += pvnoise(x * (64.0f / CLOUD_W), y * (64.0f / CLOUD_W), 64, 0xC30Du) * 0.1f;
            uint8_t *p = cloud + (y * CLOUD_W + x) * 4;
            p[0] = p[1] = p[2] = 255;
            p[3] = n > 0.63f ? 235 : 0;
        }
    cloud_ready = true;
    return cloud;
}

// ---------------- uv helpers ----------------

void atlas_tile_uv(int tile, float *u0, float *v0, float *u1, float *v1) {
    float ts = (float)ATLAS_TILE / ATLAS_W;
    float e = 0.0012f;   // bleed guard
    *u0 = (float)(tile % ATLAS_TILES_PER_ROW) * ts + e;
    *v0 = (float)(tile / ATLAS_TILES_PER_ROW) * ts + e;
    *u1 = *u0 + ts - 2 * e;
    *v1 = *v0 + ts - 2 * e;
}

void atlas_glyph_uv(int ch, float *u0, float *v0, float *u1, float *v1) {
    if (ch >= 'a' && ch <= 'z') ch -= 32;
    if (ch < 32 || ch > 95) ch = '?';
    int i = ch - 32;
    float gx = (float)((i % FONT_COLS) * FONT_GW);
    float gy = (float)(FONT_ATLAS_Y + (i / FONT_COLS) * FONT_GH);
    *u0 = gx / ATLAS_W;
    *v0 = gy / ATLAS_H;
    *u1 = (gx + FONT_GW) / ATLAS_W;
    *v1 = (gy + FONT_GH) / ATLAS_H;
}
