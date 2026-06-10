#include "items.h"
#include "textures.h"
#include <stddef.h>

#define TOOL(nm, spr, kind, tr, dm, sp, dur) \
    {nm, spr, 1, kind, tr, dm, sp, 0, dur}

static const ItemInfo ITEMS[N_ITEMS] = {
    [I_STICK - I_FIRST]    = {"Stick",       SPR_STICK,    64, TOOL_NONE, 0, 1, 1, 0, 0},
    [I_COAL - I_FIRST]     = {"Coal",        SPR_COAL,     64, TOOL_NONE, 0, 1, 1, 0, 0},
    [I_IRON - I_FIRST]     = {"Iron Ingot",  SPR_IRON,     64, TOOL_NONE, 0, 1, 1, 0, 0},
    [I_GOLD - I_FIRST]     = {"Gold Ingot",  SPR_GOLD,     64, TOOL_NONE, 0, 1, 1, 0, 0},
    [I_DIAMOND - I_FIRST]  = {"Diamond",     SPR_DIAMOND,  64, TOOL_NONE, 0, 1, 1, 0, 0},
    [I_PORKCHOP - I_FIRST] = {"Porkchop",    SPR_PORKCHOP, 64, TOOL_NONE, 0, 1, 1, 6, 0},
    [I_APPLE - I_FIRST]    = {"Apple",       SPR_APPLE,    64, TOOL_NONE, 0, 1, 1, 4, 0},

    [I_PICK_WOOD - I_FIRST]    = TOOL("Wooden Pickaxe",  SPR_PICK_WOOD,    TOOL_PICK, 0, 2, 2.0f, 60),
    [I_PICK_STONE - I_FIRST]   = TOOL("Stone Pickaxe",   SPR_PICK_STONE,   TOOL_PICK, 1, 3, 4.0f, 132),
    [I_PICK_IRON - I_FIRST]    = TOOL("Iron Pickaxe",    SPR_PICK_IRON,    TOOL_PICK, 2, 4, 6.0f, 251),
    [I_PICK_DIAMOND - I_FIRST] = TOOL("Diamond Pickaxe", SPR_PICK_DIAMOND, TOOL_PICK, 3, 5, 8.0f, 600),

    [I_AXE_WOOD - I_FIRST]    = TOOL("Wooden Axe",  SPR_AXE_WOOD,    TOOL_AXE, 0, 3, 2.0f, 60),
    [I_AXE_STONE - I_FIRST]   = TOOL("Stone Axe",   SPR_AXE_STONE,   TOOL_AXE, 1, 4, 4.0f, 132),
    [I_AXE_IRON - I_FIRST]    = TOOL("Iron Axe",    SPR_AXE_IRON,    TOOL_AXE, 2, 5, 6.0f, 251),
    [I_AXE_DIAMOND - I_FIRST] = TOOL("Diamond Axe", SPR_AXE_DIAMOND, TOOL_AXE, 3, 6, 8.0f, 600),

    [I_SHOVEL_WOOD - I_FIRST]    = TOOL("Wooden Shovel",  SPR_SHOVEL_WOOD,    TOOL_SHOVEL, 0, 2, 2.0f, 60),
    [I_SHOVEL_STONE - I_FIRST]   = TOOL("Stone Shovel",   SPR_SHOVEL_STONE,   TOOL_SHOVEL, 1, 3, 4.0f, 132),
    [I_SHOVEL_IRON - I_FIRST]    = TOOL("Iron Shovel",    SPR_SHOVEL_IRON,    TOOL_SHOVEL, 2, 4, 6.0f, 251),
    [I_SHOVEL_DIAMOND - I_FIRST] = TOOL("Diamond Shovel", SPR_SHOVEL_DIAMOND, TOOL_SHOVEL, 3, 5, 8.0f, 600),

    [I_SWORD_WOOD - I_FIRST]    = TOOL("Wooden Sword",  SPR_SWORD_WOOD,    TOOL_SWORD, 0, 4, 1.5f, 60),
    [I_SWORD_STONE - I_FIRST]   = TOOL("Stone Sword",   SPR_SWORD_STONE,   TOOL_SWORD, 1, 5, 1.5f, 132),
    [I_SWORD_IRON - I_FIRST]    = TOOL("Iron Sword",    SPR_SWORD_IRON,    TOOL_SWORD, 2, 6, 1.5f, 251),
    [I_SWORD_DIAMOND - I_FIRST] = TOOL("Diamond Sword", SPR_SWORD_DIAMOND, TOOL_SWORD, 3, 7, 1.5f, 600),
};

