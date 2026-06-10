#pragma once
#include "world.h"

// ids: 0 = empty, 1..B_COUNT-1 = blocks, 256+ = items
enum {
    I_FIRST = 256,
    I_STICK = I_FIRST, I_COAL, I_IRON, I_GOLD, I_DIAMOND,
    I_PORKCHOP, I_APPLE,
    I_PICK_WOOD, I_PICK_STONE, I_PICK_IRON, I_PICK_DIAMOND,
    I_AXE_WOOD, I_AXE_STONE, I_AXE_IRON, I_AXE_DIAMOND,
    I_SHOVEL_WOOD, I_SHOVEL_STONE, I_SHOVEL_IRON, I_SHOVEL_DIAMOND,
    I_SWORD_WOOD, I_SWORD_STONE, I_SWORD_IRON, I_SWORD_DIAMOND,
    I_END
};
#define N_ITEMS (I_END - I_FIRST)
#define IS_BLOCK_ID(id) ((id) > 0 && (id) < B_COUNT)
#define IS_ITEM_ID(id) ((id) >= I_FIRST && (id) < I_END)

enum { TOOL_NONE = 0, TOOL_PICK, TOOL_AXE, TOOL_SHOVEL, TOOL_SWORD };

typedef struct {
    const char *name;
    int sprite;        // atlas tile for the item sprite
    int max_stack;
    uint8_t tool;      // TOOL_*
    uint8_t tier;      // 0 wood .. 3 diamond
    float dmg;         // melee damage (hand = 1)
    float speed;       // mining speed multiplier on matching material
    int food;          // HP restored when eaten
    int durability;    // uses; 0 = not a tool
} ItemInfo;

const ItemInfo *item_info(uint16_t id);   // NULL for blocks/invalid
const char *id_name(uint16_t id);         // any id -> display name
int id_icon_sprite(uint16_t id);          // -1 if the id is a block (draw block icon)

// which TOOL_* class speeds up the given block, and required pick tier for drops
float mine_multiplier(uint16_t held_id, uint8_t block);
bool mine_drops(uint16_t held_id, uint8_t block);

// crafting
typedef struct { uint16_t id; int n; } Ing;
typedef struct {
    uint16_t out;
    int out_n;
    Ing in[3];         // up to 3 ingredient kinds, id 0 terminates
} Recipe;
extern const Recipe RECIPES[];
extern const int N_RECIPES;
