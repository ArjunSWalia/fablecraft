#pragma once
#include "world.h"
#include "mathx.h"

enum { MODE_CREATIVE = 0, MODE_SURVIVAL = 1 };

typedef struct {
    uint16_t type;    // block or item id, 0 = empty
    int16_t count;    // -1 = infinite (creative)
    uint16_t dur;     // remaining durability (tools)
} Slot;

#define INV_SIZE 36   // slots 0..8 are the hotbar

#define P_W 0.30f     // half width
#define P_H 1.80f
#define P_EYE 1.62f

typedef struct {
    double x, y, z;   // feet
    float vx, vy, vz;
    float yaw, pitch; // radians
    bool on_ground, flying, in_water, head_in_water, sprinting, sneaking;
    bool was_airborne;
    float fall_start;
    float health;     // 0..20 half-hearts
    float air;        // 0..10 seconds of breath
    float hurt_t, since_damage, regen_t, drown_t, void_t;
    Slot inv[INV_SIZE];
    int sel;
    double spawn_x, spawn_y, spawn_z;
    // mining state
    int mx, my, mz;
    bool mining;
    float mine_t;
    float break_cd, place_cd;
} Player;

typedef struct {
    float mx, mz;     // strafe (-1..1), forward (-1..1)
    bool jump, up, down;
} MoveIn;

void player_init(Player *p, int mode);
// integrates physics with collision; returns fall distance on landing (0 if none)
float player_step(Player *p, World *w, const MoveIn *in, float dt);
V3 player_eye(const Player *p);
bool player_box_collides(World *w, double x, double y, double z);
bool player_intersects_block(const Player *p, int bx, int by, int bz);

// inventory
bool player_inv_add(Player *p, uint16_t type, int n);   // false if it didn't all fit
bool player_inv_consume(Player *p, int slot);           // false if empty
int  player_inv_count(const Player *p, uint16_t type);
void player_inv_take(Player *p, uint16_t type, int n);  // remove n of type (for crafting)