const ItemInfo *item_info(uint16_t id) {
    if (!IS_ITEM_ID(id)) return NULL;
    return &ITEMS[id - I_FIRST];
}

const char *id_name(uint16_t id) {
    if (IS_BLOCK_ID(id)) return BLOCKS[id].name;
    const ItemInfo *it = item_info(id);
    return it ? it->name : "?";
}

int id_icon_sprite(uint16_t id) {
    const ItemInfo *it = item_info(id);
    return it ? it->sprite : -1;
}

static uint8_t tool_for_mat(uint8_t mat) {
    switch (mat) {
        case MAT_PICK: return TOOL_PICK;
        case MAT_AXE: return TOOL_AXE;
        case MAT_SHOVEL: return TOOL_SHOVEL;
        default: return TOOL_NONE;
    }
}

float mine_multiplier(uint16_t held_id, uint8_t block) {
    const ItemInfo *it = item_info(held_id);
    if (!it || it->tool == TOOL_NONE) return 1.0f;
    uint8_t want = tool_for_mat(BLOCKS[block].mat);
    if (want != TOOL_NONE && it->tool == want) return it->speed;
    if (it->tool == TOOL_SWORD && block == B_LEAVES) return 3.0f;
    return 1.0f;
}

bool mine_drops(uint16_t held_id, uint8_t block) {
    const BlockInfo *bi = &BLOCKS[block];
    if (bi->mat != MAT_PICK) return true;          // only stone-class gates drops
    const ItemInfo *it = item_info(held_id);
    if (!it || it->tool != TOOL_PICK) return false;
    return it->tier >= bi->tier;
}

#define R1(out, n, a, an)             {out, n, {{a, an}, {0, 0}, {0, 0}}}
#define R2(out, n, a, an, b, bn)      {out, n, {{a, an}, {b, bn}, {0, 0}}}

const Recipe RECIPES[] = {
    R1(B_PLANKS, 4, B_LOG, 1),
    R1(I_STICK, 4, B_PLANKS, 2),
    R2(B_TORCH, 4, I_STICK, 1, I_COAL, 1),
    R2(I_PICK_WOOD, 1, B_PLANKS, 3, I_STICK, 2),
    R2(I_AXE_WOOD, 1, B_PLANKS, 3, I_STICK, 2),
    R2(I_SHOVEL_WOOD, 1, B_PLANKS, 1, I_STICK, 2),
    R2(I_SWORD_WOOD, 1, B_PLANKS, 2, I_STICK, 1),
    R2(I_PICK_STONE, 1, B_COBBLE, 3, I_STICK, 2),
    R2(I_AXE_STONE, 1, B_COBBLE, 3, I_STICK, 2),
    R2(I_SHOVEL_STONE, 1, B_COBBLE, 1, I_STICK, 2),
    R2(I_SWORD_STONE, 1, B_COBBLE, 2, I_STICK, 1),
    R2(I_PICK_IRON, 1, I_IRON, 3, I_STICK, 2),
    R2(I_AXE_IRON, 1, I_IRON, 3, I_STICK, 2),
    R2(I_SHOVEL_IRON, 1, I_IRON, 1, I_STICK, 2),
    R2(I_SWORD_IRON, 1, I_IRON, 2, I_STICK, 1),
    R2(I_PICK_DIAMOND, 1, I_DIAMOND, 3, I_STICK, 2),
    R2(I_AXE_DIAMOND, 1, I_DIAMOND, 3, I_STICK, 2),
    R2(I_SHOVEL_DIAMOND, 1, I_DIAMOND, 1, I_STICK, 2),
    R2(I_SWORD_DIAMOND, 1, I_DIAMOND, 2, I_STICK, 1),
    R1(B_STONEBRICK, 4, B_COBBLE, 4),
    R2(B_BRICK, 4, B_COBBLE, 2, B_GRAVEL, 2),
    R2(B_GLASS, 4, B_SAND, 4, I_COAL, 1),
    R2(B_GLOWSTONE, 1, B_GLASS, 1, I_GOLD, 2),
    R1(B_IRON_BLOCK, 1, I_IRON, 9),
    R1(B_GOLD_BLOCK, 1, I_GOLD, 9),
    R1(B_DIAMOND_BLOCK, 1, I_DIAMOND, 9),
};
const int N_RECIPES = (int)(sizeof RECIPES / sizeof RECIPES[0]);
