// FableCraft game shell: states, menus, HUD, world streaming, survival systems.
#include "game.h"
#include "world.h"
#include "render.h"
#include "player.h"
#include "items.h"
#include "entity.h"
#include "mesher.h"
#include "textures.h"
#include "viewmodel.h"
#include "sound.h"
#include "util.h"
#include "mathx.h"
#include "noise.h"
#include <OpenGL/gl3.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dirent.h>

enum { ST_TITLE, ST_CONFIRM, ST_LOADING, ST_PLAY, ST_PAUSE, ST_PICKER, ST_DEAD, ST_INV };

#define MAX_PARTICLES 768
#define DAY_LEN 720.0f          // seconds per full day/night cycle
#define AUTOSAVE_SECS 45.0f

bool g_smoke_auto = false;      // set by platform on --smoke: auto-start a world

typedef struct {
    int st;
    int fbw, fbh;
    float scale, ui;            // ui = pixels per "gui pixel"
    char save_root[512], world_dir[600];
    bool world_open;
    World w;
    Player p;
    int mode;
    float day_t;
    double time;
    uint64_t seed;
    int view_dist;
    bool show_f3, show_help;
    float fov_anim;
    // double-tap detection
    double last_space_press, last_w_press;
    bool sprint_latch;
    // streaming / autosave
    float unload_t, autosave_t;
    int load_goal;
    // damage fx + hotbar message flash
    float hurt_vig;
    char msg[64];
    float msg_t;
    bool was_in_water;
    float mine_tick;
    // inventory screen
    Slot carry;
    float recipe_scroll;
    // entities
    Entity ents[160];
    float hostile_spawn_t;
    int target_ent;            // entity under the crosshair this frame, -1 none
    // view model animation
    float swing_t;             // 1 -> 0 while swinging
    float equip_t;             // 1 -> 0 raise after slot change
    int last_sel;
    float bob_phase;
    // mining visual
    RayHit target;
    // particles
    Particle parts[MAX_PARTICLES];
    int n_parts;
    int confirm_mode;
    float fps;
    bool quit;
    bool just_captured;
    double smoke_t;
} Game;

static Game G;

// entity layer (defined later in this file)
#define MAX_ENTS ((int)(sizeof G.ents / sizeof G.ents[0]))
static Entity *ent_alloc(void);
static int ent_count(bool hostile_only);
static void spawn_passives_for_chunk(Chunk *c);
static void save_entities(void);
static void load_entities(void);

// ---------------------------------------------------------------- meta save

typedef struct {
    char magic[4];
    uint32_t version;
    uint64_t seed;
    int32_t mode;
    float day_t;
    double px, py, pz;
    float yaw, pitch;
    float health, air;
    uint8_t flying, sel, pad[2];
    uint8_t slot_type[9];
    int32_t slot_count[9];
    double sx, sy, sz;
    int32_t view_dist;
} MetaV1;

typedef struct {
    char magic[4];
    uint32_t version;
    uint64_t seed;
    int32_t mode;
    float day_t;
    double px, py, pz;
    float yaw, pitch;
    float health, air;
    uint8_t flying, sel, pad[2];
    uint16_t slot_type[INV_SIZE];
    int16_t slot_count[INV_SIZE];
    uint16_t slot_dur[INV_SIZE];
    double sx, sy, sz;
    int32_t view_dist;
} MetaV2;

static void meta_path(char *out, size_t n) { snprintf(out, n, "%s/meta.dat", G.world_dir); }

static void save_meta(void) {
    if (!G.world_open || !G.w.save_dir[0]) return;
    MetaV2 m;
    memset(&m, 0, sizeof m);
    memcpy(m.magic, "FCV2", 4);
    m.version = 2;
    m.seed = G.seed;
    m.mode = G.mode;
    m.day_t = G.day_t;
    m.px = G.p.x; m.py = G.p.y; m.pz = G.p.z;
    m.yaw = G.p.yaw; m.pitch = G.p.pitch;
    m.health = G.p.health; m.air = G.p.air;
    m.flying = G.p.flying;
    m.sel = (uint8_t)G.p.sel;
    for (int i = 0; i < INV_SIZE; i++) {
        m.slot_type[i] = G.p.inv[i].type;
        m.slot_count[i] = G.p.inv[i].count;
        m.slot_dur[i] = G.p.inv[i].dur;
    }
    m.sx = G.p.spawn_x; m.sy = G.p.spawn_y; m.sz = G.p.spawn_z;
    m.view_dist = G.view_dist;
    char path[700];
    meta_path(path, sizeof path);
    file_write(path, &m, sizeof m);
}

static bool load_meta(MetaV2 *m) {
    char path[700];
    meta_path(path, sizeof path);
    size_t n = 0;
    uint8_t *d = file_read(path, &n);
    if (!d) return false;
    bool ok = false;
    if (n >= sizeof(MetaV2) && memcmp(d, "FCV2", 4) == 0) {
        memcpy(m, d, sizeof *m);
        ok = true;
    } else if (n >= sizeof(MetaV1) && memcmp(d, "FCV1", 4) == 0) {
        MetaV1 v1;
        memcpy(&v1, d, sizeof v1);
        memset(m, 0, sizeof *m);
        m->seed = v1.seed; m->mode = v1.mode; m->day_t = v1.day_t;
        m->px = v1.px; m->py = v1.py; m->pz = v1.pz;
        m->yaw = v1.yaw; m->pitch = v1.pitch;
        m->health = v1.health; m->air = v1.air;
        m->flying = v1.flying; m->sel = v1.sel;
        for (int i = 0; i < 9; i++) {
            m->slot_type[i] = v1.slot_type[i];
            m->slot_count[i] = (int16_t)v1.slot_count[i];
        }
        m->sx = v1.sx; m->sy = v1.sy; m->sz = v1.sz;
        m->view_dist = v1.view_dist;
        ok = true;
    }
    free(d);
    return ok;
}

static bool save_exists(void) {
    char path[700];
    meta_path(path, sizeof path);
    return file_exists(path);
}

static void wipe_dir(const char *dir) {
    DIR *d = opendir(dir);
    if (!d) return;
    struct dirent *e;
    char path[1024];
    while ((e = readdir(d))) {
        if (e->d_name[0] == '.') continue;
        snprintf(path, sizeof path, "%s/%s", dir, e->d_name);
        remove(path);
    }
    closedir(d);
}

// ---------------------------------------------------------------- world open/close

static void open_world(bool fresh, int mode, uint64_t seed) {
    mkdir_p(G.world_dir);
    if (fresh) wipe_dir(G.world_dir);

    MetaV2 m;
    bool have_meta = !fresh && load_meta(&m);
    G.seed = have_meta ? m.seed : seed;
    G.mode = have_meta ? m.mode : mode;
    G.day_t = have_meta ? m.day_t : 0.06f;

    world_init(&G.w, G.seed, G.world_dir);
    G.w.unload_cb = r_chunk_free;
    G.world_open = true;

    player_init(&G.p, G.mode);
    if (have_meta) {
        G.p.x = m.px; G.p.y = m.py; G.p.z = m.pz;
        G.p.yaw = m.yaw; G.p.pitch = m.pitch;
        G.p.health = m.health; G.p.air = m.air;
        G.p.flying = m.flying;
        G.p.sel = m.sel < 9 ? m.sel : 0;
        for (int i = 0; i < INV_SIZE; i++)
            G.p.inv[i] = (Slot){m.slot_type[i], m.slot_count[i], m.slot_dur[i]};
        G.p.spawn_x = m.sx; G.p.spawn_y = m.sy; G.p.spawn_z = m.sz;
        if (m.view_dist >= 4 && m.view_dist <= 16) G.view_dist = m.view_dist;
    } else {
        double sx, sy, sz;
        gen_find_spawn(G.seed, &sx, &sy, &sz);
        G.p.x = sx; G.p.y = sy; G.p.z = sz;
        G.p.spawn_x = sx; G.p.spawn_y = sy; G.p.spawn_z = sz;
        G.p.yaw = 0.6f;
        G.p.pitch = -0.1f;
    }
    G.st = ST_LOADING;
    G.load_goal = mini(G.view_dist, 6);
    G.n_parts = 0;
    G.target.hit = false;
    G.target_ent = -1;
    G.autosave_t = 0;
    memset(G.ents, 0, sizeof G.ents);
    if (!fresh) load_entities();
}

static void close_world(bool save) {
    if (!G.world_open) return;
    if (save) {
        save_meta();
        save_entities();
        world_save_modified(&G.w);
    }
    world_destroy(&G.w);
    G.world_open = false;
    memset(G.ents, 0, sizeof G.ents);
}

// ---------------------------------------------------------------- env & helpers

static void flash_msg(const char *text) {
    snprintf(G.msg, sizeof G.msg, "%s", text);
    G.msg_t = 1.4f;
}

static int dig_sound_for(uint8_t b) {
    switch (b) {
        case B_GRASS: case B_DIRT: case B_GRAVEL: case B_SNOWGRASS: return SND_DIG_DIRT;
        case B_SAND: return SND_DIG_SAND;
        case B_LOG: case B_PLANKS: return SND_DIG_WOOD;
        case B_LEAVES: return SND_DIG_LEAVES;
        case B_GLASS: return SND_GLASS;
        default: return SND_DIG_STONE;
    }
}

static Env make_env(bool underwater) {
    Env e;
    memset(&e, 0, sizeof e);
    e.day_t = G.day_t;
    e.time = (float)G.time;
    float ang = G.day_t * 2.0f * PI_F;
    float elev = sinf(ang);
    e.sun_dir = v3_norm(v3(cosf(ang), elev, 0.30f));
    e.daylight = smoothstepf(-0.04f, 0.16f, elev);
    e.sun = lerpf(0.15f, 1.0f, e.daylight);
    V3 fog = v3_lerp(v3(0.034f, 0.040f, 0.085f), v3(0.69f, 0.81f, 0.93f), e.daylight);
    float ss = (1.0f - smoothstepf(0.0f, 0.30f, fabsf(elev))) * smoothstepf(-0.22f, -0.05f, elev);
    fog = v3_lerp(fog, v3(0.93f, 0.51f, 0.28f), ss * 0.4f);
    e.fog_color = fog;
    e.view_dist = G.view_dist;
    e.fog0 = (float)G.view_dist * 16.0f * 0.60f;
    e.fog1 = (float)G.view_dist * 16.0f * 0.95f;
    e.underwater = underwater;
    if (underwater) {
        float dl = 0.25f + 0.75f * e.daylight;
        e.fog_color = v3(0.05f * dl, 0.17f * dl, 0.35f * dl);
        e.fog0 = 3.0f;
        e.fog1 = 26.0f;
    }
    return e;
}

static void spawn_break_particles(int bx, int by, int bz, uint8_t block) {
    const BlockInfo *bi = &BLOCKS[block];
    float u0, v0, u1, v1;
    atlas_tile_uv(bi->tile_side, &u0, &v0, &u1, &v1);
    uint8_t l = world_light_at(&G.w, bx, by, bz);
    float sky = (float)(l & 0xF) / 15.0f, blk = (float)(l >> 4) / 15.0f;
    for (int i = 0; i < 18 && G.n_parts < MAX_PARTICLES; i++) {
        Particle *q = &G.parts[G.n_parts++];
        float a = hash3f(i, by + i, bz, 11u), b = hash3f(bx, i, bz + i, 22u), c = hash3f(bx + i, by, i, 33u);
        q->pos = v3((float)bx + 0.15f + 0.7f * a, (float)by + 0.15f + 0.7f * b, (float)bz + 0.15f + 0.7f * c);
        q->vel = v3((a - 0.5f) * 4.0f, 2.2f + b * 2.6f, (c - 0.5f) * 4.0f);
        q->life = q->max_life = 0.45f + a * 0.35f;
        float ts = (float)ATLAS_TILE / ATLAS_W;
        q->u0 = u0 + (u1 - u0 - ts * 0.22f) * a;
        q->v0 = v0 + (v1 - v0 - ts * 0.22f) * b;
        q->size = 0.055f + 0.04f * c;
        q->sky = sky;
        q->blk = blk;
    }
}

