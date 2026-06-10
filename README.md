# FableCraft

A Minecraft-style voxel sandbox written from scratch in C — native macOS app, zero
external dependencies. Everything (textures, font, mob skins, sounds, terrain) is
generated procedurally in code; there are no asset files.

![](docs/vista.png)
![](docs/torches.png)

## Build & run

Requires only Xcode Command Line Tools (`xcode-select --install` if you don't have them).

```sh
make        # builds ./fablecraft
make run    # build + play
```

## What's in the box

**World**
- Infinite procedurally generated terrain: plains, forests, beaches, oceans,
  snow-capped mountains, cave networks, ore veins (coal/iron/gold/diamond), bedrock
- Block lighting engine: sunlight propagation (dark caves!), torches and glowstone
  as real light sources, smooth per-vertex lighting with ambient occlusion
- Day/night cycle (12 min) with sun, moon, stars, sunsets, drifting clouds
- Water with waves, underwater fog, swimming and drowning
- World saving: autosave + Continue World (`./saves/world/`); mobs are saved too

**Mobs**
- Pigs and sheep wander the surface, flee when hurt, and drop porkchops/wool
- Zombies chase you at night and underground, and burn in the morning sun
- Creepers stalk you, hiss, swell... and blow real craters in the terrain
- Animated boxy models (walking legs, turning heads, raised zombie arms),
  hurt flashes, knockback, smoke poofs, procedural mob voices

**Items & crafting**
- Mining drops floating item pickups that magnet to you
- 36-slot inventory (`E`): click to move/merge/split stacks, with tooltips
- Recipe panel: planks, sticks, torches, picks/axes/shovels/swords in wood,
  stone, iron and diamond tiers, plus glass, bricks, metal blocks and more
- Tool tiers gate ore drops (stone pick for iron, iron pick for diamond...);
  proper tools mine much faster; tools have durability bars
- No furnace: ores drop their ingots directly (simplification)
- Food: porkchops and apples heal you (right-click to eat)

**Feel**
- First-person hand: bare arm, held blocks as mini-cubes, tools as 3D-extruded
  sprites; swing animation on mining/placing/attacking, equip raise, walk bob
- Survival mode: hearts, fall/drowning/void/mob damage, regeneration, death screen
- Creative mode: flight, instant mining, infinite blocks, block picker
- Block-break particles, crack overlay while mining, synthesized sound effects

## Controls

| Input | Action |
| --- | --- |
| Mouse | Look (click the window to capture the mouse, Esc to release) |
| `W A S D` | Move |
| `Space` | Jump / swim up / fly up |
| `Shift` | Sneak (with edge guard) / fly down |
| `Ctrl` (or double-tap `W`) | Sprint |
| Left click | Mine block / attack mob |
| Right click | Place block / eat food |
| Middle click | Pick targeted block (creative) |
| `1`–`9` / scroll | Select hotbar slot |
| `E` | Inventory & crafting (survival) / block picker (creative) |
| `F` or double-tap `Space` | Toggle flight (creative) |
| `-` / `=` | View distance down / up |
| `M` | Mute sound |
| `F1` | Help overlay |
| `F3` | Debug overlay (fps, position, light, entities, ...) |
| `Esc` | Pause menu (switch mode, save & quit) |
| `Cmd-Q` | Quit (saves) |

Getting started in survival: punch a tree for logs, craft planks → sticks →
wooden pickaxe, mine stone for stone tools, find coal for torches, then dig for
iron and diamonds. Watch your back at night.

## Developer tools

```sh
./fablecraft --selftest          # headless test suite (worldgen, lighting, physics,
                                 #  crafting, entities, saves)
./fablecraft --smoke 10          # auto-plays a throwaway world for 10 s, prints fps
./fablecraft --screenshot out.png --seed 1337 --pos 8 95 8 --look 40 -20 --time 0.25
                                 # offscreen renders; also --find-cave, --underwater,
                                 #  --find-peak, --mobs, --demo, --give, --swing F,
                                 #  --state title|picker|inventory, --mode survival
./fablecraft --help              # all flags
```

## Architecture

```
src/
  platform.m   Cocoa window, GL 4.1 core context, input, offscreen CGL for screenshots
  game.c       state machine, HUD, menus, chunk streaming, survival systems,
               entity orchestration (combat/spawning/explosions), persistence
  world.c      chunk hashmap, area-based sky+block light BFS, voxel raycast,
               explosions, RLE chunk persistence
  worldgen.c   layered Perlin terrain, biome surface rules, caves, ores, trees
  entity.c     mob physics/AI (wander/flee/chase/fuse), animated box models, drops
  player.c     AABB collision physics, swim/fly/sneak/sprint, 36-slot inventory
  items.c      item/tool definitions, mining tiers & speeds, recipe table
  mesher.c     chunk meshes with smooth light + ambient occlusion, torch geometry
  render.c     GLSL programs (world/sky/clouds/lines/UI), chunk VBOs, entity pass,
               frustum culling, UI/text batcher
  viewmodel.c  first-person arm/held-item rendering and animations
  textures.c   procedural tile atlas, item sprites, mob skins, bitmap font, clouds
  sound.c      AudioQueue with synthesized voices (dig/place/hurt/mobs/explosions)
  selftest.c   headless test suite
```

World format: `saves/world/meta.dat` (player/seed/mode/time/inventory),
`entities.dat` (live mobs), and `c.X.Z.dat` run-length-encoded chunk files —
only chunks you've modified are stored; the rest regenerate from the seed.

## Known limitations

- Singleplayer only (by design); no redstone (by design); no furnace (ores drop
  ingots directly)
- Water is static (no flow simulation)
- Mobs path by walking straight and hopping; they don't route around walls
- World height is 128 blocks; horizontal extent is unbounded
- macOS only (OpenGL via Cocoa; tested on Apple Silicon, macOS 15)
