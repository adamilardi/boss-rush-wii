# Boss Rush Wii

A family co-op boss rush for the Nintendo Wii, played through the Homebrew Channel.
Up to 4 players point their Wii Remotes at the TV and shoot giant bosses together.
## Bosses

| Boss | Status |
| --- | --- |
| **Kraken Attack** - giant sea monster rising from a stormy ocean | playable |
| **Megajaw: Fountain Fury** - giant great white at the Unisphere in Flushing Meadows-Corona Park, Queens | playable |
| **Old Man Grindz: Dead Wheels** - zombie skate session at the Flushing Meadows skatepark, Queens | playable |
| **Mega Robot: Street Sweep** - a rail-shooter drive that stops at the pier, the Unisphere and the skatepark to shoot the thugs, ending in a giant robot street fight | playable |
| **Corona Park Crawl** - fight on the move from Meadow Lake through Queens Zoo and the New York Hall of Science to Megajaw at the Unisphere | playable |
| **Pizza Panic** - play as bakers, defeat runaway pizzas for food, then face Jumbo Pepperoni | playable |
| **Bagel Invasion** - Forest Hills, Queens NYC deli rescue: fight aliens on Austin Street while sparing civilians, rescue the deli owners, order any bagel, battle the giant poisoned bagel (attacks depend on your order!), and defeat the Independence Day alien mothership | playable |
| **Hunts Point Grouch** - Oscar the Grouch at the Hunts Point Terminal Produce Market in the Bronx, flinging tomatoes, corn, broccoli, carrots, eggplants, cabbages, pineapples, and giant watermelons from his trash can | playable |
| **BOSS RUSH** - every boss in the order above, with 30 team HP restored between bosses | playable |