static void update_particles(float dt) {
    for (int i = 0; i < G.n_parts;) {
        Particle *q = &G.parts[i];
        q->life -= dt;
        if (q->life <= 0) {
            *q = G.parts[--G.n_parts];
            continue;
        }
        q->vel.y -= 16.0f * dt;
        V3 np = v3_add(q->pos, v3_scale(q->vel, dt));
        if (BLOCKS[world_block(&G.w, floori(np.x), floori(np.y), floori(np.z))].solid) {
            q->vel = v3(0, 0, 0);
        } else {
            q->pos = np;
        }
        i++;
    }
}

static void damage(float amount) {
    if (G.mode != MODE_SURVIVAL) return;
    if (G.p.hurt_t > 0) return;
    G.p.health -= amount;
    G.p.hurt_t = 0.5f;
    G.p.since_damage = 0;
    G.hurt_vig = 0.45f;
    snd_play(SND_HURT, 0.8f, 1.0f);
    if (G.p.health <= 0) {
        G.p.health = 0;
        G.st = ST_DEAD;
        platform_set_mouse_captured(false);
    }
}

// ---------------------------------------------------------------- streaming

// iterate ring cells around (0,0) at chebyshev radius r
static int ring_cells(int r, int out[][2], int max) {
    int n = 0;
    if (r == 0) {
        out[0][0] = 0; out[0][1] = 0;
        return 1;
    }
    for (int x = -r; x <= r && n < max; x++) { out[n][0] = x; out[n][1] = -r; n++; }
    for (int x = -r; x <= r && n < max; x++) { out[n][0] = x; out[n][1] = r; n++; }
    for (int z = -r + 1; z <= r - 1 && n < max; z++) { out[n][0] = -r; out[n][1] = z; n++; }
    for (int z = -r + 1; z <= r - 1 && n < max; z++) { out[n][0] = r; out[n][1] = z; n++; }
    return n;
}

static int player_cx(void) { return floorid(G.p.x) >> 4; }
static int player_cz(void) { return floorid(G.p.z) >> 4; }

// returns chunks still missing within radius
static int stream_chunks(int radius, int gen_budget) {
    int missing = 0;
    int cells[136][2];
    int pcx = player_cx(), pcz = player_cz();
    for (int r = 0; r <= radius; r++) {
        int n = ring_cells(r, cells, 136);
        for (int i = 0; i < n; i++) {
            int cx = pcx + cells[i][0], cz = pcz + cells[i][1];
            if (!world_chunk(&G.w, cx, cz)) {
                if (gen_budget > 0) {
                    Chunk *nc = world_ensure_chunk(&G.w, cx, cz);
                    if (nc && nc->fresh) {
                        spawn_passives_for_chunk(nc);
                        nc->fresh = false;
                    }
                    gen_budget--;
                } else {
                    missing++;
                }
            }
        }
        if (gen_budget <= 0 && missing > 0) {
            // count the rest quickly
            for (int r2 = r + 1; r2 <= radius; r2++) {
                int n2 = ring_cells(r2, cells, 136);
                for (int i = 0; i < n2; i++)
                    if (!world_chunk(&G.w, pcx + cells[i][0], pcz + cells[i][1])) missing++;
            }
            return missing;
        }
    }
    return missing;
}

static int chunk_dist2(const Chunk *c, int pcx, int pcz) {
    int dx = c->cx - pcx, dz = c->cz - pcz;
    return dx * dx + dz * dz;
}

static void process_dirty(int relight_budget, int mesh_budget) {
    int pcx = player_cx(), pcz = player_cz();
    // relight nearest dirty
    while (relight_budget > 0) {
        Chunk *best = NULL;
        int bd = 1 << 30;
        for (int b = 0; b < WORLD_BUCKETS; b++)
            for (Chunk *c = G.w.buckets[b]; c; c = c->next)
                if (c->light_dirty) {
                    int d = chunk_dist2(c, pcx, pcz);
                    if (d < bd) { bd = d; best = c; }
                }
        if (!best) break;
        world_relight_chunk(&G.w, best);
        relight_budget--;
    }
    // remesh nearest dirty
    while (mesh_budget > 0) {
        Chunk *best = NULL;
        int bd = 1 << 30;
        for (int b = 0; b < WORLD_BUCKETS; b++)
            for (Chunk *c = G.w.buckets[b]; c; c = c->next)
                if (c->mesh_dirty && c->lit && !c->light_dirty) {
                    int d = chunk_dist2(c, pcx, pcz);
                    if (d < bd) { bd = d; best = c; }
                }
        if (!best) break;
        r_chunk_update_mesh(&G.w, best);
        mesh_budget--;
    }
}

// ---------------------------------------------------------------- HUD

static uint32_t rgba(int r, int g, int b, int a) {
    return ((uint32_t)r << 24) | ((uint32_t)g << 16) | ((uint32_t)b << 8) | (uint32_t)a;
}

static void rect_border(float x, float y, float w, float h, float th, uint32_t col) {
    r_ui_rect(x, y, w, th, col);
    r_ui_rect(x, y + h - th, w, th, col);
    r_ui_rect(x, y + th, th, h - 2 * th, col);
    r_ui_rect(x + w - th, y + th, th, h - 2 * th, col);
}

static void draw_crosshair(void) {
    float u = G.ui;
    float cx = G.fbw * 0.5f, cy = G.fbh * 0.5f;
    float t = u, l = 5 * u;
    r_ui_rect(cx - l, cy - t / 2, 2 * l, t, 0xFFFFFFA0);
    r_ui_rect(cx - t / 2, cy - l, t, 2 * l, 0xFFFFFFA0);
}

// icon for any id: block -> isometric cube, item -> sprite
static void draw_id_icon(float x, float y, float size, uint16_t id) {
    int spr = id_icon_sprite(id);
    if (spr >= 0) r_ui_tile(x, y, size, spr, 0xFFFFFFFF);
    else r_ui_block_icon(x, y, size, (uint8_t)id);
}

// slot content: icon + count + durability bar
static void draw_slot_content(float x, float y, float inner, const Slot *s) {
    if (s->type == 0 || s->count == 0) return;
    float u = G.ui;
    draw_id_icon(x, y, inner, s->type);
    if (s->count > 1) {
        char buf[8];
        snprintf(buf, sizeof buf, "%d", s->count);
        float tw = r_ui_text_width(u, buf);
        r_ui_text_sh(x + inner - tw + u, y + inner - 7 * u, u, 0xFFFFFFFF, buf);
    }
    const ItemInfo *it = item_info(s->type);
    if (it && it->durability && s->dur < it->durability) {
        float frac = (float)s->dur / (float)it->durability;
        uint32_t col = frac > 0.5f ? 0x4FCB44FF : frac > 0.25f ? 0xE8C53AFF : 0xD83C3CFF;
        r_ui_rect(x, y + inner - 1.5f * u, inner, 1.5f * u, 0x000000C0);
        r_ui_rect(x, y + inner - 1.5f * u, inner * frac, 1.5f * u, col);
    }
}

static void draw_hotbar(void) {
    float u = G.ui;
    float slot = 22 * u;
    float w = slot * 9;
    float x0 = (G.fbw - w) / 2, y0 = G.fbh - slot - 2 * u;
    for (int i = 0; i < 9; i++) {
        float x = x0 + i * slot;
        r_ui_rect(x, y0, slot, slot, 0x000000A8);
        rect_border(x, y0, slot, slot, u, i == G.p.sel ? 0xFFFFFFE8 : 0x8B8B8BC8);
        draw_slot_content(x + 3 * u, y0 + 3 * u, slot - 6 * u, &G.p.inv[i]);
    }
    if (G.msg_t > 0 && G.msg[0]) {
        float a = clamp01(G.msg_t / 0.5f);
        float tw = r_ui_text_width(u * 1.2f, G.msg);
        r_ui_text_sh((G.fbw - tw) / 2, y0 - 14 * u, u * 1.2f,
                     rgba(255, 255, 255, (int)(a * 255)), G.msg);
    }
    // hearts & bubbles
    if (G.mode == MODE_SURVIVAL) {
        float hs = 9 * u, step = 8 * u;
        float hy = y0 - 11 * u;
        for (int i = 0; i < 10; i++) {
            int tile = T_HEART_EMPTY;
            if (G.p.health >= (float)(i * 2 + 2) - 0.01f) tile = T_HEART;
            else if (G.p.health >= (float)(i * 2 + 1) - 0.01f) tile = T_HEART_HALF;
            r_ui_tile(x0 + i * step, hy, hs, tile, 0xFFFFFFFF);
        }
        if (G.p.head_in_water) {
            int bubbles = (int)ceilf(G.p.air);
            for (int i = 0; i < 10; i++) {
                if (i >= bubbles) continue;
                r_ui_tile(x0 + w - (i + 1) * step, hy, hs, T_BUBBLE, 0xFFFFFFFF);
            }
        }
    }
}

static const char *facing_name(float yaw) {
    float a = fmodf(yaw, 2 * PI_F);
    if (a < 0) a += 2 * PI_F;
    int q = (int)floorf((a + PI_F / 4) / (PI_F / 2)) & 3;
    static const char *names[4] = {"NORTH (-Z)", "EAST (+X)", "SOUTH (+Z)", "WEST (-X)"};
    return names[q];
}

static void draw_f3(void) {
    float u = G.ui * 0.9f;
    char buf[1024];
    int cd, vd;
    r_stats(&cd, &vd);
    uint8_t l = world_light_at(&G.w, floorid(G.p.x), floorid(G.p.y + 1), floorid(G.p.z));
    float hours = fmodf(6.0f + G.day_t * 24.0f, 24.0f);
    snprintf(buf, sizeof buf,
             "FABLECRAFT F3\n"
             "FPS %d\n"
             "XYZ %.1f / %.1f / %.1f\n"
             "CHUNK %d %d\n"
             "FACING %s\n"
             "TIME %02d:%02d (DAY %s)\n"
             "LIGHT SKY %d BLOCK %d\n"
             "CHUNKS %d LOADED / %d DRAWN\n"
             "VERTS %dK\n"
             "VIEW DIST %d  SEED %llu\n"
             "ENTITIES %d (%d HOSTILE)\n"
             "MODE %s%s",
             (int)(G.fps + 0.5f),
             G.p.x, G.p.y, G.p.z,
             player_cx(), player_cz(),
             facing_name(G.p.yaw),
             (int)hours, (int)(fmodf(hours, 1.0f) * 60),
             G.day_t < 0.5f ? "YES" : "NO",
             l & 0xF, l >> 4,
             G.w.chunk_count, cd,
             vd / 1000,
             G.view_dist, (unsigned long long)G.seed,
             ent_count(false), ent_count(true),
             G.mode == MODE_CREATIVE ? "CREATIVE" : "SURVIVAL",
             G.p.flying ? " (FLYING)" : "");
    r_ui_text_sh(2 * G.ui, 2 * G.ui, u, 0xFFFFFFFF, buf);
}

