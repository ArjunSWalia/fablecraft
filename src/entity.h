#pragma once
#include "world.h"
#include "mathx.h"

enum { E_PIG, E_SHEEP, E_ZOMBIE, E_CREEPER, E_DROP, E_KIND_COUNT };

typedef struct {
    bool active;
    uint8_t kind;
    double x, y, z;          // feet center
    float vx, vy, vz;
    float yaw;               // body facing
    float head_yaw, head_pitch;
    float hp;
    float hurt_t;
    float age;
    float anim_walk;         // leg swing phase
    float ai_t;              // time until next wander decision
    float wander_yaw;
    bool moving;
    bool on_ground, in_water;
    float fuse;              // creeper
    float burn_acc;          // zombie daylight burn
    float attack_cd;
    float sound_cd;
    float flee_t;
    uint16_t item;           // E_DROP payload
    int16_t item_n;
} Entity;

typedef struct {
    const char *name;
    float half_w, height;
    float max_hp;
    float speed;
    bool hostile;
} EntityKindInfo;
extern const EntityKindInfo EKINDS[E_KIND_COUNT];

// per-tick context; entity_tick reads world/player and reports events back
typedef struct {
    World *w;
    double px, py, pz;       // player feet
    bool player_alive;
    bool creative;
    float daylight;          // 0..1
    // outputs accumulated by ticks:
    float player_damage;
    float knock_x, knock_z;
    bool exploded;
    float ex, ey, ez, explode_radius;
} EntCtx;

void entity_init(Entity *e, uint8_t kind, double x, double y, double z);
void entity_tick(Entity *e, EntCtx *ctx, float dt);

// world-space vertices in the world-shader layout; returns float count written
#define ENT_MAX_FLOATS 4096
int entity_build_mesh(const Entity *e, World *w, float *out);

// ray vs entity box; returns hit distance or -1
float entity_ray(const Entity *e, V3 ro, V3 rd, float max_t);

// physics shared with drops: returns true if landed this step
void entity_move(Entity *e, World *w, float dt);