Pick one on the title screen with D-pad left/right. Each encounter has a boss definition
(see [Adding a boss](#adding-a-boss)).

Original game by Adam Ilardi. Since v0.4 the bosses, minions, projectiles, backgrounds, logo and icon are painted
2D cartoon sprites made with Grok Imagine (see [Art pipeline](#art-pipeline)). HUD, crosshairs, warning zones and
the tile font are still drawn in code so they stay crisp.

v0.5 adds an animation pass: extra key poses made with reference images, strip-deformed tentacles, tails and
upper bodies, anticipation, squash and stretch, hit-stop, new particles, rumble, and a spinning Unisphere. See
[docs/ANIMATION.md](docs/ANIMATION.md) for the research and choices. Clips: `docs/media/anim-*.mp4`.

A later polish pass adds UI sounds (menu tick, join chirp, fight-start fanfare, pause blip, charge-ready
ding), a title backdrop that previews the selected boss with a popping select panel and player slots, a
low-team-HP red edge warning, phase markers on the boss bar, damage numbers that pop and settle, and a
results screen that slides in with team totals, an S-to-D rank, confetti, and a boxed pause panel.

The 1.0 release adds the mega laser (button **1**: a BFG-style beam with limited shots that refill at boss
phase changes), an attract demo that starts after 25 idle seconds on the title (two bots play the selected
boss; press any button to take over), repainted Corona Park stop backdrops from real reference photos with
projected cover, a pause menu that can restart the boss or go back to title, a calm-mode toggle
(button **2** while paused: less flashing, shake, and hit-stop), and best clear times and ranks saved to
`sd:/bossrush/save.txt` and shown on the title screen.

![title](docs/screens/anim-title.png)
![kraken open beak](docs/screens/anim-kraken-open-beak.png)
![megajaw globe](docs/screens/anim-megajaw-breach.png)
![grindz launch](docs/screens/anim-grindz-launch.png)

Before/after the art upgrade: `docs/screens/art-before-*.png` vs `docs/screens/art-after-*.png`.

Megajaw now breaches around the Unisphere as a lit low-poly model. Its bite turns toward the camera, and the eyes, gills, jaw and shadow move with the mesh. The sprite characters use eight-frame CMPR motion tracks baked from the existing painted poses.

The top bar shows boss health and elapsed fight time. A white hit marker confirms a successful
shot. The lower panels show team HP and each player’s damage, mega shots and the active weapon.
The eight route markers in Corona Park track progress from Meadow Lake to the Unisphere.

## Display

The game follows the Wii aspect setting at startup. Press **2** on the title screen to switch between 4:3 and 16:9. Widescreen expands the visible arena and keeps the crosshairs round. On a compatible display, select **EDTV/HDTV (480p)** in Wii Settings and use a component connection. The game disables the vertical copy filter before presenting each frame.

## Controls (Wii Remote, held pointing at the TV)

| Button | Action |
| --- | --- |
| Point | Move your crosshair (P1 blue, P2 red, P3 green, P4 yellow) |
| A | Join on the title screen, or drop into a fight in progress. In a fight, hold to fire or tap once for the laser |
| B (hold, release) | Charge a big blast (about 0.8 s). It hits everything in a wide circle for 6x damage |
| 1 | Mega laser: a huge BFG-style beam with a wide blast and bonus damage on weak points. Limited shots: you start each boss with 1 (max 2 carried) and earn +1 each time the boss crosses 60% and 25% HP. Cyan pips on your player panel show your shots. It works during a reload or overheat. Overdrive still spends laser charges. Careful around civilians in the rail levels: the wide blast can hit them too |
| D-pad left/right | Pick a stage on the title screen. During play, switch weapons while pointing at the screen |
| D-pad Down (pointing) | Tap to reload. Hold to duck targeted shots and double reload speed. Team hazards still hit. |
| Wrist flick or off-screen A | Reload manually. Point away for at least 0.12 seconds before tapping A, then release A before firing again. |
| D-pad (no pointer) | Move the crosshair to enable manual aiming and shooting until the pointer returns. |
| 2 | Switch aspect ratio on the title screen. Cycle weapons during combat, including when the pointer is lost |
| + | Start (title), back to title (game over) |
| - | Pause / resume. In pause: **2** toggles calm mode (less flashing, shake and hit-stop), **A** twice restarts the current boss at its starting team HP, **+** back to title |
| HOME | Quit back to the Homebrew Channel (works on every screen) |

You need the sensor bar for pointing. Every player who wants in presses A on the title screen,
then anyone presses +.

## Weapons

Players start with dual pistols and carry their weapon selection between Boss Rush stages. Switch to any of the
seven weapons. Your panel shows the equipped weapon, remaining rounds or heat, and the cyan
laser charges. Magazines refill automatically, even while you use another weapon.

| Weapon | How to use it |
| --- | --- |
| Dual pistols | Hold A to alternate the first-person pistols. They share 12 rounds in Street Sweep and Corona Park and have unlimited ammo in other stages. |
| Assault rifle | Hold A for accurate automatic fire. Each magazine holds 24 rounds. |
| Shotgun | Fire five pellets with one shell. The side markers show the spread. Reloads after five shots. |
| Grenade launcher | Launches a fast grenade (0.18 s arc) that explodes inside the marked circle, wiping projectiles and blasting enemies even behind cover. Six grenades per magazine. |
| Plasma cannon | Hold A through the quick purple charge arc. Each blast pierces incoming projectiles and hits targets behind cover. Six blasts per magazine. |
| Minigun | Hold A for rapid fire. Let go between bursts to cool the barrels. Overheating locks the gun until the meter drains. |
| Mega laser | Tap A while equipped or press 1 with another weapon. Both use the same limited charges. |

During a reload, tap A when the ring turns gold (45–85% progress) to finish early
and earn a gold magazine. Missing the window locks out another attempt on that gun
until its reload finishes. The minigun earns bonus damage at 60–92% heat.

In Corona Park, tap A on a sign to vote once per fork. An overclock case equips
the shooter and refills teammates’ selected guns. Other cases restore up to 15 team HP,
grant a Mega charge to each player or award bonus points. The eight dots below
the route tracker show collected emblems across saved runs and the current run.
During a bite, two different players can hit the eye and mouth within 0.45 seconds
to trigger Sync Break.

Watch the civilian markers when firing pellets, explosives and piercing blasts.

Run `tools/test-weapons.sh` to check firing, reloads, overheating, pickups, switching and
shot accounting in the host simulator.

## How Pizza Panic works

Select **PIZZA PANIC** after Corona Park. Survive **60 seconds** as a baker and defeat **Jumbo Pepperoni** before the timer runs out. The tornado starts at 18 seconds, grows across most of the bakery, and keeps spinning into the finale. Each pizza you defeat gives the team a slice and restores up to **5 HP**.

Watch for the red rings and shoot flying pepperoni before it hits the team. Aim for Jumbo's glowing center when it arrives at 40 seconds. With three or four players, pizzas take more hits, pepperoni flies faster, and volleys come from both sides of the tornado.

To open the game with this stage selected on a Wii connected through Wiiload, use `wiiload boot.dol pizza-panic`.

## How Bagel Invasion works

Select **BAGEL INVASION** after Pizza Panic (or launch directly with `wiiload boot.dol bagel-invasion`).

* **Opening story cutscene:** Aliens descend on **Forest Hills, Queens (NYC)** because they love the taste of New York bagels, take over **Forest Hills Bagel & Deli**, and kidnap the owners.
* **Walk to the deli (Austin Street):** Fight alien grunts, lobbers, and armored brutes popping from behind NYC cabs, mailboxes, and deli signs — while sparing normal Forest Hills **civilians** (shooting one costs 5 team HP). Clear the block, walk up to the storefront, and break inside!
* **Inside the deli & bagel menu:** Clear the alien squad guarding the kidnapped deli owners, then **point and tap A to order a bagel**:
  * **Everything** — shoots rapid-fire **seed barrages** (sesame, poppy, garlic).
  * **Plain** — flings globs of **cream cheese schmear & golden butter pats**.
  * **Blueberry** — launches high-arcing **blueberry bombs**.
  * **Jalapeno** — fires spicy **jalapeno rings & molten cheddar**.
* **Boss 1 — Giant Poisoned Bagel:** Right after you order, a sneaky alien poisons your bagel and it mutates giant! Blast its glowing green center hole, pop its custom topping attacks, and fill the **STOP IT!** meter during its Bagel Roll lunge. Defeating it purifies the bagel so everyone celebrates and eats (+25 team HP).
* **Boss 2 — Alien Mothership (Independence Day Sky Battle):** While everyone celebrates, a colossal alien saucer rises over the Forest Hills skyline! Shoot down waves of **mini alien ships**, disable its wing plasma turrets, and focus-fire the open **SUPER LASER** core to fill **STOP THE LASER!** before it blasts Austin Street. Defeating the Mothership brings back the sun so everyone eats bagels again and walks out saying *"TILL WE MEET AGAIN, ALIENS!"*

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
  screen, rounding the globe from its far side to its near side. While it's in the air:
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

## How the Mega Robot Street Sweep works

A walking rail shooter: you walk on foot between the other fights' locations and **stop** at each one:
first the **Kraken pier**, then the **Unisphere park**, then the **skatepark**, and finally the end of
the avenue for the robot. Between stops you walk a code-drawn corridor (scrolling floor joints, lamps,
trees, fences and gate posts at the area boundaries) while the painted backdrops crossfade through the
gates. A first-person pistol bobs at the bottom of the screen with your steps. Nobody drives - you just
point and shoot.

* **Stop and clear:** thugs pop up from behind that place's cover - fish crates and barrels on the pier,
  hedges and barricades in the park, ledges and cones at the skatepark. They duck, rise, then aim with a
  red laser and a closing ring (and a "!") before firing - shoot them first, or pop their shot out of the
  air. Clear every thug and the car rolls on ("GO!") to the next stop. Pistol thugs take 1 hit, grenade
  tossers 2, shotgun brutes 3 (they fire a 3-shell fan). Shots into the cover itself just splinter it.
* **Headshots** drop a pistol thug or tosser instantly for bonus damage - and every thug knocked out hurts
  the robot a little, so the drive-up is already chipping its HP bar.
* **Civilians** sometimes wave from behind cover ("CIVILIAN!"). Shooting one costs the team 5 HP - hold fire.
* The starting **dual pistols** have a 12-round magazine per player. The bars on your player panel turn amber for the last three shots.
  When the magazine empties, a progress bar fills during the 0.60-second automatic reload.
  Charged B blasts still work and hit a wide circle.
* **The Mega Robot** waits at the end of the avenue, the one fully code-drawn backdrop (street, buildings and skyline). Weak points: the glowing chest **CORE** and the red
  **VISOR**; its shoulder **CANNONS** (orange rings, HP bars) can be shot off - they rebuild after 9 s.
  Everything else is armour ("TINK"). It strafes and fires cannon volleys you can shoot down.
* **Phases:** 1 (above 60%), 2 **ALARMED** (missile fans, faster volleys, two backup thugs roll in),
  3 **RAMPAGE** (it rushes the camera: fill the **STOP IT!** meter by hitting the core while it charges,
  or take a 12 HP slam).
* Boss HP scales with player count.

## How the Corona Park crawl works

The camera follows a curved path through one continuous 3D model of Flushing
Meadows–Corona Park. You control aim and fire while the camera moves automatically. Shoot as you
approach each wave. Enemies can throw from cover while you run, and the camera holds
at the end of the approach if any hostiles remain. Clear them to keep moving.
The route follows the real South-to-North axis of the park, compressing distances between landmarks for combat.

* **Willow Lake:** start on the wild marsh boardwalk lined with weeping willows, reeds, lily pads, and **swamp anglers** lobbing old rubber boots (the yellow-slicker marsh warden is a 3-hit heavy).
* **Meadow Lake:** pass the **Meadow Lake Boathouse**, rowing dock, and dragon boats on the west shore while **food vendors** and a giant-toque **master chef** lob mustard-drizzled hot dogs from the eastern kiosks.
* **Soccer Fields & LIE Crossing:** **Queens FC strikers** drive soccer balls flat and low beside the striped eastern fields (the neon-glove goalie fires a three-ball fan) as you pass under the **Long Island Expressway (I-495) overpass** into the World's Fair core.
* **Maloof Skatepark:** inside the circular **Astral Fountain** basin on the east side, backwards-cap **skaters** launch boards (2 HP to pop) around the stairs, rails, and graffiti-striped ledges.
* **NY State Pavilion & Queens Theatre:** on the west side stand the curved glass theatre, the **Tent of Tomorrow** (16 columns, yellow bicycle-wheel truss ring, and stained-glass canopy panels), and the three Astro-View towers. Ruffled-collar **thespians** throw pies (2 HP to pop), a gleaming silver **prop knight** goes heavy, and a civilian waits in the wings.
* **Queens Zoo:** on the west side beside the white-ribbed **Buckminster Fuller geodesic aviary** and the spinning **Flushing Meadows Carousel**, **escaped monkeys**, **safari zookeepers**, and a **runaway grizzly bear** hurl golden bananas while a civilian waves nearby.
* **New York Hall of Science:** pass Wallace Harrison's undulating concrete-and-cobalt-glass **Great Hall** and **Rocket Park** (Mercury-Atlas D, Gemini-Titan II, and Saturn V F-1 engine) while wild-haired **mad scientists** and a gold-visor **Apollo astronaut** toss glowing bubbling lab flasks.
* Civilians (joggers, birders) wander some stops - shooting one costs 5 team HP, and they scatter when
  you move on. Headshots drop fast/medium pests in one hit; every pest knocked out chips the shark's HP.
* **Unisphere Fountain (finale):** framed by the **Queens Museum** on the west and **Arthur Ashe Stadium** on the east, Megajaw has claimed the circular 310-ft Unisphere reflecting pool. She circles (fin only), telegraphs
  a breach with a red ring, then arcs across the pool - hit her **eye** (yellow) or **open mouth** (red)
  while she is airborne. Her bite lunge shows a **STOP BITE** meter: fill it during the line-up for a
  stopped bonus (+25), or take an 18 HP chomp. Hammerheads leap the barriers between attacks (shoot them
  out of the air for a bonus; spitters lob waterspout globs). Phases: 1 (>60%), 2 FRENZY (<=60%),
  3 FEEDING FRENZY (<=25%: double breaches, more hammerheads).
* Boss HP scales with player count. With 2 accurate bots the crawl takes about 70 s.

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
* `make EXTRA_CFLAGS=-DAUTOPLAY`: demo build. Two bot players join and cycle through the arsenal as they fight. Used for emulator testing.
  `-DAUTOPLAY_PLAYERS=<1-4>` chooses the number of bots.
  `-DAUTOPLAY_BOSS=<index>` picks the boss (0 Kraken, 1 Megajaw, 2 Old Man Grindz, 3 Mega Robot, 4 Corona Park, 5 Pizza Panic, 6 BOSS RUSH). `tools/build.sh`
  makes all six (`dist/boss-rush-demo.dol`, `-megajaw.dol`, `-grindz.dol`, `-robot.dol`, `-park.dol`, `-rush.dol`).
* `make EXTRA_CFLAGS=-DINPUT_DEBUG`: shows raw Wii Remote button bits on the title screen.

### Testing in Dolphin (headless)

`tools/dolphin_test.sh <dol> <seconds> <interval> <out-prefix>` boots a .dol in Dolphin under Xvfb and saves
screenshots (needs `dolphin-emu`, `xvfb`, `imagemagick` or `scrot`). For real input, Dolphin's emulated Wii Remote can map
IR to the mouse cursor and buttons to mouse clicks, and you drive it with `xdotool`.
`tools/dolphin_clip.sh <dol> <start-secs> <clip-secs> <out.mp4>` records a short clip with ffmpeg.

For a hardware-close pass, `tools/dolphin_hwtest.sh <dol> <seconds> <interval> <out-prefix> [jit|interp]`
runs the same screenshots with accuracy settings instead of speed ones: low-level DSP audio emulation (`-a LLE`, so the
mixer, loop seams and voice limits behave like hardware), deterministic GPU sync, and no idle skipping - plus an
optional CPU-interpreter mode. Both run slower than real time on most hosts; they are for catching hangs, audio
glitches and wrong-speed behaviour, not lap times. Still not hardware: no real Wii Remote IR/BT latency or rumble
(use Dolphin Bluetooth passthrough with a real remote and sensor bar for that), and no 486 MHz speed ceiling. The
gold standard remains booting `boot.dol` on a real Wii from the SD zip via the Homebrew Channel - that is also the
only way to check pointer feel, rumble, audio levels on a TV, 480i/480p output, and frame rate on the actual CPU.

### Balance simulator (no Wii or emulator needed)

`tools/sim.sh <boss index> <seeds> [bots] [difficulty]` runs native autoplay with
one to four bots. Use 0 for Normal, 1 for Family or 2 for Arcade. Stage 4 is
Corona Park and 7 runs Boss Rush. The simulator reports win rate, fight length,
HP remaining and Overdrive uptime. It exits with status 2 if any seed loses or
times out. Graphics, Wii Remote hardware and audio timing require separate checks.

Run `tools/check-wii.sh` with devkitPro installed to run host regressions and build
retail and four-player Corona Park DOLs in `dist/`. Before release, verify the
following on a Wii.

- Let attract mode finish a stage and confirm the records file is unchanged.
- Check all four cursors, reload prompts, player panels and the full Unisphere
  orbit in 4:3 and widescreen. Include a PAL display where available.
- Disconnect and reconnect a remote, try off-screen reloads and manual D-pad aim,
  then check a co-op rescue and a fork vote.
- Finish Boss Rush, listening for missing warnings or broken music loops during
  stage changes, pause and resume.

Note: pressing HOME inside Dolphin shows an "unknown instruction" error. That's expected when you boot a .dol
directly, because there is no Homebrew Channel to return to. On the real Wii, `exit(0)` goes back to the HBC.

## Code layout

```
source/
  main.c         video/input setup, screen state machine (title, intro, fight, defeat, win, game over), HUD, menus
  game.h         shared types + the BossDef interface
  game.c         systems every boss shares: shots, enemy projectiles, particles, popups, ink splats, damage
  weapons.c/.h   weapon selection, ammo, firing, cooling and pickups
  weapon_mesh.c  first-person models, reloads, muzzle effects and shell ejection
  gfx.c/.h       drawing helpers (text, gradients, thick lines, rings, bars)
  art.c/.h       sprite atlases + backgrounds: per-boss texture loading, sprite/ribbon/silhouette drawing (`art_bg_pan` pans a backdrop for the rail level)
  art_gen.h      generated by tools/process_art.py: sprite table (atlas rect, origin, pixels per unit)
  bosses.c       BOSS_TABLE: boss order for boss-select and BOSS RUSH
  boss_kraken.c  the Kraken
  boss_megajaw.c Megajaw: Fountain Fury (also owns the hammerhead minions and geysers)
  boss_grindz.c  Old Man Grindz: Dead Wheels (owns the zombie riders, skatepark obstacles and thrown-item art)
  boss_rail.c    Mega Robot: Street Sweep (the walking rail-shooter: gates between the Kraken/Megajaw/Grindz backdrops, thugs at each stop, code-drawn street + robot finale)
  park_world.c   Corona Park perspective camera, terrain, scenery and cover
  boss_park.c    Corona Park Crawl (seven moving encounters and the Megajaw fountain finale)
  boss_bakery.c  Pizza Panic (runaway pizzas, tornado waves, healing slices and Jumbo Pepperoni)
  boss_deli.c    Bagel Invasion (Forest Hills NYC deli rescue, interactive bagel order menu, giant poisoned bagel boss, and Independence Day alien mothership finale)
data/font.png    generated tile font (tools/make_assets.py)
data/atlas_*.png sprite atlases, data/bg_*.jpg painted 640x480 backgrounds (tools/process_art.py)
art/src          raw Grok Imagine renders on flat chroma backgrounds (the source of every sprite)
sd/apps/bossrush meta.xml + icon.png for the Homebrew Channel (boot.dol is copied in by tools/build.sh)
```

## Adding a boss

1. Create `source/boss_example.c` and fill in a `BossDef`:
   ```c
   const BossDef BOSS_EXAMPLE = {
       .name = "EXAMPLE BOSS", .tagline = "Your boss one-liner", .implemented = 1,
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
2. In `bosses.c`, add `extern const BossDef BOSS_EXAMPLE;`,
   and leave it in `BOSS_TABLE`. (`boss_megajaw.c` is a worked example that adds its own minions and hazards.) The Makefile picks up every `.c` file in `source/` on its own.
3. Use the shared helpers instead of writing your own:
   * `game_damage_boss(g, player, amount, x, y)`: call it from `shoot()` when a weak point is hit. It handles HP, popups, credit, and death.
   * `game_spawn_proj(g, sx, sy, tx, ty, speed, arc, radius, hp, dmg, color)`: something that flies at the screen and
     hurts the team when it arrives unless someone shoots it. Fireballs, missiles, and so on.
   * `game_damage_team(...)` for melee hits, plus `game_particles`, `game_popup`, `game_banner`, `game_shake`, and `game_nearest_player`.
   * `boss_hp_frac(g)` tells you which phase you're in.

The game owns players, shots, projectiles, the HP bars, phase banners, results, and BOSS RUSH sequencing.
Select any playable boss as your starting stage. After the defeat animation the team recovers up to 30 HP and automatically enters the next playable stage. Clearing the last playable boss opens the final results. A spawned projectile can carry a custom "landed" splash color: set `p->splat` on the `Proj` returned by
`game_spawn_proj` (Megajaw uses water; 0 keeps the dark Kraken ink). To draw a projectile your own way (Grindz's spinning
boards, wheels and handlebars), set `p->kind` to a nonzero value and give your `BossDef` a `.draw_proj` function. The game
still draws the red "about to land" ring and handles hits.

## How the art and animation were made

Boss Rush was built by an AI assistant (Grok Bot), working with Adam Ilardi, who directed the game.

- **Art:** every boss, rider, projectile and background was generated with Grok Imagine. Each subject was rendered on a flat chroma-key background with one shared style prompt so everything matches. `tools/process_art.py` then cuts each sprite out, cleans the edges, scales it to its in-game size and packs per-boss texture atlases. The arenas are based on real places: the Unisphere and the skatepark in Flushing Meadows–Corona Park, Queens. The raw renders live in `art/src/`.
- **Extra poses:** new poses (open beak, bite, throw, launch, rider push, air and wipeout) were generated from the approved base sprite as a reference, changing one pose at a time. That's the usual indie approach for keeping AI characters on-model.
- **Animation in code:** the Wii has no Spine or DragonBones runtime, so part rigging is done by hand in `source/art.c`. Sprites are sliced into strips and bent for tentacle sway, tail wiggle and beard and cardigan sway, with follow-through and easing.
- **Game feel:** every boss attack has a wind-up, launches and landings squash and stretch, big hits freeze the action for 40–120 ms (crosshairs keep moving and inputs are buffered), and there are particles, rumble, screen shake and HP bars that drain smoothly.
- **Wii budget:** The eight frames of each motion are sampled directly from CMPR textures embedded in the executable. Twelve tracks add 861 KiB in total. The stage atlases and backgrounds still load per boss.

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

Run `python3 tools/bake_cycles.py` with Pillow, NumPy and SciPy to rebuild the registered CMPR tracks from the atlases. To use locked-camera footage, add `--clips DIRECTORY` and put FFmpeg on PATH. Name each trimmed action after its track (for example `kraken_body.mp4`). Frame the subject to match the track canvas and anchor in `source/cycle_data.h`, on a single flat background. The importer samples eight frames across the action and keys the background before compression. Missing clips use the registered painted key poses.

The original atlas textures are repacked to 16-bit when loaded (RGB5A3 for sprites, RGB565 for backgrounds), which halves memory.

Memory: the common atlas (projectiles, splats, sparks, jets, logo) and the Kraken/title background stay loaded.
Each boss's atlas and background are loaded in its `init` (`art_load_boss`), which frees the other bosses' textures
first. Demo builds show resident texture bytes, including the CMPR bank, and free MEM1/MEM2 in the top-left.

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
about 33 s and leaves roughly 70 HP on average (`tools/sim.sh 2 200 2`).

Megajaw's numbers are at the top of `boss_megajaw.c`: per-phase circle/telegraph/breach/bite times, hammerhead rate and
cap, spit chance and spout speed, `DMG_BITE`, `BITE_NEED_*`, the weak-point damages and `HAM_KILL_DMG`. Use `tools/sim.sh`
to check the effect. With 2 accurate bots Megajaw takes about 46 s and leaves roughly 50 HP on average.

The Kraken's numbers are at the top of `boss_kraken.c`: attack interval, telegraph time, ink volley size and speed
per phase, tip HP, and `DMG_SLAM` / `DMG_SWEEP` / `DMG_INK`. Boss HP is in the `BossDef`, and team HP is
`TEAM_HP_MAX` in `game.h`. In Dolphin, two accurate bots beat the Kraken in about 30 s with roughly 40 HP left, so a real family will take longer.

## Known gaps

* Combat uses synthesized sound effects: shots and charged blasts, weak-hit ticks, projectile pops, armour tinks, block clangs, slam booms, phase roars, a reload click-clack, a civilian buzz, and a two-tone danger alarm (`game_warn`) on attack telegraphs - Kraken windups, Megajaw bites, Grindz throws/slams, and rail-level aims and robot attacks. Warning zones also blink faster and brighter as the strike lands. The title screen and every boss arena have a looping original track (eight bars each; the Mega Robot has its own synth loop). One Wii mixer voice loops each pre-rendered arrangement. The score source is in `tools/render_music.py` (FluidSynth and TimGM6mb); regenerate the loops with `python3 tools/render_music.py`.
* Only tested in Dolphin, not yet on real hardware with real Wii Remotes and a sensor bar.
* Rider air and wipeout states still use individual poses. Compression can leave visible blocks on high-contrast edges. Difficulty is fixed.