static void draw_help(void) {
    float u = G.ui * 0.9f;
    const char *txt =
        "WASD MOVE   MOUSE LOOK   SPACE JUMP\n"
        "LMB MINE    RMB PLACE    MMB PICK BLOCK\n"
        "1-9/WHEEL SELECT   E BLOCK PICKER (CREATIVE)\n"
        "F OR DOUBLE-SPACE FLY (CREATIVE)\n"
        "SHIFT SNEAK/DESCEND   CTRL SPRINT\n"
        "-/= VIEW DISTANCE   F3 DEBUG   F1 HIDE HELP\n"
        "ESC PAUSE";
    float tw = r_ui_text_width(u, txt);
    float x = G.fbw - tw - 4 * G.ui;
    r_ui_rect(x - 2 * G.ui, 2 * G.ui, tw + 4 * G.ui, 7 * 10 * u + 2 * G.ui, 0x00000078);
    r_ui_text_sh(x, 4 * G.ui, u, 0xE8E8E8FF, txt);
}

// ---------------------------------------------------------------- menus

static Input *g_in;   // current frame input (for ui buttons)

static bool ui_button(float cx, float cy, float w, float h, const char *label) {
    float x = cx - w / 2, y = cy - h / 2;
    bool hover = g_in->mouse_x >= x && g_in->mouse_x <= x + w &&
                 g_in->mouse_y >= y && g_in->mouse_y <= y + h;
    r_ui_rect(x, y, w, h, hover ? 0x7A8CD8C8 : 0x383838C8);
    rect_border(x, y, w, h, G.ui * 0.8f, hover ? 0xFFFFFFFF : 0x9A9A9AC8);
    float ts = G.ui * 1.1f;
    float tw = r_ui_text_width(ts, label);
    r_ui_text_sh(cx - tw / 2, cy - 4 * ts, ts, 0xFFFFFFFF, label);
    return hover && g_in->mpressed[0];
}

static void draw_title_bg(void) {
    // simple vertical gradient in bands
    int bands = 24;
    for (int i = 0; i < bands; i++) {
        float t = (float)i / (bands - 1);
        V3 top = v3(0.26f, 0.48f, 0.86f), bot = v3(0.66f, 0.79f, 0.92f);
        V3 c = v3_lerp(top, bot, t);
        r_ui_rect(0, (float)G.fbh * i / bands, (float)G.fbw, (float)G.fbh / bands + 1,
                  rgba((int)(c.x * 255), (int)(c.y * 255), (int)(c.z * 255), 255));
    }
}

static void title_frame(Input *in) {
    draw_title_bg();
    float u = G.ui;
    float ts = u * 4.0f;
    const char *title = "FABLECRAFT";
    float tw = r_ui_text_width(ts, title);
    r_ui_text_sh((G.fbw - tw) / 2 + 2 * u, G.fbh * 0.16f, ts, 0x3A3A3AFF, title);
    r_ui_text_sh((G.fbw - tw) / 2, G.fbh * 0.16f - 2 * u, ts, 0xFFD83DFF, title);
    const char *sub = "A MINECRAFT-STYLE VOXEL WORLD";
    float sw = r_ui_text_width(u, sub);
    r_ui_text_sh((G.fbw - sw) / 2, G.fbh * 0.16f + 11 * ts, u, 0xE8E8E8FF, sub);

    float bw = 130 * u;
    float bh = 16 * u;
    float cy = G.fbh * 0.42f;
    bool has = save_exists();
    if (has) {
        if (ui_button(G.fbw / 2.0f, cy, bw, bh, "CONTINUE WORLD")) {
            open_world(false, 0, 0);
        }
        cy += bh * 1.35f;
    }
    if (ui_button(G.fbw / 2.0f, cy, bw, bh, "NEW CREATIVE WORLD")) {
        if (has) { G.confirm_mode = MODE_CREATIVE; G.st = ST_CONFIRM; }
        else {
            uint64_t s = (uint64_t)(time_now() * 1e6);
            open_world(true, MODE_CREATIVE, splitmix64(&s));
        }
    }
    cy += bh * 1.35f;
    if (ui_button(G.fbw / 2.0f, cy, bw, bh, "NEW SURVIVAL WORLD")) {
        if (has) { G.confirm_mode = MODE_SURVIVAL; G.st = ST_CONFIRM; }
        else {
            uint64_t s = (uint64_t)(time_now() * 1e6) ^ 0x5117;
            open_world(true, MODE_SURVIVAL, splitmix64(&s));
        }
    }
    cy += bh * 1.35f;
    if (ui_button(G.fbw / 2.0f, cy, bw, bh, "QUIT")) G.quit = true;

    const char *foot = "WASD + MOUSE   LMB MINE   RMB PLACE   F1 HELP IN GAME";
    float fw = r_ui_text_width(u * 0.9f, foot);
    r_ui_text_sh((G.fbw - fw) / 2, G.fbh - 12 * u, u * 0.9f, 0xFFFFFFC8, foot);
    (void)in;
}

static void confirm_frame(Input *in) {
    draw_title_bg();
    float u = G.ui;
    const char *msg = "OVERWRITE THE EXISTING WORLD?";
    float mw = r_ui_text_width(u * 1.4f, msg);
    r_ui_text_sh((G.fbw - mw) / 2, G.fbh * 0.3f, u * 1.4f, 0xFFFFFFFF, msg);
    float bw = 130 * u, bh = 16 * u;
    if (ui_button(G.fbw / 2.0f, G.fbh * 0.45f, bw, bh, "YES, OVERWRITE")) {
        uint64_t s = (uint64_t)(time_now() * 1e6) ^ 0xABCD;
        open_world(true, G.confirm_mode, splitmix64(&s));
    }
    if (ui_button(G.fbw / 2.0f, G.fbh * 0.45f + bh * 1.35f, bw, bh, "CANCEL")) G.st = ST_TITLE;
    (void)in;
}

// ---------------------------------------------------------------- world render

static void render_world_view(const Cam *cam, const Env *env, bool with_target) {
    r_frame_begin(G.fbw, G.fbh, env);
    r_sky(cam, env);
    r_world_opaque(&G.w, cam, env);

    // mobs & item drops
    r_entity_begin(cam, env);
    static float entbuf[ENT_MAX_FLOATS];
    for (int i = 0; i < MAX_ENTS; i++) {
        Entity *e = &G.ents[i];
        if (!e->active) continue;
        float dx = (float)e->x - cam->eye.x, dz = (float)e->z - cam->eye.z;
        if (dx * dx + dz * dz > env->fog1 * env->fog1) continue;
        int n = entity_build_mesh(e, &G.w, entbuf);
        float tr = 1, tg = 1, tb = 1;
        if (e->hurt_t > 0) { tg = 0.35f; tb = 0.35f; }
        else if (e->kind == E_CREEPER && e->fuse > 0.01f && fmodf(e->age * 5.0f, 1.0f) < 0.5f) {
            tr = tg = tb = 1.9f;
        }
        r_entity_draw(entbuf, n, tr, tg, tb);
    }
    r_entity_end();

    if (with_target && G.target.hit && G.target_ent < 0) {
        r_outline(cam, G.target.x, G.target.y, G.target.z);
        if (G.mode == MODE_SURVIVAL && G.p.mining && G.p.mine_t > 0.05f) {
            float bt = BLOCKS[G.target.block].break_time;
            if (bt > 0) {
                int stage = (int)(G.p.mine_t / bt * 4.0f);
                r_crack(cam, G.target.x, G.target.y, G.target.z, stage);
            }
        }
    }
    r_clouds(cam, env);
    r_world_translucent(&G.w, cam, env);
    r_particles(cam, env, G.parts, G.n_parts);

    // first-person hand
    if (with_target || G.st == ST_PAUSE || G.st == ST_INV || G.st == ST_PICKER) {
        uint8_t l = world_light_at(&G.w, floorid(G.p.x), floorid(G.p.y + 1.4), floorid(G.p.z));
        ViewModelState vms = {
            .held_id = G.p.inv[G.p.sel].count != 0 ? G.p.inv[G.p.sel].type : 0,
            .swing = G.swing_t,
            .equip = G.equip_t,
            .bob_phase = G.bob_phase,
            .sky = (float)(l & 0xF) / 15.0f,
            .blk = (float)(l >> 4) / 15.0f,
            .sun = env->sun,
            .fb_w = G.fbw,
            .fb_h = G.fbh,
        };
        viewmodel_render(&vms);
    }
}

static bool eye_underwater(void) {
    V3 e = player_eye(&G.p);
    return world_block(&G.w, floori(e.x), floori(e.y), floori(e.z)) == B_WATER;
}

static Cam current_cam(void) {
    float fov_target = G.p.sprinting && !G.p.flying ? 1.45f : 1.31f;
    G.fov_anim = G.fov_anim == 0 ? fov_target : lerpf(G.fov_anim, fov_target, 0.18f);
    return r_make_cam(player_eye(&G.p), G.p.yaw, G.p.pitch, G.fov_anim, G.fbw, G.fbh);
}

// ---------------------------------------------------------------- gameplay

// ---------------------------------------------------------------- entities

static Entity *ent_alloc(void) {
    for (int i = 0; i < MAX_ENTS; i++)
        if (!G.ents[i].active) return &G.ents[i];
    return NULL;
}

static int ent_count(bool hostile_only) {
    int n = 0;
    for (int i = 0; i < MAX_ENTS; i++)
        if (G.ents[i].active && G.ents[i].kind != E_DROP &&
            (!hostile_only || EKINDS[G.ents[i].kind].hostile)) n++;
    return n;
}

void game_spawn_drop(float x, float y, float z, uint16_t id, int n);
void game_spawn_drop(float x, float y, float z, uint16_t id, int n) {
    Entity *e = ent_alloc();
    if (!e) {   // table full: add directly so nothing is lost
        player_inv_add(&G.p, id, n);
        return;
    }
    entity_init(e, E_DROP, x, y, z);
    e->item = id;
    e->item_n = (int16_t)n;
    uint32_t h = hash3u((int)(x * 13), (int)(y * 7), (int)(z * 17), 0xD20Du);
    e->vx = ((float)(h & 0xFF) / 255.0f - 0.5f) * 2.4f;
    e->vy = 2.6f;
    e->vz = ((float)((h >> 8) & 0xFF) / 255.0f - 0.5f) * 2.4f;
}

static void spawn_smoke_burst(float x, float y, float z, int count, float power) {
    float u0, v0, u1, v1;
    atlas_tile_uv(T_WHITE, &u0, &v0, &u1, &v1);
    for (int i = 0; i < count && G.n_parts < MAX_PARTICLES; i++) {
        Particle *q = &G.parts[G.n_parts++];
        float a = hash3f(i, (int)(y * 5), i * 3, 41u), b = hash3f(i * 7, i, (int)(x * 3), 42u),
              c = hash3f((int)(z * 3), i * 5, i, 43u);
        q->pos = v3(x + (a - 0.5f) * 1.6f, y + (b - 0.5f) * 1.6f, z + (c - 0.5f) * 1.6f);
        q->vel = v3((a - 0.5f) * power, (b - 0.2f) * power, (c - 0.5f) * power);
        q->life = q->max_life = 0.5f + a * 0.5f;
        q->u0 = u0;
        q->v0 = v0;
        q->size = 0.12f + 0.1f * b;
        q->sky = 0.45f + 0.3f * c;   // grayish puffs
        q->blk = 0.0f;
    }
}

