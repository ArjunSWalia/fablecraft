// Headless self tests (no GL). Run with: ./fablecraft --selftest
#include "game.h"
#include "world.h"
#include "player.h"
#include "items.h"
#include "entity.h"
#include "noise.h"
#include "mathx.h"
#include "util.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails = 0;
#define CHECK(cond, ...) do { \
    if (!(cond)) { printf("FAIL %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); fails++; } \
} while (0)

static void test_noise(void) {
    float mn = 99, mx = -99;
    for (int i = 0; i < 2000; i++) {
        float x = (float)(i * 37 % 977) * 0.13f, y = (float)(i * 91 % 711) * 0.17f;
        float a = fbm2(x, y, 4, 42);
        float b = fbm2(x, y, 4, 42);
        CHECK(a == b, "fbm2 determinism");
        if (a < mn) mn = a;
        if (a > mx) mx = a;
        float c = fbm3(x, y, x + y, 3, 42);
        CHECK(c > -1.5f && c < 1.5f, "fbm3 range %f", (double)c);
    }
    CHECK(mn > -1.5f && mx < 1.5f, "fbm2 range [%f, %f]", (double)mn, (double)mx);
    CHECK(mx - mn > 0.5f, "fbm2 variance too small [%f, %f]", (double)mn, (double)mx);
}

static void test_gen(void) {
    World w;
    world_init(&w, 1337, NULL);
    static Chunk a, b;
    memset(&a, 0, sizeof a); memset(&b, 0, sizeof b);
    a.cx = b.cx = 3; a.cz = b.cz = -2;
    double t0 = time_now();
    gen_chunk(&w, &a);
    double gen_ms = (time_now() - t0) * 1000;
    gen_chunk(&w, &b);
    CHECK(memcmp(a.blocks, b.blocks, CHUNK_VOL) == 0, "gen determinism");
    for (int z = 0; z < 16; z++)
        for (int x = 0; x < 16; x++)
            CHECK(a.blocks[CIDX(x, 0, z)] == B_BEDROCK, "bedrock at y0");
    int nonair = 0;
    for (int i = 0; i < CHUNK_VOL; i++) nonair += a.blocks[i] != B_AIR;
    CHECK(nonair > CHUNK_VOL / 10, "chunk mostly empty (%d non-air)", nonair);
    printf("  gen: %.2f ms/chunk\n", gen_ms);
}

static void test_world_light(void) {
    World w;
    world_init(&w, 1337, NULL);
    double t0 = time_now();
    for (int cz = -2; cz <= 2; cz++)
        for (int cx = -2; cx <= 2; cx++)
            world_ensure_chunk(&w, cx, cz);
    printf("  ensure+light: %.2f ms/chunk avg (5x5 load)\n", (time_now() - t0) * 1000 / 25);

    int h = gen_surface_height(w.seed, 5, 7);
    CHECK(light_sky(world_light_at(&w, 5, h + 1, 7)) == 15,
          "sky=15 above surface, got %d", light_sky(world_light_at(&w, 5, h + 1, 7)));

    // some deep cave air cell should be fully dark
    bool found_dark = false, found_cave = false;
    int cave_cells = 0, under_cells = 0;
    for (int x = -30; x <= 30; x += 2)
        for (int z = -30; z <= 30; z += 2) {
            int hh = gen_surface_height(w.seed, x, z);
            for (int y = 5; y < hh - 6; y++) {
                under_cells++;
                if (world_block(&w, x, y, z) == B_AIR) {
                    cave_cells++;
                    found_cave = true;
                    if (light_sky(world_light_at(&w, x, y, z)) == 0) found_dark = true;
                }
            }
        }
    CHECK(found_cave, "no caves found");
    CHECK(found_dark, "no dark cave cell found");
    printf("  cave air below surface: %.1f%%\n", 100.0 * cave_cells / (under_cells ? under_cells : 1));

    // glowstone block light: carve a tunnel, place emitter, verify falloff
    for (int x = 2; x <= 6; x++) world_set_block(&w, x, 20, 2, B_AIR);
    world_set_block(&w, 2, 20, 2, B_GLOWSTONE);
    CHECK(light_blk(world_light_at(&w, 4, 20, 2)) == 12,
          "glowstone falloff: want 12 got %d", light_blk(world_light_at(&w, 4, 20, 2)));
    double t1 = time_now();
    world_set_block(&w, 2, 20, 2, B_STONE);
    printf("  set_block+relight: %.2f ms\n", (time_now() - t1) * 1000);
    CHECK(light_blk(world_light_at(&w, 4, 20, 2)) == 0,
          "light removed, got %d", light_blk(world_light_at(&w, 4, 20, 2)));

    // sky occlusion: slab over open column shades the cells below
    int sx = 9, sz = 9;
    int sh = gen_surface_height(w.seed, sx, sz);
    if (sh < CHUNK_Y - 16) {
        world_set_block(&w, sx, sh + 10, sz, B_STONE);
        int below = light_sky(world_light_at(&w, sx, sh + 5, sz));
        CHECK(below < 15 && below >= 13, "under-slab sky light: got %d", below);
    }

    // raycast straight down hits the surface with an upward normal
    RayHit r = world_raycast(&w, 8.5f, 100.0f, 8.5f, 0, -1, 0, 120.0f);
    CHECK(r.hit, "down raycast hit");
    if (r.hit) {
        CHECK(r.ny == 1, "down raycast normal up, got %d", r.ny);
        CHECK(BLOCKS[r.block].solid, "raycast hit solid");
        CHECK(!BLOCKS[world_block(&w, r.x, r.y + 1, r.z)].solid, "cell above hit is non-solid");
    }
    // miss case
    RayHit r2 = world_raycast(&w, 8.5f, 200.0f, 8.5f, 0, 1, 0, 50.0f);
    CHECK(!r2.hit, "up raycast from sky misses");

    world_destroy(&w);
}

static void test_save_load(void) {
    const char *dir = "/tmp/fc_selftest_world";
    char cmd[256];
    snprintf(cmd, sizeof cmd, "rm -rf %s", dir);
    system(cmd);

    static uint8_t snapshot[CHUNK_VOL];
    {
        World w;
        world_init(&w, 777, dir);
        world_ensure_chunk(&w, 0, 0);
        world_set_block(&w, 1, 30, 1, B_GLOWSTONE);
        world_set_block(&w, 2, 31, 3, B_PLANKS);
        world_set_block(&w, 5, 60, 5, B_AIR);
        Chunk *c = world_chunk(&w, 0, 0);
        memcpy(snapshot, c->blocks, CHUNK_VOL);
        world_save_modified(&w);
        world_destroy(&w);
    }
    {
        World w;
        world_init(&w, 777, dir);
        Chunk *c = world_ensure_chunk(&w, 0, 0);
        CHECK(memcmp(snapshot, c->blocks, CHUNK_VOL) == 0, "save/load roundtrip");
        CHECK(world_block(&w, 1, 30, 1) == B_GLOWSTONE, "saved edit present");
        world_destroy(&w);
    }
}

static void test_spawn(void) {
    double sx, sy, sz;
    gen_find_spawn(1337, &sx, &sy, &sz);
    CHECK(sy > SEA_LEVEL && sy < 95, "spawn height %f", sy);
    int h = gen_surface_height(1337, floorid(sx), floorid(sz));
    CHECK(fabs(sy - (h + 1.05)) < 0.01, "spawn sits on surface");
}

static void test_png(void) {
    uint8_t img[16 * 16 * 4];
    for (int i = 0; i < 16 * 16; i++) {
        img[i * 4 + 0] = (uint8_t)i;
        img[i * 4 + 1] = (uint8_t)(i * 3);
        img[i * 4 + 2] = (uint8_t)(255 - i);
        img[i * 4 + 3] = 255;
    }
    const char *tmp = "/tmp/fablecraft_selftest.png";
    CHECK(png_write_rgba(tmp, img, 16, 16, false), "png write");
    size_t n = 0;
    uint8_t *back = file_read(tmp, &n);
    CHECK(back && n > 50 && back[1] == 'P' && back[2] == 'N' && back[3] == 'G', "png readback");
    free(back);
}

static void test_player_physics(void) {
    World w;
    world_init(&w, 1337, NULL);
    for (int cz = -2; cz <= 2; cz++)
        for (int cx = -2; cx <= 2; cx++)
            world_ensure_chunk(&w, cx, cz);

    // flat stone strip high in the air: x 4..6, y 99, z 0..10
    for (int z = 0; z <= 10; z++)
        for (int x = 4; x <= 6; x++)
            world_set_block(&w, x, 99, z, B_STONE);

    Player p;
    player_init(&p, MODE_SURVIVAL);
    p.x = 5.5; p.y = 108.0; p.z = 5.5;

    // falls and lands on the platform
    MoveIn mv = {0};
    float fell = 0;
    for (int i = 0; i < 60 * 5; i++) {
        float f = player_step(&p, &w, &mv, 1.0f / 60.0f);
        if (f > fell) fell = f;
    }
    CHECK(p.on_ground, "lands on platform");
    CHECK(!isnan(p.x) && !isnan(p.y) && !isnan(p.z), "no NaN");
    CHECK(fabs(p.y - 100.0) < 0.08, "rests on platform top, y=%.3f", p.y);
    CHECK(fell > 7.0f && fell < 9.0f, "fall distance %.2f", (double)fell);

    // jump height
    mv.jump = true;
    double y0 = p.y, maxy = p.y;
    for (int i = 0; i < 50; i++) {
        player_step(&p, &w, &mv, 1.0f / 60.0f);
        if (p.y > maxy) maxy = p.y;
    }
    CHECK(maxy - y0 > 0.9 && maxy - y0 < 1.6, "jump height %.2f", maxy - y0);
    mv.jump = false;
    for (int i = 0; i < 60; i++) player_step(&p, &w, &mv, 1.0f / 60.0f);

    // walk forward (yaw 0 faces -z)
    p.x = 5.5; p.z = 9.5; p.yaw = 0;
    mv.mz = 1;
    for (int i = 0; i < 90; i++) player_step(&p, &w, &mv, 1.0f / 60.0f);
    CHECK(p.z < 6.0, "walked forward, z=%.2f", p.z);
    CHECK(p.on_ground, "still grounded while walking");

    // inventory stacking
    Player q;
    player_init(&q, MODE_SURVIVAL);
    for (int i = 0; i < 70; i++) player_inv_add(&q, B_DIRT, 1);
    CHECK(q.inv[0].type == B_DIRT && q.inv[0].count == 64, "first stack 64");
    CHECK(q.inv[1].type == B_DIRT && q.inv[1].count == 6, "overflow 6");
    for (int i = 0; i < 6; i++) CHECK(player_inv_consume(&q, 1), "consume");
    CHECK(!player_inv_consume(&q, 1), "consume from empty fails");
    CHECK(q.inv[1].type == 0, "slot cleared");

    world_destroy(&w);
}

static void test_items_crafting(void) {
    // recipe table sanity
    for (int i = 0; i < N_RECIPES; i++) {
        const Recipe *r = &RECIPES[i];
        CHECK(IS_BLOCK_ID(r->out) || IS_ITEM_ID(r->out), "recipe %d out id", i);
        CHECK(r->out_n >= 1, "recipe %d out count", i);
        CHECK(r->in[0].id != 0, "recipe %d has ingredients", i);
        for (int k = 0; k < 3 && r->in[k].id; k++)
            CHECK(IS_BLOCK_ID(r->in[k].id) || IS_ITEM_ID(r->in[k].id), "recipe %d ing id", i);
    }
    // every item has info and a sprite
    for (int id = I_FIRST; id < I_END; id++) {
        const ItemInfo *it = item_info((uint16_t)id);
        CHECK(it && it->name && it->sprite > 0, "item %d info", id);
    }
    // mining gates
    CHECK(mine_drops(0, B_DIRT), "dirt drops by hand");
    CHECK(!mine_drops(0, B_STONE), "stone needs a pick");
    CHECK(mine_drops(I_PICK_WOOD, B_STONE), "wood pick mines stone");
    CHECK(!mine_drops(I_PICK_WOOD, B_IRON_ORE), "iron ore needs stone pick");
    CHECK(mine_drops(I_PICK_STONE, B_IRON_ORE), "stone pick mines iron");
    CHECK(!mine_drops(I_PICK_STONE, B_DIAMOND_ORE), "diamond needs iron pick");
    CHECK(mine_drops(I_PICK_IRON, B_DIAMOND_ORE), "iron pick mines diamond");
    CHECK(mine_multiplier(I_PICK_STONE, B_STONE) > 3.0f, "pick speeds stone");
    CHECK(mine_multiplier(I_AXE_STONE, B_STONE) == 1.0f, "axe doesn't speed stone");
    CHECK(mine_multiplier(I_AXE_IRON, B_LOG) > 5.0f, "axe speeds logs");
    // crafting consume math via player inventory helpers
    Player q;
    player_init(&q, MODE_SURVIVAL);
    player_inv_add(&q, B_PLANKS, 3);
    player_inv_add(&q, I_STICK, 2);
    CHECK(player_inv_count(&q, B_PLANKS) == 3, "count planks");
    player_inv_take(&q, B_PLANKS, 3);
    player_inv_take(&q, I_STICK, 2);
    player_inv_add(&q, I_PICK_WOOD, 1);
    CHECK(player_inv_count(&q, B_PLANKS) == 0, "planks consumed");
    CHECK(q.inv[0].type == I_PICK_WOOD && q.inv[0].dur == 60, "tool with durability");
}

static void test_entities(void) {
    World w;
    world_init(&w, 1337, NULL);
    for (int cz = -2; cz <= 2; cz++)
        for (int cx = -2; cx <= 2; cx++)
            world_ensure_chunk(&w, cx, cz);
    // wide platform high in the sky
    for (int z = -8; z <= 8; z++)
        for (int x = -8; x <= 8; x++)
            world_set_block(&w, x, 99, z, B_STONE);

    EntCtx ctx = {0};
    ctx.w = &w;
    ctx.px = 0.5; ctx.py = 100.0; ctx.pz = 7.5;
    ctx.player_alive = true;
    ctx.daylight = 0;

    // pig: falls onto platform, wanders without NaN
    Entity pig;
    entity_init(&pig, E_PIG, 0.5, 104, 0.5);
    for (int i = 0; i < 60 * 5; i++) entity_tick(&pig, &ctx, 1.0f / 60.0f);
    CHECK(pig.active, "pig alive");
    CHECK(!isnan(pig.x) && !isnan(pig.y) && !isnan(pig.z), "pig no NaN");
    CHECK(pig.y > 60, "pig stayed up (y=%.1f)", pig.y);

    // zombie chases the player in darkness
    Entity z;
    entity_init(&z, E_ZOMBIE, 0.5, 100.1, -6.5);
    float d0 = (float)fabs(z.z - ctx.pz);
    for (int i = 0; i < 60 * 3; i++) entity_tick(&z, &ctx, 1.0f / 60.0f);
    float d1 = (float)fabs(z.z - ctx.pz);
    CHECK(d1 < d0 - 2, "zombie chased player (%.1f -> %.1f)", d0, d1);
    CHECK(ctx.player_damage > 0 || d1 > 1.0f, "zombie attacks when close");

    // creeper fuse triggers an explosion event when next to the player
    Entity c;
    entity_init(&c, E_CREEPER, 0.5, 100.1, 6.0);
    EntCtx cctx = ctx;
    for (int i = 0; i < 60 * 4 && !cctx.exploded; i++) entity_tick(&c, &cctx, 1.0f / 60.0f);
    CHECK(cctx.exploded, "creeper exploded");

    // explosion carves blocks
    int before = 0, after = 0;
    for (int x = -3; x <= 3; x++)
        for (int y = 97; y <= 99; y++)
            before += BLOCKS[world_block(&w, x, y, 0)].solid ? 1 : 0;
    world_explode(&w, 0.5f, 99.5f, 0.5f, 3.0f);
    for (int x = -3; x <= 3; x++)
        for (int y = 97; y <= 99; y++)
            after += BLOCKS[world_block(&w, x, y, 0)].solid ? 1 : 0;
    CHECK(after < before, "explosion removed blocks (%d -> %d)", before, after);

    // drop falls and rests
    Entity dr;
    entity_init(&dr, E_DROP, 4.5, 103, 4.5);
    dr.item = B_DIRT; dr.item_n = 1;
    EntCtx dctx = ctx;
    dctx.px = 40; dctx.pz = 40;   // player far: no magnet
    for (int i = 0; i < 60 * 3; i++) entity_tick(&dr, &dctx, 1.0f / 60.0f);
    CHECK(dr.active && dr.on_ground, "drop landed");

    // mesh building produces sane output for every kind
    static float buf[ENT_MAX_FLOATS];
    Entity probe;
    for (int k = 0; k < E_KIND_COUNT; k++) {
        entity_init(&probe, (uint8_t)k, 0.5, 100.5, 0.5);
        probe.item = B_STONE;
        int n = entity_build_mesh(&probe, &w, buf);
        CHECK(n > 0 && n <= ENT_MAX_FLOATS && n % 8 == 0, "mesh kind %d floats %d", k, n);
        bool ok = true;
        for (int i = 0; i < n; i++) if (isnan(buf[i])) ok = false;
        CHECK(ok, "mesh kind %d no NaN", k);
    }
    world_destroy(&w);
}

int game_run_selftest(void) {
    printf("[noise]\n");      test_noise();
    printf("[worldgen]\n");   test_gen();
    printf("[light/ray]\n");  test_world_light();
    printf("[save/load]\n");  test_save_load();
    printf("[spawn]\n");      test_spawn();
    printf("[png]\n");        test_png();
    printf("[player]\n");     test_player_physics();
    printf("[items]\n");      test_items_crafting();
    printf("[entities]\n");   test_entities();
    printf(fails ? "SELFTEST FAILED (%d)\n" : "SELFTEST OK\n", fails);
    return fails ? 1 : 0;
}
