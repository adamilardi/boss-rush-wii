# Boss Rush Wii

A family co-op boss rush for the Nintendo Wii, played through the Homebrew Channel.
Up to 4 players point their Wii Remotes at the TV and shoot giant bosses together.
## Bosses

| Boss | Status |
| --- | --- |
| **Kraken Attack** - giant sea monster rising from a stormy ocean | playable |
| **Megajaw: Fountain Fury** - giant great white at the Unisphere in Flushing Meadows-Corona Park, Queens | playable |
| **Old Man Grindz: Dead Wheels** - zombie skate session at the Flushing Meadows skatepark, Queens | playable |
| **Mega Robot** - giant mechanical menace | COMING SOON |
| **Dragon King** - fantasy fire-breathing finale | COMING SOON |
| **BOSS RUSH** - every finished boss in order (Kraken, Megajaw, Old Man Grindz); team heals 30 HP between bosses | playable |

Pick one on the title screen with D-pad left/right. Each boss is a single source file
(see [Adding a boss](#adding-a-boss)).

Original game by Adam Ilardi. Since v0.4 the bosses, minions, projectiles, backgrounds, logo and icon are painted
2D cartoon sprites made with Grok Imagine (see [Art pipeline](#art-pipeline)). HUD, crosshairs, warning zones and
the tile font are still drawn in code so they stay crisp.

v0.5 adds an animation pass: extra key poses made with reference images, strip-deformed tentacles, tails and
upper bodies, anticipation, squash and stretch, hit-stop, new particles, rumble, and a spinning Unisphere. See
[docs/ANIMATION.md](docs/ANIMATION.md) for the research and choices. Clips: `docs/media/anim-*.mp4`.

![title](docs/screens/anim-title.png)
![kraken open beak](docs/screens/anim-kraken-open-beak.png)
![megajaw globe](docs/screens/anim-megajaw-breach.png)
![grindz launch](docs/screens/anim-grindz-launch.png)

Before/after the art upgrade: `docs/screens/art-before-*.png` vs `docs/screens/art-after-*.png`.

## Controls (Wii Remote, held pointing at the TV)

| Button | Action |
| --- | --- |
| Point | Move your crosshair (P1 blue, P2 red, P3 green, P4 yellow) |
| A | Join on the title screen. In a fight: shoot, or hold for auto-fire |
| B (hold, release) | Charge a big blast (about 0.8 s). It hits everything in a wide circle for 6x damage |
| D-pad left/right | Pick a boss on the title screen (Kraken, Megajaw, Old Man Grindz, Mega Robot, Dragon King, or BOSS RUSH = all finished bosses in order) |
| D-pad (no pointer) | If the sensor bar can't see your remote, the D-pad nudges the crosshair |
| + | Start (title), back to title (game over) |
| - | Pause / resume |
| HOME | Quit back to the Homebrew Channel (works on every screen) |

You need the sensor bar for pointing. Every player who wants in presses A on the title screen,
then anyone presses +.

## How the Kraken fight works

* The team shares one HP bar (TEAM, bottom left). The boss HP bar is at the top, with tick marks at the phase changes.
* **Eyes** are the big weak spot (they have a pulsing yellow ring). Each eye takes a set number of hits, then
  shuts for a few seconds and the boss takes bonus damage ("OUCH!").
* **Tentacle tips** (glowing green) are weak spots too. Before a tentacle attacks, it rears up, flashes red, and
  shows a red warning zone. A column with **!** means a slam is coming; a band with arrows means a sweep.
  Shoot the tip enough during the warning and you **BLOCK** the attack: the tentacle retreats and the boss takes big
  damage. After an attack lands, the tip lies there flashing **WEAK!** and takes double damage.
* **Ink blobs** shoot out of the beak and fly at the screen. Shoot them ("POP!") before they splat the team.
  A splat also smears ink over part of the screen for a moment.
* Phases: 1 (above 60%), 2 **ENRAGED** (60% and below, sweeps, ink volleys, double attacks), 3 **LAST STAND** (25% and below).
* Boss HP scales with player count. The results screen shows damage, accuracy, saves (blobs popped) and an MVP.
* Remotes rumble when the team gets hit.

## How the Megajaw fight works

The arena is a painted Unisphere: the steel globe with its three orbit rings, a round fountain pool, crowd barriers along
the bottom, trees on the left, the tennis stadium's white roof behind, and a bright blue sky. The fountain jets are
separate animated sprites.

* **Fin circling (can't be hit):** Megajaw swims around the pool with only its fin showing. Shots at the fin just go "TINK".
* **Breach:** a dotted red arc and a ring show where it will leap from and where it will land. Then it arcs across the
  screen, passing in front of the globe. While it's in the air:
  * the **eye** (yellow ring) and the **gills** (orange ring) are weak points;
  * the **mouth** (red ring, "x2") takes extra damage while it's open.
* **Bite lunge:** it lines up on one spot, with a big red circle, a shrinking yellow timing ring and jaws opening wider.
  Fill the **STOP IT!** meter with damage on its eye, gills or mouth before the jaws snap. If you do, it recoils and the
  boss takes big bonus damage. If not, **CHOMP** costs the team 24 HP.
* **Hammerheads:** they leap out of the pool and over the barriers in arcs. Shoot them in mid-air (2 hits, or one charged
  blast) for bonus boss damage. One that gets over the barrier costs a little team HP. Hammerheads with a blue ring
  **spit waterspouts** at the screen. Pop them ("POP!") like the Kraken's ink. A spout that lands splashes water over part
  of the screen.
* **Phases:** 1 (above 60%); 2 **FRENZY** (60% and below: faster leaps, more hammerheads, more bites); 3 **FEEDING FRENZY**
  (25% and below: double breaches, and the fountain throws red-marked geysers). Stay out of a geyser column and you won't be
  soaked. A soaked crosshair can't shoot for a moment. Aim away from the column before it erupts.
* Boss HP scales with player count, and the bite meter scales too.

## How the Old Man Grindz fight works

The arena is the Flushing Meadows skatepark: a wide light-gray concrete plaza with two ledge boxes (dark coping), a
4-step stair set with black handrails, a manual pad and a kicker, a long concrete bank across the back with bleacher
steps and rails on the left, then a black railing fence, big sycamores, lampposts and a partly cloudy sky.

* **The horde:** goofy (not gory) zombie riders roll in from the sides or drop in off the bank. Mostly old-timers: a
  grandpa on a longboard, a grandma on a red mobility-style kick scooter with a basket, a cardigan guy on a skateboard.
  Also adult men and women on skateboards and BMX bikes, and small, fast kid zombies on scooters. Each type has its own
  height, colors and ride. They grind the ledges and manual pad (sparks) and launch off the stairs and the kicker.
* **Knock them off:** shoot a rider and they tumble off their ride. Old-timers take 3 hits, adults 2, kids 1, and an
  **airborne rider (yellow ring) goes down in one hit** ("AIR KO!") for bonus boss damage. Every rider knocked off hurts
  the boss a little. A rider who reaches the front costs the team 3 HP.
* **Thrown skatecraft:** some riders throw their skateboard, BMX wheel or scooter handlebar spinning at the screen
  ("YEET!"). Pop it like the Kraken's ink.
* **Old Man Grindz** (white tuft, beard, glasses, red sweatband, maroon cardigan, a huge blue longboard with flames)
  cruises in front of the bank. Weak points: his **head** (yellow ring) and the board's two **wheels** (orange rings, with
  HP bars). Break a wheel and he **WOBBLE**s, stunned, for bonus damage; it grows back after a few seconds.
  * **Big board throw:** he lifts a giant spare board overhead while a red target marker closes in, then throws it
    ("HEADS UP!"). It takes several hits to shoot down and costs 12 HP if it lands. In phase 3 he throws two.
  * **Bank-launch slam:** he rolls up the bank and launches high over a flashing red landing zone. While he's in the air
    he takes **double damage**: fill the **BAIL HIM!** meter and he bails with a comedic spin and lies stunned (big bonus
    damage). If not, **SLAM** costs 16 HP.
  * **Skate sesh:** he whistles ("TWEEET!") and a pack of riders drops in off the bank.
* **Phases:** 1 (above 60%), 2 **GNARLY!** (60% and below: faster, more riders, more slams), 3 **DEAD MAN'S SESSION!**
  (25% and below: double board throws, bigger packs, more throwers).
* Boss HP, rider count and the bail meter scale with player count.

## Install on the Wii

1. Unzip `boss-rush-wii-sd.zip` onto the **root** of the SD card, so you end up with:
   ```
   SD:/apps/bossrush/boot.dol
   SD:/apps/bossrush/meta.xml
   SD:/apps/bossrush/icon.png
   ```
2. Put the card in the Wii, open the Homebrew Channel, and pick **Boss Rush**.
3. You can also send a fresh build over Wi-Fi with `wiiload boot.dol` while the Homebrew Channel is open
   (set `WIILOAD=tcp:<wii-ip>` first).

## Build

The toolchain is devkitPro (devkitPPC + libogc) plus GRRLIB, which is built from source.

```bash
# Debian/Ubuntu: devkitPro pacman
wget https://apt.devkitpro.org/install-devkitpro-pacman && sudo bash install-devkitpro-pacman
sudo dkp-pacman -S --needed wii-dev ppc-libpng ppc-freetype ppc-libjpeg-turbo libfat-ogc
export DEVKITPRO=/opt/devkitpro DEVKITPPC=/opt/devkitpro/devkitPPC

# GRRLIB (installs into $DEVKITPRO/portlibs/wii)
git clone https://github.com/GRRLIB/GRRLIB.git && sudo -E make -C GRRLIB/GRRLIB clean all install

# Game
python3 tools/make_assets.py      # only if you change the font generator (needs Pillow)
python3 tools/process_art.py      # only if you change art/src (needs Pillow, numpy, scipy)
tools/build.sh                    # -> dist/boot.dol, dist/boss-rush-demo.dol, ../boss-rush-wii-sd.zip
# or just: make            (-> boss-rush.dol)
```

Build flavors (via `EXTRA_CFLAGS`):

* default: the real game (`boot.dol`).
* `make EXTRA_CFLAGS=-DAUTOPLAY`: demo build. Two bot players join and fight by themselves. Used for emulator testing.
  `-DAUTOPLAY_BOSS=<index>` picks the boss (0 Kraken, 1 Megajaw, 2 Old Man Grindz, 5 = BOSS RUSH). `tools/build.sh`
  makes all four (`dist/boss-rush-demo.dol`, `-megajaw.dol`, `-grindz.dol`, `-rush.dol`).
* `make EXTRA_CFLAGS=-DINPUT_DEBUG`: shows raw Wii Remote button bits on the title screen.

### Testing in Dolphin (headless)

`tools/dolphin_test.sh <dol> <seconds> <interval> <out-prefix>` boots a .dol in Dolphin under Xvfb and saves
screenshots (needs `dolphin-emu`, `xvfb`, `imagemagick`). For real input, Dolphin's emulated Wii Remote can map
IR to the mouse cursor and buttons to mouse clicks, and you drive it with `xdotool`.
`tools/dolphin_clip.sh <dol> <start-secs> <clip-secs> <out.mp4>` records a short clip with ffmpeg.

### Balance simulator (no Wii or emulator needed)

`tools/sim.sh <boss index> <seeds> [bots]` compiles the game logic natively (tools/sim has stand-ins for libogc/GRRLIB),
runs the same autoplay bots at faster than real time, and prints win rate, fight time, team HP left, and how the team
got hurt. Example: `tools/sim.sh 1 100 2` is Megajaw with 2 bots over 100 random seeds. It matches Dolphin (the Kraken
takes about 36 s in both).

Note: pressing HOME inside Dolphin shows an "unknown instruction" error. That's expected when you boot a .dol
directly, because there is no Homebrew Channel to return to. On the real Wii, `exit(0)` goes back to the HBC.

## Code layout

```
source/
  main.c         video/input setup, screen state machine (title, intro, fight, defeat, win, game over), HUD, menus
  game.h         shared types + the BossDef interface
  game.c         systems every boss shares: shots, enemy projectiles, particles, popups, ink splats, damage
  gfx.c/.h       drawing helpers (text, gradients, thick lines, rings, bars)
  art.c/.h       sprite atlases + backgrounds: per-boss texture loading, sprite/ribbon/silhouette drawing
  art_gen.h      generated by tools/process_art.py: sprite table (atlas rect, origin, pixels per unit)
  bosses.c       BOSS_TABLE: boss order for boss-select and BOSS RUSH
  boss_kraken.c  the Kraken
  boss_megajaw.c Megajaw: Fountain Fury (also owns the hammerhead minions and geysers)
  boss_grindz.c  Old Man Grindz: Dead Wheels (owns the zombie riders, skatepark obstacles and thrown-item art)
data/font.png    generated tile font (tools/make_assets.py)
data/atlas_*.png sprite atlases, data/bg_*.jpg painted 640x480 backgrounds (tools/process_art.py)
art/src          raw Grok Imagine renders on flat chroma backgrounds (the source of every sprite)
sd/apps/bossrush meta.xml + icon.png for the Homebrew Channel (boot.dol is copied in by tools/build.sh)
```

## Adding a boss

1. Create `source/boss_robot.c` and fill in a `BossDef`:
   ```c
   const BossDef BOSS_MEGA_ROBOT = {
       .name = "MEGA ROBOT", .tagline = "Giant mechanical menace", .implemented = 1,
       .base_hp = 400, .hp_per_extra_player = 180,
       .init = robot_init,           // reset your static state
       .update = robot_update,       // animate + attack; also runs while g->boss_dead (death animation)
       .draw_back = robot_draw_back, // arena background
       .draw_boss = robot_draw_boss, // body
       .draw_front = robot_draw_front, // foreground + limbs in front + attack warnings
       .shoot = robot_shoot,         // return HIT_WEAK / HIT_ARMOR / HIT_NONE
       .demo_target = robot_target,  // optional, for the AUTOPLAY demo
   };
   ```
2. In `bosses.c`, delete the placeholder `BOSS_MEGA_ROBOT`, add `extern const BossDef BOSS_MEGA_ROBOT;`,
   and leave it in `BOSS_TABLE`. (`boss_megajaw.c` is a worked example that adds its own minions and hazards.) The Makefile picks up every `.c` file in `source/` on its own.
3. Use the shared helpers instead of writing your own:
   * `game_damage_boss(g, player, amount, x, y)`: call it from `shoot()` when a weak point is hit. It handles HP, popups, credit, and death.
   * `game_spawn_proj(g, sx, sy, tx, ty, speed, arc, radius, hp, dmg, color)`: something that flies at the screen and
     hurts the team when it arrives unless someone shoots it. Fireballs, missiles, and so on.
   * `game_damage_team(...)` for melee hits, plus `game_particles`, `game_popup`, `game_banner`, `game_shake`, and `game_nearest_player`.
   * `boss_hp_frac(g)` tells you which phase you're in.

The game owns players, shots, projectiles, the HP bars, phase banners, results, and BOSS RUSH sequencing.
In BOSS RUSH the team heals 30 between bosses. A spawned projectile can carry a custom "landed" splash color: set `p->splat` on the `Proj` returned by
`game_spawn_proj` (Megajaw uses water; 0 keeps the dark Kraken ink). To draw a projectile your own way (Grindz's spinning
boards, wheels and handlebars), set `p->kind` to a nonzero value and give your `BossDef` a `.draw_proj` function. The game
still draws the red "about to land" ring and handles hits.

## How the art and animation were made

Boss Rush was built by an AI assistant (Grok Bot), working with Adam Ilardi, who directed the game.

- **Art:** every boss, rider, projectile and background was generated with Grok Imagine. Each subject was rendered on a flat chroma-key background with one shared style prompt so everything matches. `tools/process_art.py` then cuts each sprite out, cleans the edges, scales it to its in-game size and packs per-boss texture atlases. The arenas are based on real places: the Unisphere and the skatepark in Flushing Meadows–Corona Park, Queens. The raw renders live in `art/src/`.
- **Extra poses:** new poses (open beak, bite, throw, launch, rider push, air and wipeout) were generated from the approved base sprite as a reference, changing one pose at a time. That's the usual indie approach for keeping AI characters on-model.
- **Animation in code:** the Wii has no Spine or DragonBones runtime, so part rigging is done by hand in `source/art.c`. Sprites are sliced into strips and bent for tentacle sway, tail wiggle and beard and cardigan sway, with follow-through and easing.
- **Game feel:** every boss attack has a wind-up, launches and landings squash and stretch, big hits freeze the action for 40–120 ms (crosshairs keep moving and inputs are buffered), and there are particles, rumble, screen shake and HP bars that drain smoothly.
- **Wii budget:** 16-bit textures are loaded per boss, with peak texture memory around 3.6 MB. Making full frame-by-frame cycles from AI video was ruled out for memory.

The research behind these choices, with sources, is in [`docs/ANIMATION.md`](docs/ANIMATION.md).

## Art pipeline

1. Each subject is generated with Grok Imagine on a flat chroma background (green, magenta, cyan or yellow, whichever
   the subject doesn't use) and saved untouched in `art/src/`. Backgrounds are generated at 4:3 or 16:9.
2. `tools/process_art.py` keys the background out (color distance from the border median), removes speckles,
   despills the fringe, splits sheets into items, crops, downscales and packs each group into an atlas whose sides are
   multiples of 4/8. It also writes `source/art_gen.h` (one `SpriteDef` per sprite: atlas rect, origin, and
   pixels per game unit), crops the backgrounds to 640x480 JPEGs, builds `sd/apps/bossrush/icon.png`, and writes
   previews to `art/preview/`.
3. Each sprite's origin and scale are set in game units so it lines up with the existing hitboxes (e.g. the Kraken body
   is 240 units wide, Megajaw is 280 units nose-to-tail, riders are 84 units tall).

Animation frames (v0.5): extra poses (`kraken_open`, `shark_bite`, `shark_thrash`, `hammer_leap`, `grindz_throw`,
`grindz_launch`, `rider_*_poses`) are generated with the matching v0.4 render as a reference image. The script anchors
them to the same weak-point marks so hitboxes don't move. Pose sheets get a shadow key, and the leap's splash is erased
and reused as the `SPLASH` effect. The Unisphere is painted out of the Megajaw background (`bg_megajaw_noglobe.jpg`),
and `globe_map.jpg` becomes `data/globe_map.png`, an equirectangular map that `art_globe()` wraps on a lit sphere.

Textures are repacked to 16-bit when loaded (RGB5A3 for sprites, RGB565 for backgrounds), which halves memory.

Memory: the common atlas (projectiles, splats, sparks, jets, logo) and the Kraken/title background stay loaded.
Each boss's atlas and background are loaded in its `init` (`art_load_boss`), which frees the other bosses' textures
first, so at most about 3.6 MB of textures is resident (demo builds print TEX/free MEM1/MEM2 in the top-left).

Drawing API (`art.h`): `spr()` (scale, flip, rotate, tint), `spr_xy()` (separate x/y scale), `spr_sil()` (flat-color
silhouette for hit flashes and telegraph tints), `spr_box()` (stretch into a rectangle), `spr_ribbon()` (bends a strip
sprite along a polyline, used for tentacles), `spr_wave()` (cutout-style strip deformation for tails and upper bodies;
a smoothstep weight keeps the anchored part still), `art_globe()` and `art_bg()`. Game feel helpers in `game.c`:
`game_hitstop()` (freezes the fight, capped and rate-limited, mirrored in the sim), `game_rumble()`, `game_fx()`
(pop-and-fade effect sprites), `game_particles_k()` and `game_spray()`.

## Tuning

Old Man Grindz's numbers are at the top of `boss_grindz.c`: rider types (height, colors, ride, hits, speed) and spawn
weights, obstacle footprints, per-phase attack interval, throw telegraph, slam hang time, rider rate/cap, thrower chance,
item speed and skate-sesh size, plus `DMG_*`, `SLAM_NEED_*` and the weak-point damages. With 2 accurate bots he takes
about 42 s and leaves roughly 55 HP on average (`tools/sim.sh 2 200 2`).

Megajaw's numbers are at the top of `boss_megajaw.c`: per-phase circle/telegraph/breach/bite times, hammerhead rate and
cap, spit chance and spout speed, `DMG_BITE`, `BITE_NEED_*`, the weak-point damages and `HAM_KILL_DMG`. Use `tools/sim.sh`
to check the effect. With 2 accurate bots Megajaw takes about 40 s and leaves roughly 68 HP on average.

The Kraken's numbers are at the top of `boss_kraken.c`: attack interval, telegraph time, ink volley size and speed
per phase, tip HP, and `DMG_SLAM` / `DMG_SWEEP` / `DMG_INK`. Boss HP is in the `BossDef`, and team HP is
`TEAM_HP_MAX` in `game.h`. In Dolphin, two accurate bots beat the Kraken in about 35 s with roughly half the team HP
left, so a real family will take longer.

## Known gaps

* No sound or music yet.
* Only tested in Dolphin, not yet on real hardware with real Wii Remotes and a sensor bar.
* Animation uses key poses plus code deformation, not full frame-by-frame cycles, so a pose change can pop
  (e.g. rider cruise to push). The AI pose sheets are close to the base sprites but not identical. 16-bit textures can
  band slightly on gradients. No difficulty select. No widescreen mode (renders 4:3, 640x480).