static void ent_die(Entity *e) {
    uint32_t h = hash3u((int)e->x, (int)e->age, (int)e->z, 0xDEADu);
    if (G.mode == MODE_SURVIVAL) {
        if (e->kind == E_PIG)
            game_spawn_drop((float)e->x, (float)e->y + 0.5f, (float)e->z, I_PORKCHOP, 1 + (int)(h & 1));
        if (e->kind == E_SHEEP)
            game_spawn_drop((float)e->x, (float)e->y + 0.5f, (float)e->z, B_WOOL, 1 + (int)(h & 1));
    }
    spawn_smoke_burst((float)e->x, (float)e->y + 0.6f, (float)e->z, 12, 2.0f);
    snd_play(SND_THUD, 0.7f, 0.8f);
    e->active = false;
}

static void ent_hurt(Entity *e, float dmg, float kx, float kz) {
    if (e->kind == E_DROP) return;
    e->hp -= dmg;
    e->hurt_t = 0.45f;
    e->vx += kx;
    e->vz += kz;
    e->vy += 4.5f;
    if (!EKINDS[e->kind].hostile) e->flee_t = 6.0f;
    switch (e->kind) {
        case E_PIG:    snd_play(SND_OINK, 0.8f, 1.25f); break;
        case E_SHEEP:  snd_play(SND_BAA, 0.8f, 1.15f); break;
        case E_ZOMBIE: snd_play(SND_GROAN, 0.7f, 1.25f); break;
        default:       snd_play(SND_THUD, 0.7f, 1.0f); break;
    }
}

static float day_daylight(float day_t) {
    return smoothstepf(-0.04f, 0.16f, sinf(day_t * 2.0f * PI_F));
}

static void spawn_passives_for_chunk(Chunk *c) {
    uint32_t h = hash2u(c->cx, c->cz, (uint32_t)G.seed ^ 0x9A550000u);
    if ((h & 0xFF) > 24) return;   // ~10% of chunks
    uint8_t kind = ((h >> 8) & 1) ? E_PIG : E_SHEEP;
    int n = 2 + (int)((h >> 9) & 1);
    for (int k = 0; k < n; k++) {
        int lx = (int)((h >> (10 + k * 5)) & 15);
        int lz = (int)((h >> (13 + k * 5)) & 15);
        int wx = c->cx * CHUNK_X + lx, wz = c->cz * CHUNK_Z + lz;
        int sh = gen_surface_height(G.seed, wx, wz);
        if (sh <= SEA_LEVEL || sh > 88) continue;
        Entity *e = ent_alloc();
        if (!e) return;
        entity_init(e, kind, wx + 0.5, sh + 1.1, wz + 0.5);
    }
}

static void try_spawn_hostiles(float daylight) {
    if (ent_count(true) >= 8) return;
    for (int attempt = 0; attempt < 6; attempt++) {
        uint32_t h = hash3u((int)(G.time * 60), attempt, (int)G.p.x, 0x5BAD0000u);
        float ang = (float)(h & 0x3FF) * (2.0f * PI_F / 1024.0f);
        float dist = 22.0f + (float)((h >> 10) & 0x1F);
        int wx = floorid(G.p.x + cosf(ang) * dist);
        int wz = floorid(G.p.z + sinf(ang) * dist);
        int sh = gen_surface_height(G.seed, wx, wz);
        int y;
        if ((h >> 15) & 1 && sh > 24)
            y = 10 + (int)((h >> 16) % (uint32_t)(sh - 18));   // caves
        else
            y = sh + 1;
        if (y < 1 || y > CHUNK_Y - 3) continue;
        if (world_block(&G.w, wx, y, wz) != B_AIR) continue;
        if (world_block(&G.w, wx, y + 1, wz) != B_AIR) continue;
        if (!BLOCKS[world_block(&G.w, wx, y - 1, wz)].solid) continue;
        uint8_t l = world_light_at(&G.w, wx, y, wz);
        if (light_blk(l) >= 6) continue;                      // torch-lit areas are safe
        if (daylight > 0.35f && light_sky(l) >= 8) continue;  // bright daytime surface
        Entity *e = ent_alloc();
        if (!e) return;
        entity_init(e, ((h >> 20) & 3) == 0 ? E_CREEPER : E_ZOMBIE, wx + 0.5, y + 0.05, wz + 0.5);
        return;   // one per round
    }
}

static void update_entities(float dt) {
    EntCtx ctx = {0};
    ctx.w = &G.w;
    ctx.px = G.p.x; ctx.py = G.p.y; ctx.pz = G.p.z;
    ctx.player_alive = G.p.health > 0;
    ctx.creative = G.mode == MODE_CREATIVE;
    ctx.daylight = day_daylight(G.day_t);

    for (int i = 0; i < MAX_ENTS; i++) {
        Entity *e = &G.ents[i];
        if (!e->active) continue;
        float dx = (float)(e->x - G.p.x), dz = (float)(e->z - G.p.z);
        float d2 = dx * dx + dz * dz;
        if (d2 > 64.0f * 64.0f) {
            if (EKINDS[e->kind].hostile || e->kind == E_DROP) e->active = false;
            continue;   // passives too far away are frozen
        }
        if (d2 > 48.0f * 48.0f) continue;

        float old_fuse = e->fuse;
        entity_tick(e, &ctx, dt);
        if (e->kind == E_CREEPER && old_fuse <= 0.01f && e->fuse > 0.01f)
            snd_play(SND_HISS, 0.9f, 1.0f);

        // idle chatter
        if (e->active && e->sound_cd <= 0 && d2 < 16 * 16) {
            uint32_t h = hash3u(i, (int)(G.time * 10), (int)e->x, 0x501Du);
            float pitch = 0.9f + (float)(h & 0xFF) / 1024.0f;
            if (e->kind == E_PIG) snd_play(SND_OINK, 0.45f, pitch);
            if (e->kind == E_SHEEP) snd_play(SND_BAA, 0.45f, pitch);
            if (e->kind == E_ZOMBIE && !ctx.creative) snd_play(SND_GROAN, 0.4f, pitch);
            e->sound_cd = 6.0f + (float)(h & 7);
        }

        // drop pickup
        if (e->active && e->kind == E_DROP && e->age > 0.5f) {
            float py = (float)(G.p.y + 0.7 - e->y);
            if (d2 < 0.9f && py > -1.2f && py < 1.8f) {
                if (player_inv_add(&G.p, e->item, e->item_n)) {
                    snd_play(SND_POP, 0.6f, 1.0f);
                    e->active = false;
                } else if (e->age > 240.0f) {
                    e->active = false;
                }
            }
        }
        if (e->active && e->kind == E_DROP && e->age > 240.0f) e->active = false;

        if (e->active && e->kind != E_DROP && e->hp <= 0) ent_die(e);
    }

    if (ctx.player_damage > 0 && G.mode == MODE_SURVIVAL) {
        bool was_ok = G.p.hurt_t <= 0;
        damage(ctx.player_damage);
        if (was_ok) {
            G.p.vx += ctx.knock_x;
            G.p.vz += ctx.knock_z;
            G.p.vy += 4.0f;
        }
    }
    if (ctx.exploded) {
        world_explode(&G.w, ctx.ex, ctx.ey, ctx.ez, ctx.explode_radius);
        snd_play(SND_EXPLODE, 1.0f, 1.0f);
        spawn_smoke_burst(ctx.ex, ctx.ey, ctx.ez, 42, 7.0f);
        // hurt the player and other mobs by proximity
        float pdx = (float)(G.p.x - ctx.ex), pdy = (float)(G.p.y + 0.9 - ctx.ey),
              pdz = (float)(G.p.z - ctx.ez);
        float pd = sqrtf(pdx * pdx + pdy * pdy + pdz * pdz);
        float rr = ctx.explode_radius * 2.2f;
        if (pd < rr && G.mode == MODE_SURVIVAL) {
            damage((1.0f - pd / rr) * 17.0f);
            float kl = pd + 0.01f;
            G.p.vx += pdx / kl * 11.0f;
            G.p.vy += 5.0f;
            G.p.vz += pdz / kl * 11.0f;
        }
        for (int i = 0; i < MAX_ENTS; i++) {
            Entity *e = &G.ents[i];
            if (!e->active || e->kind == E_DROP) continue;
            float dx = (float)(e->x - ctx.ex), dy = (float)(e->y - ctx.ey), dz = (float)(e->z - ctx.ez);
            float d = sqrtf(dx * dx + dy * dy + dz * dz);
            if (d < rr) ent_hurt(e, (1.0f - d / rr) * 17.0f, dx / (d + 0.01f) * 6.0f, dz / (d + 0.01f) * 6.0f);
        }
    }

    G.hostile_spawn_t += dt;
    if (G.hostile_spawn_t > 2.5f) {
        G.hostile_spawn_t = 0;
        try_spawn_hostiles(ctx.daylight);
    }
}

// ---------------------------------------------------------------- entity persistence

typedef struct {
    uint8_t kind;
    double x, y, z;
    float yaw, hp;
    uint16_t item;
    int16_t item_n;
} EntSave;

static void save_entities(void) {
    if (!G.world_open || !G.w.save_dir[0]) return;
    static EntSave recs[160];
    uint32_t n = 0;
    for (int i = 0; i < MAX_ENTS; i++) {
        Entity *e = &G.ents[i];
        if (!e->active) continue;
        recs[n++] = (EntSave){e->kind, e->x, e->y, e->z, e->yaw, e->hp, e->item, e->item_n};
    }
    char path[700];
    snprintf(path, sizeof path, "%s/entities.dat", G.world_dir);
    FILE *f = fopen(path, "wb");
    if (!f) return;
    fwrite(&n, sizeof n, 1, f);
    fwrite(recs, sizeof(EntSave), n, f);
    fclose(f);
}

static void load_entities(void) {
    char path[700];
    snprintf(path, sizeof path, "%s/entities.dat", G.world_dir);
    size_t len = 0;
    uint8_t *d = file_read(path, &len);
    if (!d) return;
    if (len >= sizeof(uint32_t)) {
        uint32_t n;
        memcpy(&n, d, sizeof n);
        if (len >= sizeof(uint32_t) + n * sizeof(EntSave)) {
            for (uint32_t i = 0; i < n && i < (uint32_t)MAX_ENTS; i++) {
                EntSave r;
                memcpy(&r, d + sizeof(uint32_t) + i * sizeof(EntSave), sizeof r);
                if (r.kind >= E_KIND_COUNT) continue;
                Entity *e = ent_alloc();
                if (!e) break;
                entity_init(e, r.kind, r.x, r.y, r.z);
                e->yaw = r.yaw;
                e->hp = r.hp;
                e->item = r.item;
                e->item_n = r.item_n;
            }
        }
    }
    free(d);
}

static void tool_wear(Slot *s) {
    const ItemInfo *it = item_info(s->type);
    if (!it || !it->durability || G.mode == MODE_CREATIVE) return;
    if (s->dur > 0) s->dur--;
    if (s->dur == 0) {
        *s = (Slot){0, 0, 0};
        snd_play(SND_GLASS, 0.7f, 0.8f);
        flash_msg("TOOL BROKE!");
    }
}

