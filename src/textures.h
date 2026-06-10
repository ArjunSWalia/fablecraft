#pragma once
#include <stdbool.h>
#include <stdint.h>

// atlas tile ids (16x16 px tiles in a 256x256 atlas, 16 tiles per row)
enum {
    T_GRASS_TOP = 0, T_GRASS_SIDE, T_DIRT, T_STONE, T_COBBLE, T_BEDROCK, T_SAND, T_GRAVEL,
    T_LOG_SIDE, T_LOG_TOP, T_LEAVES, T_PLANKS, T_WATER, T_GLASS, T_BRICK, T_STONEBRICK,
    T_COAL, T_IRON, T_GOLD, T_DIAMOND, T_SNOW_TOP, T_SNOW_SIDE, T_GLOWSTONE,
    T_CRACK0, T_CRACK1, T_CRACK2, T_CRACK3,
    T_WHITE, T_HEART, T_HEART_HALF, T_HEART_EMPTY, T_BUBBLE,
    T_TORCH, T_WOOL, T_IRON_BLOCK, T_GOLD_BLOCK, T_DIAMOND_BLOCK,
    // item sprites
    SPR_STICK, SPR_COAL, SPR_IRON, SPR_GOLD, SPR_DIAMOND, SPR_PORKCHOP, SPR_APPLE,
    SPR_PICK_WOOD, SPR_PICK_STONE, SPR_PICK_IRON, SPR_PICK_DIAMOND,
    SPR_AXE_WOOD, SPR_AXE_STONE, SPR_AXE_IRON, SPR_AXE_DIAMOND,
    SPR_SHOVEL_WOOD, SPR_SHOVEL_STONE, SPR_SHOVEL_IRON, SPR_SHOVEL_DIAMOND,
    SPR_SWORD_WOOD, SPR_SWORD_STONE, SPR_SWORD_IRON, SPR_SWORD_DIAMOND,
    SPR_ARM,
    T_COUNT
};

// entity skins live in the strip below the font (y >= 160); pixel rects
#define SKIN_PIG_X 0
#define SKIN_PIG_Y 160
#define SKIN_SHEEP_X 64
#define SKIN_SHEEP_Y 160
#define SKIN_ZOMBIE_X 128
#define SKIN_ZOMBIE_Y 160
#define SKIN_CREEPER_X 192
#define SKIN_CREEPER_Y 160

// alpha test access for sprite extrusion meshes
bool atlas_px_opaque(int tile, int x, int y);

#define ATLAS_W 256
#define ATLAS_H 256
#define ATLAS_TILE 16
#define ATLAS_TILES_PER_ROW (ATLAS_W / ATLAS_TILE)

// font: 6x8 px glyphs for ASCII 32..127 packed into the atlas below the tiles
#define FONT_GW 6
#define FONT_GH 8
#define FONT_ATLAS_Y 128
#define FONT_COLS 32

// returns a static 256x256 RGBA buffer with all tiles + font baked in
const uint8_t *atlas_build(void);

// 128x128 grayscale-as-alpha cloud map (RGBA, white with varying alpha)
#define CLOUD_W 128
const uint8_t *cloudtex_build(void);

// uv rect of a tile (with a small inset against bleeding)
void atlas_tile_uv(int tile, float *u0, float *v0, float *u1, float *v1);
// uv rect of a font glyph (no inset)
void atlas_glyph_uv(int ch, float *u0, float *v0, float *u1, float *v1);
