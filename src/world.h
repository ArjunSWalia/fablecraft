#pragma once
#include <stdbool.h>
#include <stdint.h>

#define CHUNK_X 16
#define CHUNK_Y 128
#define CHUNK_Z 16
#define CHUNK_VOL (CHUNK_X * CHUNK_Y * CHUNK_Z)
#define SEA_LEVEL 54
#define CIDX(x, y, z) (((y) << 8) | ((z) << 4) | (x))

enum {
    B_AIR = 0,
    B_GRASS, B_DIRT, B_STONE, B_COBBLE, B_BEDROCK, B_SAND, B_GRAVEL,
    B_LOG, B_LEAVES, B_PLANKS, B_WATER, B_GLASS, B_BRICK, B_STONEBRICK,
    B_COAL_ORE, B_IRON_ORE, B_GOLD_ORE, B_DIAMOND_ORE, B_SNOWGRASS, B_GLOWSTONE,
    B_TORCH, B_WOOL, B_IRON_BLOCK, B_GOLD_BLOCK, B_DIAMOND_BLOCK,
    B_COUNT
};

enum { SHAPE_CUBE = 0, SHAPE_TORCH };           // mesher geometry
enum { MAT_NONE = 0, MAT_PICK, MAT_AXE, MAT_SHOVEL };   // preferred tool class

typedef struct {
    const char *name;
    uint8_t tile_top, tile_side, tile_bottom;
    bool solid;        // collides
    bool opaque;       // hides neighbor faces completely
    uint8_t opacity;   // light attenuation 0..15
    uint8_t emit;      // light emission 0..15
    bool liquid;
    bool cutout;       // alpha-tested texture (leaves, glass)
    float break_time;  // seconds by hand; < 0 = unbreakable
    uint16_t drops;    // block or item id received when mined
    uint8_t shape;     // SHAPE_*
    uint8_t mat;       // MAT_*: tool class that speeds up mining
    uint8_t tier;      // minimum pick tier to get the drop (0 = any/hand)
} BlockInfo;

extern const BlockInfo BLOCKS[B_COUNT];

typedef struct Chunk {
    int cx, cz;
    uint8_t blocks[CHUNK_VOL];
    uint8_t light[CHUNK_VOL];     // low nibble = sky, high nibble = block light
    bool modified;                // differs from worldgen -> must be persisted
    bool mesh_dirty;
    bool light_dirty;
    bool lit;                     // lighting computed at least once
    bool fresh;                   // newly generated this session (mob spawn roll pending)
    // GL mesh handles, managed by the renderer
    uint32_t vao_o, vbo_o; int verts_o;
    uint32_t vao_t, vbo_t; int verts_t;
    struct Chunk *next;
} Chunk;

#define WORLD_BUCKETS 1024

typedef struct World {
    uint64_t seed;
    Chunk *buckets[WORLD_BUCKETS];
    int chunk_count;
    char save_dir[512];           // "" = no persistence
    void (*unload_cb)(Chunk *);   // renderer frees GL meshes before a chunk is freed
} World;

static inline uint8_t light_sky(uint8_t l) { return l & 0x0F; }
static inline uint8_t light_blk(uint8_t l) { return l >> 4; }

void world_init(World *w, uint64_t seed, const char *save_dir);
void world_destroy(World *w);
Chunk *world_chunk(World *w, int cx, int cz);              // NULL if not loaded
Chunk *world_ensure_chunk(World *w, int cx, int cz);       // load from disk or generate, then light
uint8_t world_block(World *w, int wx, int wy, int wz);     // B_AIR above world, B_BEDROCK below
void world_set_block(World *w, int wx, int wy, int wz, uint8_t b);  // player edit: relight + dirty marks
uint8_t world_light_at(World *w, int wx, int wy, int wz);  // packed (sky | blk<<4); sky=15 when unloaded/above
void world_relight_chunk(World *w, Chunk *c);              // full recompute; sets mesh_dirty if changed
void world_unload_far(World *w, int pcx, int pcz, int keep_r);
bool world_save_chunk(World *w, Chunk *c);
void world_save_modified(World *w);

typedef struct {
    bool hit;
    int x, y, z;        // block hit
    int nx, ny, nz;     // face normal of entry
    float dist;
    uint8_t block;
} RayHit;
RayHit world_raycast(World *w, float ox, float oy, float oz,
                     float dx, float dy, float dz, float max_dist);

// destroys blocks in a sphere with one batched relight; returns cells cleared
int world_explode(World *w, float ex, float ey, float ez, float radius);

// worldgen
int  gen_surface_height(uint64_t seed, int wx, int wz);
void gen_chunk(World *w, Chunk *c);
void gen_find_spawn(uint64_t seed, double *sx, double *sy, double *sz);