static void break_block(const RayHit *hit) {
    uint8_t b = hit->block;
    uint16_t held = G.p.inv[G.p.sel].type;
    world_set_block(&G.w, hit->x, hit->y, hit->z, B_AIR);
    spawn_break_particles(hit->x, hit->y, hit->z, b);
    snd_play(dig_sound_for(b), 0.9f, 1.0f);
    // torches sitting on top pop off
    if (world_block(&G.w, hit->x, hit->y + 1, hit->z) == B_TORCH) {
        world_set_block(&G.w, hit->x, hit->y + 1, hit->z, B_AIR);
        if (G.mode == MODE_SURVIVAL)
            game_spawn_drop(hit->x + 0.5f, hit->y + 1.3f, hit->z + 0.5f, B_TORCH, 1);
    }
    if (G.mode == MODE_SURVIVAL) {
        uint16_t drop = BLOCKS[b].drops;
        if (b == B_LEAVES)
            drop = hash3f(hit->x, hit->y, hit->z, 0xA991u) < 0.08f ? I_APPLE : 0;
        if (drop && mine_drops(held, b))
            game_spawn_drop(hit->x + 0.5f, hit->y + 0.4f, hit->z + 0.5f, drop, 1);
        tool_wear(&G.p.inv[G.p.sel]);
    }
}

static void try_place(const RayHit *hit) {
    Slot *s = &G.p.inv[G.p.sel];
    if (s->type == 0 || s->count == 0 || !IS_BLOCK_ID(s->type)) return;
    int px = hit->x + hit->nx, py = hit->y + hit->ny, pz = hit->z + hit->nz;
    if (py < 0 || py >= CHUNK_Y) return;
    uint8_t cur = world_block(&G.w, px, py, pz);
    if (s->type == B_TORCH) {
        if (cur != B_AIR) return;
        if (!BLOCKS[world_block(&G.w, px, py - 1, pz)].solid) return;
    } else {
        if (cur != B_AIR && cur != B_WATER) return;
    }
    if (BLOCKS[s->type].solid && player_intersects_block(&G.p, px, py, pz)) return;
    uint16_t t = s->type;
    if (!player_inv_consume(&G.p, G.p.sel)) return;
    world_set_block(&G.w, px, py, pz, (uint8_t)t);
    snd_play(SND_PLACE, 0.8f, 1.0f);
    G.p.place_cd = 0.22f;
}

static void try_eat(void) {
    Slot *s = &G.p.inv[G.p.sel];
    const ItemInfo *it = item_info(s->type);
    if (!it || !it->food || G.p.health >= 20 || G.p.place_cd > 0) return;
    if (!player_inv_consume(&G.p, G.p.sel)) return;
    G.p.health = clampf(G.p.health + (float)it->food, 0, 20);
    snd_play(SND_EAT, 0.8f, 1.0f);
    G.p.place_cd = 0.5f;
}

static void play_input(Input *in, float dt) {
    Player *p = &G.p;

    if (in->pressed[KC_ESC]) {
        G.st = ST_PAUSE;
        platform_set_mouse_captured(false);
        return;
    }
    if (in->focus_lost) {
        G.st = ST_PAUSE;
        platform_set_mouse_captured(false);
        return;
    }
    if (in->pressed[KC_F3]) G.show_f3 = !G.show_f3;
    if (in->pressed[KC_F1]) G.show_help = !G.show_help;
    if (in->pressed[KC_E]) {
        G.st = G.mode == MODE_CREATIVE ? ST_PICKER : ST_INV;
        platform_set_mouse_captured(false);
        return;
    }
    if (in->pressed[KC_MINUS] && G.view_dist > 4) G.view_dist--;
    if (in->pressed[KC_EQUAL] && G.view_dist < 16) G.view_dist++;

    G.just_captured = false;
    if (!platform_mouse_captured()) {
        if (in->mpressed[0] || in->mpressed[1]) {
            platform_set_mouse_captured(true);
            G.just_captured = true;
        }
    }

    // hotbar selection
    static float wheel_acc = 0;
    bool sel_changed = false;
    wheel_acc += in->wheel;
    while (wheel_acc >= 1) { p->sel = (p->sel + 8) % 9; wheel_acc -= 1; sel_changed = true; }
    while (wheel_acc <= -1) { p->sel = (p->sel + 1) % 9; wheel_acc += 1; sel_changed = true; }
    static const int digit_keys[9] = {KC_1, KC_2, KC_3, KC_4, KC_5, KC_6, KC_7, KC_8, KC_9};
    for (int i = 0; i < 9; i++)
        if (in->pressed[digit_keys[i]]) { p->sel = i; sel_changed = true; }
    if (sel_changed && p->inv[p->sel].type != 0)
        flash_msg(id_name(p->inv[p->sel].type));

    if (in->pressed[KC_M]) {
        snd_toggle_mute();
        flash_msg(snd_muted() ? "SOUND OFF" : "SOUND ON");
    }

    // look
    if (platform_mouse_captured()) {
        p->yaw += in->mouse_dx * 0.0026f;
        p->pitch -= in->mouse_dy * 0.0026f;
        p->pitch = clampf(p->pitch, -1.553f, 1.553f);
    }

    // fly toggles (creative)
    if (G.mode == MODE_CREATIVE) {
        if (in->pressed[KC_F]) p->flying = !p->flying;
        if (in->pressed[KC_SPACE]) {
            if (G.time - G.last_space_press < 0.28) {
                p->flying = !p->flying;
                p->vy = 0;
            }
            G.last_space_press = G.time;
        }
    } else if (p->flying) {
        p->flying = false;
    }

    // sprint: ctrl, or double-tap W
    if (in->pressed[KC_W]) {
        if (G.time - G.last_w_press < 0.28) G.sprint_latch = true;
        G.last_w_press = G.time;
    }
    bool fwd_held = in->keys[KC_W];
    if (!fwd_held) G.sprint_latch = false;
    p->sprinting = fwd_held && (in->ctrl || G.sprint_latch);
    p->sneaking = in->shift && !p->flying;

    MoveIn mv = {0};
    mv.mx = (in->keys[KC_D] ? 1.0f : 0.0f) - (in->keys[KC_A] ? 1.0f : 0.0f);
    mv.mz = (in->keys[KC_W] ? 1.0f : 0.0f) - (in->keys[KC_S] ? 1.0f : 0.0f);
    mv.jump = in->keys[KC_SPACE];
    mv.up = in->keys[KC_SPACE];
    mv.down = in->shift;

    float fell = player_step(p, &G.w, &mv, dt);

    // survival damage systems
    if (G.mode == MODE_SURVIVAL) {
        if (fell > 3.3f) damage(floorf(fell - 3.0f));
        if (p->head_in_water) {
            p->air -= dt;
            if (p->air <= 0) {
                p->air = 0;
                p->drown_t += dt;
                if (p->drown_t >= 1.0f) { p->drown_t = 0; damage(2); }
            }
        } else {
            p->air = 10;
            p->drown_t = 0;
        }
        if (p->y < -10) {
            p->void_t += dt;
            if (p->void_t > 0.4f) { p->void_t = 0; damage(4); }
        }
        p->since_damage += dt;
        if (p->health > 0 && p->health < 20 && p->since_damage > 8.0f) {
            p->regen_t += dt;
            if (p->regen_t > 2.2f) { p->regen_t = 0; p->health = clampf(p->health + 1, 0, 20); }
        }
    }
    p->hurt_t = p->hurt_t > 0 ? p->hurt_t - dt : 0;
    G.hurt_vig = G.hurt_vig > 0 ? G.hurt_vig - dt : 0;
    G.msg_t = G.msg_t > 0 ? G.msg_t - dt : 0;

    // splash on entering water with speed
    if (p->in_water && !G.was_in_water && p->vy < -3.0f)
        snd_play(SND_SPLASH, 0.8f, 1.0f);
    G.was_in_water = p->in_water;

    // targeting & interaction
    V3 eye = player_eye(p);
    Cam tmp_cam_basis;
    tmp_cam_basis.fwd = v3(cosf(p->pitch) * sinf(p->yaw), sinf(p->pitch),
                           -cosf(p->pitch) * cosf(p->yaw));
    float reach = G.mode == MODE_CREATIVE ? 7.0f : 5.0f;
    G.target = world_raycast(&G.w, eye.x, eye.y, eye.z,
                             tmp_cam_basis.fwd.x, tmp_cam_basis.fwd.y, tmp_cam_basis.fwd.z, reach);

    // entity under the crosshair (takes precedence over blocks when closer)
    G.target_ent = -1;
    {
        float best = G.target.hit ? G.target.dist : reach;
        for (int i = 0; i < MAX_ENTS; i++) {
            Entity *e = &G.ents[i];
            if (!e->active || e->kind == E_DROP) continue;
            float ddx = (float)(e->x - p->x), ddz = (float)(e->z - p->z);
            if (ddx * ddx + ddz * ddz > (reach + 2) * (reach + 2)) continue;
            float t = entity_ray(e, eye, tmp_cam_basis.fwd, best);
            if (t >= 0 && t < best) {
                best = t;
                G.target_ent = i;
            }
        }
    }

    p->break_cd = p->break_cd > 0 ? p->break_cd - dt : 0;
    p->place_cd = p->place_cd > 0 ? p->place_cd - dt : 0;

    if (platform_mouse_captured() && !G.just_captured) {
        if (G.target_ent >= 0) {
            // melee attack
            if (in->mpressed[0]) {
                Entity *e = &G.ents[G.target_ent];
                const ItemInfo *it = item_info(p->inv[p->sel].type);
                float dmg = it ? it->dmg : 1.0f;
                if (G.mode == MODE_CREATIVE) dmg = fmaxf(dmg, 6.0f);
                ent_hurt(e, dmg, tmp_cam_basis.fwd.x * 7.0f, tmp_cam_basis.fwd.z * 7.0f);
                if (it && it->durability && G.mode == MODE_SURVIVAL) tool_wear(&p->inv[p->sel]);
                G.swing_t = 1.0f;
            }
            p->mining = false;
            p->mine_t = 0;
        } else if (in->mdown[0] && G.target.hit) {
            if (G.mode == MODE_CREATIVE) {
                if (p->break_cd <= 0) {
                    break_block(&G.target);
                    p->break_cd = 0.24f;
                    G.swing_t = 1.0f;
                }
            } else {
                float bt = BLOCKS[G.target.block].break_time;
                if (bt > 0) bt /= mine_multiplier(p->inv[p->sel].type, G.target.block);
                if (p->mining && p->mx == G.target.x && p->my == G.target.y && p->mz == G.target.z) {
                    p->mine_t += dt;
                } else {
                    p->mining = true;
                    p->mx = G.target.x; p->my = G.target.y; p->mz = G.target.z;
                    p->mine_t = dt;
                    G.mine_tick = 0;
                }
                G.mine_tick -= dt;
                if (G.mine_tick <= 0 && bt > 0.3f) {
                    snd_play(dig_sound_for(G.target.block), 0.35f, 1.18f);
                    G.mine_tick = 0.25f;
                }
                if (G.swing_t <= 0.3f) G.swing_t = 1.0f;   // keep swinging while mining
                if (bt >= 0 && p->mine_t >= bt) {
                    break_block(&G.target);
                    p->mining = false;
                    p->mine_t = 0;
                }
            }
        } else {
            p->mining = false;
            p->mine_t = 0;
        }
        if (in->mdown[1] && p->place_cd <= 0) {
            const ItemInfo *held_it = item_info(p->inv[p->sel].type);
            int16_t before = p->inv[p->sel].count;
            if (held_it && held_it->food) try_eat();
            else if (G.target.hit) try_place(&G.target);
            if (p->inv[p->sel].count != before || p->place_cd > 0.2f) G.swing_t = 1.0f;
        }
        if (in->mpressed[2] && G.target.hit && G.mode == MODE_CREATIVE) {
            p->inv[p->sel] = (Slot){G.target.block, -1, 0};
            flash_msg(BLOCKS[G.target.block].name);
        }
    } else {
        p->mining = false;
        p->mine_t = 0;
    }
}

static void play_frame(Input *in, float dt) {
    G.time += dt;
    G.day_t = fmodf(G.day_t + dt / DAY_LEN, 1.0f);

    play_input(in, dt);
    if (G.st != ST_PLAY) {
        // state changed mid-input (pause/death/picker); still render below via common path
    } else {
        stream_chunks(G.view_dist + 1, 2);
        process_dirty(2, 4);
        G.unload_t += dt;
        if (G.unload_t > 3.0f) {
            G.unload_t = 0;
            world_unload_far(&G.w, player_cx(), player_cz(), G.view_dist + 3);
        }
        update_entities(dt);
        G.autosave_t += dt;
        if (G.autosave_t > AUTOSAVE_SECS) {
            G.autosave_t = 0;
            save_meta();
            save_entities();
            world_save_modified(&G.w);
        }
        update_particles(dt);
    }
    // view model animation timers
    G.swing_t = G.swing_t > 0 ? G.swing_t - dt * 3.6f : 0;
    G.equip_t = G.equip_t > 0 ? G.equip_t - dt * 5.0f : 0;
    if (G.p.sel != G.last_sel) {
        G.last_sel = G.p.sel;
        G.equip_t = 1.0f;
    }
    {
        float sp = sqrtf(G.p.vx * G.p.vx + G.p.vz * G.p.vz);
        if (G.p.on_ground) G.bob_phase += sp * dt * 1.7f;
    }

    Env env = make_env(eye_underwater());
    Cam cam = current_cam();
    render_world_view(&cam, &env, true);

    r_ui_begin(G.fbw, G.fbh);
    if (env.underwater)
        r_ui_rect(0, 0, (float)G.fbw, (float)G.fbh, 0x1E50B43C);
    if (G.hurt_vig > 0) {
        int a = (int)(clamp01(G.hurt_vig / 0.45f) * 130);
        r_ui_rect(0, 0, (float)G.fbw, (float)G.fbh, rgba(200, 20, 20, a));
    }
    draw_crosshair();
    draw_hotbar();
    if (G.show_f3) draw_f3();
    if (G.show_help) draw_help();
    r_ui_flush();
}

// ---------------------------------------------------------------- other states

static void loading_frame(Input *in, float dt) {
    (void)in;
    G.time += dt;
    int missing = stream_chunks(G.load_goal, 8);
    process_dirty(4, 10);
    int total = (2 * G.load_goal + 1) * (2 * G.load_goal + 1);
    float frac = 1.0f - (float)missing / (float)total;

    // count remaining dirty meshes near spawn for the bar
    if (missing == 0) {
        bool meshes_pending = false;
        for (int b = 0; b < WORLD_BUCKETS && !meshes_pending; b++)
            for (Chunk *c = G.w.buckets[b]; c; c = c->next)
                if ((c->mesh_dirty || c->light_dirty) &&
                    chunk_dist2(c, player_cx(), player_cz()) <= G.load_goal * G.load_goal) {
                    meshes_pending = true;
                    break;
                }
        if (!meshes_pending) {
            G.st = ST_PLAY;
            platform_set_mouse_captured(true);
            return;
        }
        frac = 1.0f;
    }

    draw_title_bg();
    float u = G.ui;
    const char *msg = "GENERATING WORLD...";
    float mw = r_ui_text_width(u * 1.4f, msg);
    r_ui_text_sh((G.fbw - mw) / 2, G.fbh * 0.42f, u * 1.4f, 0xFFFFFFFF, msg);
    float bw = 160 * u, bh = 6 * u;
    float bx = (G.fbw - bw) / 2, by = G.fbh * 0.5f;
    r_ui_rect(bx, by, bw, bh, 0x202020FF);
    r_ui_rect(bx, by, bw * clamp01(frac), bh, 0x4FCB44FF);
    rect_border(bx, by, bw, bh, u * 0.6f, 0xFFFFFFC8);
    r_ui_flush();
}

static void pause_frame(Input *in, float dt) {
    (void)dt;
    Env env = make_env(eye_underwater());
    Cam cam = current_cam();
    render_world_view(&cam, &env, false);

    r_ui_begin(G.fbw, G.fbh);
    r_ui_rect(0, 0, (float)G.fbw, (float)G.fbh, 0x00000090);
    float u = G.ui;
    const char *msg = "GAME PAUSED";
    float mw = r_ui_text_width(u * 1.6f, msg);
    r_ui_text_sh((G.fbw - mw) / 2, G.fbh * 0.22f, u * 1.6f, 0xFFFFFFFF, msg);
    float bw = 140 * u, bh = 15 * u, cy = G.fbh * 0.38f;
    if (ui_button(G.fbw / 2.0f, cy, bw, bh, "RESUME") || in->pressed[KC_ESC]) {
        G.st = ST_PLAY;
        platform_set_mouse_captured(true);
    }
    cy += bh * 1.3f;
    if (ui_button(G.fbw / 2.0f, cy, bw, bh,
                  G.mode == MODE_CREATIVE ? "SWITCH TO SURVIVAL" : "SWITCH TO CREATIVE")) {
        G.mode = G.mode == MODE_CREATIVE ? MODE_SURVIVAL : MODE_CREATIVE;
        if (G.mode == MODE_SURVIVAL) {
            G.p.flying = false;
            // give counts to whatever creative blocks are held
            for (int i = 0; i < 9; i++)
                if (G.p.inv[i].type != 0 && G.p.inv[i].count < 0)
                    G.p.inv[i].count = 64;
        } else {
            for (int i = 0; i < 9; i++)
                if (G.p.inv[i].type != 0) G.p.inv[i].count = -1;
            G.p.health = 20;
        }
    }
    cy += bh * 1.3f;
    if (ui_button(G.fbw / 2.0f, cy, bw, bh, "SAVE AND QUIT TO TITLE")) {
        close_world(true);
        G.st = ST_TITLE;
        r_ui_flush();
        return;
    }
    cy += bh * 1.3f;
    if (ui_button(G.fbw / 2.0f, cy, bw, bh, "SAVE AND QUIT GAME")) {
        G.quit = true;
    }
    r_ui_flush();
}

static const uint8_t PICKER_BLOCKS[] = {
    B_GRASS, B_DIRT, B_STONE, B_COBBLE, B_SAND, B_GRAVEL, B_BEDROCK,
    B_LOG, B_LEAVES, B_PLANKS, B_GLASS, B_BRICK, B_STONEBRICK, B_GLOWSTONE,
    B_COAL_ORE, B_IRON_ORE, B_GOLD_ORE, B_DIAMOND_ORE, B_SNOWGRASS, B_WATER,
    B_TORCH, B_WOOL, B_IRON_BLOCK, B_GOLD_BLOCK, B_DIAMOND_BLOCK,
};
#define PICKER_N ((int)(sizeof PICKER_BLOCKS / sizeof PICKER_BLOCKS[0]))

static void picker_frame(Input *in, float dt) {
    (void)dt;
    Env env = make_env(eye_underwater());
    Cam cam = current_cam();
    render_world_view(&cam, &env, false);

    r_ui_begin(G.fbw, G.fbh);
    r_ui_rect(0, 0, (float)G.fbw, (float)G.fbh, 0x00000070);
    float u = G.ui;
    int cols = 7;
    int rows = (PICKER_N + cols - 1) / cols;
    float cell = 30 * u;
    float pw = cols * cell + 8 * u, ph = rows * cell + 22 * u;
    float px = (G.fbw - pw) / 2, py = (G.fbh - ph) / 2;
    r_ui_rect(px, py, pw, ph, 0x202028E8);
    rect_border(px, py, pw, ph, u, 0xA0A0A0FF);
    const char *ttl = "SELECT BLOCK";
    r_ui_text_sh(px + (pw - r_ui_text_width(u * 1.1f, ttl)) / 2, py + 4 * u, u * 1.1f, 0xFFFFFFFF, ttl);

    for (int i = 0; i < PICKER_N; i++) {
        int cx = i % cols, cy = i / cols;
        float x = px + 4 * u + cx * cell, y = py + 16 * u + cy * cell;
        bool hover = in->mouse_x >= x && in->mouse_x < x + cell &&
                     in->mouse_y >= y && in->mouse_y < y + cell;
        if (hover) r_ui_rect(x, y, cell, cell, 0xFFFFFF30);
        r_ui_block_icon(x + 3 * u, y + 3 * u, cell - 6 * u, PICKER_BLOCKS[i]);
        if (hover) {
            rect_border(x, y, cell, cell, u * 0.7f, 0xFFFFFFFF);
            const char *nm = BLOCKS[PICKER_BLOCKS[i]].name;
            r_ui_text_sh(px + 4 * u, py + ph - 10 * u, u, 0xFFE080FF, nm);
            if (in->mpressed[0]) {
                G.p.inv[G.p.sel] = (Slot){PICKER_BLOCKS[i], -1, 0};
                flash_msg(BLOCKS[PICKER_BLOCKS[i]].name);
                G.st = ST_PLAY;
                platform_set_mouse_captured(true);
            }
        }
    }
    draw_hotbar();
    r_ui_flush();

    if (in->pressed[KC_ESC] || in->pressed[KC_E]) {
        G.st = ST_PLAY;
        platform_set_mouse_captured(true);
    }
}

// ---------------------------------------------------------------- inventory ui

static bool can_craft(const Recipe *r) {
    for (int k = 0; k < 3 && r->in[k].id; k++)
        if (player_inv_count(&G.p, r->in[k].id) < r->in[k].n) return false;
    return true;
}

static void do_craft(const Recipe *r) {
    if (!can_craft(r)) return;
    for (int k = 0; k < 3 && r->in[k].id; k++)
        player_inv_take(&G.p, r->in[k].id, r->in[k].n);
    player_inv_add(&G.p, r->out, r->out_n);
    snd_play(SND_PLACE, 0.6f, 1.3f);
    flash_msg(id_name(r->out));
}

static int slot_max_stack(uint16_t type) {
    const ItemInfo *it = item_info(type);
    return it ? it->max_stack : 64;
}

static void draw_inventory_ui(Input *in) {
    float u = G.ui, slot = 22 * u;
    float gridw = 9 * slot;
    float recw = 130 * u;
    float pw = gridw + recw + 22 * u;
    float ph = 4 * slot + 26 * u;
    float px = (G.fbw - pw) / 2, py = (G.fbh - ph) / 2;
    r_ui_rect(px, py, pw, ph, 0x202028F0);
    rect_border(px, py, pw, ph, u, 0xA0A0A0FF);
    r_ui_text_sh(px + 6 * u, py + 4 * u, u * 1.1f, 0xFFFFFFFF, "INVENTORY");
    r_ui_text_sh(px + gridw + 16 * u, py + 4 * u, u * 1.1f, 0xFFFFFFFF, "CRAFTING");

    // ---- slot grid: 3 storage rows, gap, hotbar row
    float gx = px + 6 * u, gy = py + 14 * u;
    int hover = -1;
    for (int i = 0; i < INV_SIZE; i++) {
        int col = i % 9;
        float x = gx + col * slot, y;
        if (i < 9) y = gy + 3 * slot + 4 * u;
        else y = gy + (float)((i - 9) / 9) * slot;
        bool h = in->mouse_x >= x && in->mouse_x < x + slot &&
                 in->mouse_y >= y && in->mouse_y < y + slot;
        if (h) hover = i;
        r_ui_rect(x, y, slot, slot, h ? 0x3C3C4AF0 : 0x141419F0);
        rect_border(x, y, slot, slot, u * 0.7f, i < 9 ? 0x9C9CA4FF : 0x60606AFF);
        draw_slot_content(x + 3 * u, y + 3 * u, slot - 6 * u, &G.p.inv[i]);
    }

    // carry interactions
    if (hover >= 0 && in->mpressed[0]) {
        Slot *s = &G.p.inv[hover];
        if (G.carry.type == 0) {
            if (s->type) { G.carry = *s; *s = (Slot){0, 0, 0}; }
        } else if (s->type == 0) {
            *s = G.carry;
            G.carry = (Slot){0, 0, 0};
        } else if (s->type == G.carry.type && s->count > 0 && G.carry.count > 0 &&
                   slot_max_stack(s->type) > 1) {
            int ms = slot_max_stack(s->type);
            int take = mini(ms - s->count, G.carry.count);
            s->count = (int16_t)(s->count + take);
            G.carry.count = (int16_t)(G.carry.count - take);
            if (G.carry.count <= 0) G.carry = (Slot){0, 0, 0};
        } else {
            Slot tmp = *s;
            *s = G.carry;
            G.carry = tmp;
        }
    }
    if (hover >= 0 && in->mpressed[1] && G.carry.type && G.carry.count > 0) {
        Slot *s = &G.p.inv[hover];
        if (s->type == 0) {
            *s = G.carry;
            s->count = 1;
            G.carry.count--;
        } else if (s->type == G.carry.type && s->count < slot_max_stack(s->type)) {
            s->count++;
            G.carry.count--;
        }
        if (G.carry.count <= 0) G.carry = (Slot){0, 0, 0};
    }

    // ---- recipe list
    float rx = px + gridw + 16 * u, ry = py + 14 * u;
    float rh = 17 * u;
    int maxrows = (int)((ph - 20 * u) / rh);
    G.recipe_scroll -= in->wheel;
    float maxscroll = (float)(N_RECIPES - maxrows);
    if (maxscroll < 0) maxscroll = 0;
    G.recipe_scroll = clampf(G.recipe_scroll, 0, maxscroll);
    for (int vi = 0; vi < maxrows; vi++) {
        int i = (int)G.recipe_scroll + vi;
        if (i < 0 || i >= N_RECIPES) continue;
        const Recipe *r = &RECIPES[i];
        float y = ry + vi * rh;
        bool ok = can_craft(r);
        bool h = in->mouse_x >= rx && in->mouse_x < rx + recw &&
                 in->mouse_y >= y && in->mouse_y < y + rh - 2 * u;
        r_ui_rect(rx, y, recw, rh - 2 * u, h ? 0x4A5A8AF0 : (ok ? 0x2C3C2CF0 : 0x222228F0));
        draw_id_icon(rx + 2 * u, y + 1.5f * u, rh - 6 * u, r->out);
        char label[64];
        if (r->out_n > 1)
            snprintf(label, sizeof label, "%s X%d", id_name(r->out), r->out_n);
        else
            snprintf(label, sizeof label, "%s", id_name(r->out));
        r_ui_text_sh(rx + 16 * u, y + 5 * u, u * 0.85f, ok ? 0xFFFFFFFF : 0x9A9A9AC8, label);
        // ingredients right-aligned
        float ix = rx + recw - 2 * u;
        for (int k = 2; k >= 0; k--) {
            if (!r->in[k].id) continue;
            ix -= 22 * u;
            bool have = player_inv_count(&G.p, r->in[k].id) >= r->in[k].n;
            draw_id_icon(ix, y + 2.5f * u, rh - 8 * u, r->in[k].id);
            char cnt[8];
            snprintf(cnt, sizeof cnt, "%d", r->in[k].n);
            r_ui_text_sh(ix + rh - 9 * u, y + rh - 9 * u, u * 0.8f,
                         have ? 0xFFFFFFFF : 0xFF5050FF, cnt);
        }
        if (h && in->mpressed[0] && ok) do_craft(r);
    }
    if (N_RECIPES > maxrows)
        r_ui_text_sh(rx + recw - 34 * u, py + 4 * u, u * 0.8f, 0x9A9A9AC8, "SCROLL...");

    // tooltip + carried stack at the cursor
    if (hover >= 0 && G.p.inv[hover].type && !G.carry.type)
        r_ui_text_sh(in->mouse_x + 6 * u, in->mouse_y - 8 * u, u, 0xFFE080FF,
                     id_name(G.p.inv[hover].type));
    if (G.carry.type) {
        draw_id_icon(in->mouse_x - 8 * u, in->mouse_y - 8 * u, 16 * u, G.carry.type);
        if (G.carry.count > 1) {
            char buf[8];
            snprintf(buf, sizeof buf, "%d", G.carry.count);
            r_ui_text_sh(in->mouse_x + 4 * u, in->mouse_y + 2 * u, u, 0xFFFFFFFF, buf);
        }
    }
}

static void inv_close(void) {
    if (G.carry.type) {
        // return the carried stack without resetting tool durability
        for (int i = 0; i < INV_SIZE; i++)
            if (G.p.inv[i].type == 0 || G.p.inv[i].count == 0) {
                G.p.inv[i] = G.carry;
                G.carry = (Slot){0, 0, 0};
                break;
            }
        if (G.carry.type) {   // no space: merge what we can
            player_inv_add(&G.p, G.carry.type, G.carry.count);
            G.carry = (Slot){0, 0, 0};
        }
    }
    G.st = ST_PLAY;
    platform_set_mouse_captured(true);
}

static void inv_frame(Input *in, float dt) {
    (void)dt;
    Env env = make_env(eye_underwater());
    Cam cam = current_cam();
    render_world_view(&cam, &env, false);

    r_ui_begin(G.fbw, G.fbh);
    r_ui_rect(0, 0, (float)G.fbw, (float)G.fbh, 0x00000080);
    draw_inventory_ui(in);
    r_ui_flush();

    if (in->pressed[KC_ESC] || in->pressed[KC_E]) inv_close();
}

static void dead_frame(Input *in, float dt) {
    (void)dt;
    Env env = make_env(eye_underwater());
    Cam cam = current_cam();
    render_world_view(&cam, &env, false);

    r_ui_begin(G.fbw, G.fbh);
    r_ui_rect(0, 0, (float)G.fbw, (float)G.fbh, 0x70101090);
    float u = G.ui;
    const char *msg = "YOU DIED!";
    float mw = r_ui_text_width(u * 2.2f, msg);
    r_ui_text_sh((G.fbw - mw) / 2, G.fbh * 0.26f, u * 2.2f, 0xFFFFFFFF, msg);
    float bw = 130 * u, bh = 15 * u;
    if (ui_button(G.fbw / 2.0f, G.fbh * 0.46f, bw, bh, "RESPAWN")) {
        G.p.x = G.p.spawn_x; G.p.y = G.p.spawn_y; G.p.z = G.p.spawn_z;
        G.p.vx = G.p.vy = G.p.vz = 0;
        G.p.health = 20;
        G.p.air = 10;
        G.p.was_airborne = false;
        G.st = ST_PLAY;
        platform_set_mouse_captured(true);
    }
    if (ui_button(G.fbw / 2.0f, G.fbh * 0.46f + bh * 1.35f, bw, bh, "SAVE AND QUIT TO TITLE")) {
        close_world(true);
        G.st = ST_TITLE;
    }
    r_ui_flush();
}

// ---------------------------------------------------------------- entry points

void game_init(int fb_w, int fb_h, float px_scale, const char *save_root) {
    memset(&G, 0, sizeof G);
    G.fbw = fb_w;
    G.fbh = fb_h;
    G.scale = px_scale;
    G.ui = px_scale * 2.0f;
    G.view_dist = 8;
    snprintf(G.save_root, sizeof G.save_root, "%s", save_root);
    snprintf(G.world_dir, sizeof G.world_dir, "%s/world", save_root);
    mkdir_p(G.save_root);
    G.st = ST_TITLE;
    if (!r_init()) {
        fprintf(stderr, "renderer init failed\n");
        G.quit = true;
    }
    if (!snd_init()) fprintf(stderr, "sound unavailable (continuing silently)\n");
    printf("FableCraft | GL %s | %s\n", glGetString(GL_VERSION), glGetString(GL_RENDERER));
    if (g_smoke_auto) {
        snprintf(G.world_dir, sizeof G.world_dir, "/tmp/fc_smoke_world");
        wipe_dir(G.world_dir);
    }
}

void game_resize(int fb_w, int fb_h, float px_scale) {
    G.fbw = fb_w;
    G.fbh = fb_h;
    G.scale = px_scale;
    G.ui = px_scale * 2.0f;
}

bool game_frame(Input *in, float dt) {
    g_in = in;
    if (dt > 0) {
        float inst = 1.0f / dt;
        G.fps = G.fps == 0 ? inst : lerpf(G.fps, inst, 0.06f);
    }

    // smoke mode: drive through title -> creative world automatically
    if (g_smoke_auto) {
        G.smoke_t += dt;
        if (G.st == ST_TITLE && G.smoke_t > 0.4) {
            uint64_t s = 424242;
            open_world(true, MODE_CREATIVE, s);
        }
    }

    switch (G.st) {
        case ST_TITLE: {
            r_frame_begin(G.fbw, G.fbh, &(Env){.fog_color = v3(0.4f, 0.6f, 0.9f)});
            r_ui_begin(G.fbw, G.fbh);
            title_frame(in);
            r_ui_flush();
            break;
        }
        case ST_CONFIRM: {
            r_frame_begin(G.fbw, G.fbh, &(Env){.fog_color = v3(0.4f, 0.6f, 0.9f)});
            r_ui_begin(G.fbw, G.fbh);
            confirm_frame(in);
            r_ui_flush();
            break;
        }
        case ST_LOADING: loading_frame(in, dt); break;
        case ST_PLAY:    play_frame(in, dt); break;
        case ST_PAUSE:   pause_frame(in, dt); break;
        case ST_PICKER:  picker_frame(in, dt); break;
        case ST_DEAD:    dead_frame(in, dt); break;
        case ST_INV:     inv_frame(in, dt); break;
    }
    return !G.quit;
}

void game_shutdown(void) {
    if (g_smoke_auto) {
        int cd, vd;
        r_stats(&cd, &vd);
        printf("smoke: state=%d fps=%.0f chunks_drawn=%d verts=%dK loaded=%d\n",
               G.st, (double)G.fps, cd, vd / 1000, G.world_open ? G.w.chunk_count : -1);
    }
    close_world(true);
}

// ---------------------------------------------------------------- screenshots

static GLuint make_fbo(int w, int h) {
    GLuint fbo, rb_c, rb_d;
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glGenRenderbuffers(1, &rb_c);
    glBindRenderbuffer(GL_RENDERBUFFER, rb_c);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, w, h);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, rb_c);
    glGenRenderbuffers(1, &rb_d);
    glBindRenderbuffer(GL_RENDERBUFFER, rb_d);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, w, h);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, rb_d);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) return 0;
    return fbo;
}

int game_render_screenshot(const ShotOpts *o, const char *path) {
    memset(&G, 0, sizeof G);
    G.fbw = o->w;
    G.fbh = o->h;
    G.scale = 1.0f;
    G.ui = 2.0f;
    G.view_dist = o->view_dist;
    G.mode = o->mode;
    G.day_t = o->day_t;
    G.time = 100.0;
    G.seed = o->seed;

    if (!make_fbo(o->w, o->h)) {
        fprintf(stderr, "screenshot: FBO failed\n");
        return 1;
    }
    if (!r_init()) {
        fprintf(stderr, "screenshot: renderer failed\n");
        return 1;
    }

    world_init(&G.w, o->seed, NULL);
    G.w.unload_cb = r_chunk_free;
    G.world_open = true;
    player_init(&G.p, o->mode);
    G.p.health = o->health;

    double sx, sy, sz;
    gen_find_spawn(o->seed, &sx, &sy, &sz);
    if (o->has_pos) { sx = o->px; sy = o->py; sz = o->pz; }

    // formula-based scans need no chunks; run them before the preload
    if (o->underwater) {
        for (int r = 8; r < 900; r += 12) {
            bool found = false;
            for (int a = 0; a < 24 && !found; a++) {
                int x = floorid(sx) + (int)(cosf(a * 0.26f) * r);
                int z = floorid(sz) + (int)(sinf(a * 0.26f) * r);
                if (gen_surface_height(G.seed, x, z) < SEA_LEVEL - 5) {
                    sx = x + 0.5; sy = SEA_LEVEL - 2.5; sz = z + 0.5;
                    printf("water at %d %d\n", x, z);
                    found = true;
                }
            }
            if (found) break;
        }
    }
    if (o->find_peak) {
        int bx = 0, bz = 0, bh = 0;
        for (int r = 16; r < 1600; r += 24) {
            for (int a = 0; a < 28; a++) {
                int x = floorid(sx) + (int)(cosf(a * 0.224f) * r);
                int z = floorid(sz) + (int)(sinf(a * 0.224f) * r);
                int h = gen_surface_height(G.seed, x, z);
                if (h > bh) { bh = h; bx = x; bz = z; }
            }
            if (bh >= 100) break;
        }
        printf("peak h=%d at %d %d\n", bh, bx, bz);
        // stand back from the peak, look toward it
        sx = bx - 60.5; sz = bz + 40.5;
        sy = gen_surface_height(G.seed, (int)sx, (int)sz) + 14;
        G.p.yaw = atan2f((float)(bx - sx), -(float)(bz - sz));
        G.p.pitch = 0.05f;
    }

    G.p.x = sx; G.p.y = sy; G.p.z = sz;
    if (!o->find_peak) {
        G.p.yaw = o->yaw * DEG2RAD;
        G.p.pitch = o->pitch * DEG2RAD;
    }

    // synchronous load around the position
    int pcx = floorid(sx) >> 4, pcz = floorid(sz) >> 4;
    for (int cz = pcz - o->view_dist; cz <= pcz + o->view_dist; cz++)
        for (int cx = pcx - o->view_dist; cx <= pcx + o->view_dist; cx++)
            world_ensure_chunk(&G.w, cx, cz);

    if (o->find_cave) {
        bool found = false;
        for (int r = 2; r < o->view_dist * 14 && !found; r += 3) {
            for (int a = 0; a < 16 && !found; a++) {
                int x = floorid(sx) + (int)(cosf(a * 0.39f) * r);
                int z = floorid(sz) + (int)(sinf(a * 0.39f) * r);
                for (int y = 38; y >= 10 && !found; y--) {
                    if (world_block(&G.w, x, y, z) == B_AIR &&
                        world_block(&G.w, x, y + 1, z) == B_AIR &&
                        BLOCKS[world_block(&G.w, x, y - 1, z)].solid &&
                        light_sky(world_light_at(&G.w, x, y, z)) == 0) {
                        G.p.x = x + 0.5; G.p.y = y; G.p.z = z + 0.5;
                        // a torch-substitute in front of the camera so the
                        // cave shot demonstrates block light
                        float fy2 = G.p.yaw;
                        for (int d = 2; d <= 6; d++) {
                            int gx = x + (int)roundf(sinf(fy2) * d);
                            int gz = z - (int)roundf(cosf(fy2) * d);
                            for (int gy = y + 1; gy >= y - 2; gy--)
                                if (world_block(&G.w, gx, gy, gz) == B_AIR &&
                                    BLOCKS[world_block(&G.w, gx, gy - 1, gz)].solid) {
                                    world_set_block(&G.w, gx, gy, gz, B_GLOWSTONE);
                                    d = 99;
                                    break;
                                }
                        }
                        printf("cave at %d %d %d\n", x, y, z);
                        found = true;
                    }
                }
            }
        }
    }
    if (o->demo) {
        // showcase: torches and the new blocks placed in front of the camera
        int bx = floorid(G.p.x), bz = floorid(G.p.z);
        float fyaw = G.p.yaw;
        int dx = (int)roundf(sinf(fyaw)), dz = (int)roundf(-cosf(fyaw));
        if (!dx && !dz) dz = -1;
        uint8_t show[6] = {B_WOOL, B_IRON_BLOCK, B_GOLD_BLOCK, B_DIAMOND_BLOCK, B_GLOWSTONE, B_TORCH};
        for (int k = 0; k < 6; k++) {
            int px2 = bx + dx * 5 + (dz != 0 ? (k - 3) * 2 : 0);
            int pz2 = bz + dz * 5 + (dx != 0 ? (k - 3) * 2 : 0);
            int h = gen_surface_height(G.seed, px2, pz2);
            if (show[k] == B_TORCH) {
                world_set_block(&G.w, px2, h + 1, pz2, B_TORCH);
            } else {
                world_set_block(&G.w, px2, h + 1, pz2, show[k]);
                world_set_block(&G.w, px2, h + 2, pz2, B_TORCH);
            }
        }
        for (int k = -2; k <= 2; k++) {
            int px2 = bx + dx * 3 + (dz != 0 ? k * 3 : 0);
            int pz2 = bz + dz * 3 + (dx != 0 ? k * 3 : 0);
            int h = gen_surface_height(G.seed, px2, pz2);
            world_set_block(&G.w, px2, h + 1, pz2, B_TORCH);
        }
    }
    if (o->mobs) {
        // one of each mob lined up in front of the camera, facing it
        float fy = G.p.yaw;
        uint8_t kinds[4] = {E_PIG, E_SHEEP, E_ZOMBIE, E_CREEPER};
        for (int i = 0; i < 4; i++) {
            float side = ((float)i - 1.5f) * 2.4f;
            for (float d = 5.0f; d < 16.0f; d += 1.0f) {
                double wx = G.p.x + sinf(fy) * d + cosf(fy) * side;
                double wz = G.p.z - cosf(fy) * d + sinf(fy) * side;
                int sh = gen_surface_height(G.seed, floorid(wx), floorid(wz));
                if (sh <= SEA_LEVEL) continue;   // keep them on dry land
                Entity *e = ent_alloc();
                if (e) {
                    entity_init(e, kinds[i], wx, sh + 1.1, wz);
                    e->yaw = fy + PI_F;
                    e->head_yaw = e->yaw;
                    e->anim_walk = 0.6f + i * 0.8f;   // varied leg poses
                }
                break;
            }
        }
    }
    if (o->give) {
        player_inv_add(&G.p, I_PICK_IRON, 1);
        player_inv_add(&G.p, I_SWORD_STONE, 1);
        player_inv_add(&G.p, I_AXE_WOOD, 1);
        player_inv_add(&G.p, B_TORCH, 23);
        player_inv_add(&G.p, B_COBBLE, 64);
        player_inv_add(&G.p, B_PLANKS, 17);
        player_inv_add(&G.p, I_STICK, 9);
        player_inv_add(&G.p, I_COAL, 12);
        player_inv_add(&G.p, I_IRON, 5);
        player_inv_add(&G.p, I_PORKCHOP, 3);
        player_inv_add(&G.p, I_APPLE, 2);
        player_inv_add(&G.p, B_LOG, 31);
        player_inv_add(&G.p, I_DIAMOND, 2);
        G.p.inv[0].dur = 180;   // show a worn durability bar
    }

    G.swing_t = o->swing;

    // settle lighting and build all meshes
    for (int i = 0; i < 64; i++) process_dirty(64, 0);
    for (int b = 0; b < WORLD_BUCKETS; b++)
        for (Chunk *c = G.w.buckets[b]; c; c = c->next)
            if (c->mesh_dirty) r_chunk_update_mesh(&G.w, c);

    Env env = make_env(o->underwater || eye_underwater());
    Cam cam = r_make_cam(player_eye(&G.p), G.p.yaw, G.p.pitch, 1.31f, G.fbw, G.fbh);
    float reach = 7.0f;
    G.target = world_raycast(&G.w, cam.eye.x, cam.eye.y, cam.eye.z,
                             cam.fwd.x, cam.fwd.y, cam.fwd.z, reach);
    render_world_view(&cam, &env, true);

    static Input shot_in;
    memset(&shot_in, 0, sizeof shot_in);
    g_in = &shot_in;
    if (o->hud) {
        r_ui_begin(G.fbw, G.fbh);
        if (env.underwater) r_ui_rect(0, 0, (float)G.fbw, (float)G.fbh, 0x1E50B43C);
        if (o->state == SHOT_TITLE) {
            title_frame(&shot_in);
        } else if (o->state == SHOT_INV) {
            r_ui_rect(0, 0, (float)G.fbw, (float)G.fbh, 0x00000080);
            shot_in.mouse_x = G.fbw * 0.68f;
            shot_in.mouse_y = G.fbh * 0.47f;
            draw_inventory_ui(&shot_in);
        } else if (o->state == SHOT_PICKER) {
            r_ui_rect(0, 0, (float)G.fbw, (float)G.fbh, 0x00000070);
            float u = G.ui;
            int cols = 7;
            int rows = (PICKER_N + cols - 1) / cols;
            float cell = 30 * u;
            float pw = cols * cell + 8 * u, ph = rows * cell + 22 * u;
            float px = (G.fbw - pw) / 2, py = (G.fbh - ph) / 2;
            r_ui_rect(px, py, pw, ph, 0x202028E8);
            rect_border(px, py, pw, ph, u, 0xA0A0A0FF);
            r_ui_text_sh(px + 6 * u, py + 4 * u, u * 1.1f, 0xFFFFFFFF, "SELECT BLOCK");
            for (int i = 0; i < PICKER_N; i++) {
                int cx2 = i % cols, cy2 = i / cols;
                r_ui_block_icon(px + 4 * u + cx2 * cell + 3 * u, py + 16 * u + cy2 * cell + 3 * u,
                                cell - 6 * u, PICKER_BLOCKS[i]);
            }
            draw_hotbar();
        } else {
            draw_crosshair();
            draw_hotbar();
            if (o->mode == MODE_SURVIVAL) { /* hearts drawn by draw_hotbar */ }
            draw_f3();
        }
        r_ui_flush();
    }

    glFinish();
    uint8_t *pxbuf = malloc((size_t)o->w * o->h * 4);
    if (!pxbuf) return 1;
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, o->w, o->h, GL_RGBA, GL_UNSIGNED_BYTE, pxbuf);
    bool ok = png_write_rgba(path, pxbuf, o->w, o->h, true);
    free(pxbuf);
    close_world(false);
    printf("screenshot %s: %s\n", path, ok ? "ok" : "FAILED");
    return ok ? 0 : 1;
}
