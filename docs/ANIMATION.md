# Animation notes

The current build uses a perspective-projected, depth-tested mesh for Megajaw. The Kraken beak, hammerhead leap, Grindz attacks and eight rider pushes use eight-frame CMPR tracks. The checked-in frames were baked from the painted keys. The importer also supports keyed video clips. See the [art pipeline](../README.md#art-pipeline).

## v0.5 design notes

What indie developers do in 2025-26 to animate AI-made 2D art, and what Boss Rush Wii uses on the Wii (GRRLIB, about 24 MB of usable MEM1, no skeletal runtime).

## What indies are doing

**1. Generate one frame at a time from an approved reference.** Asking a model for a whole sprite sheet at once gives limbs and costumes that change from frame to frame. Instead, approve a base sprite, then make each pose with img2img or a reference image and a small change to the pose. Fix any bad frames by hand. Keep the palette and proportions locked, and redo only the frames that fail.
- [Summer Engine sprite-sheet skill](https://docs.summerengine.com/skills/sprite-sheet)
- [Apatero ComfyUI sprite sheets](https://www.apatero.com/blog/generate-clean-spritesheets-comfyui-guide-2025): uses a character LoRA plus per-frame batches.
- [Ludo.ai sprite generator](https://ludo.ai/docs/sprite-generator): offers image anchors, a pose generator and motion transfer.

**2. Turn AI video into sprites.** Animate a clean character on a flat chroma background with image-to-video, keeping the camera locked. Then:
- extract the frames and key out the background
- crop every frame with the same box
- reduce to about 12-15 fps
- trim the loop seam

This makes smooth cycles, but each frame costs texture memory, and the anatomy can drift.
- [LoopSprite guide](https://loopsprite.com/extract/guide-ai-video-to-sprites)
- [Polymation video-to-sprite](https://polymation.stunning.gg/docs/video-to-sprite)

**3. Use cutout or mesh rigging on AI art.** Tools now slice one PNG into parts and add bones and weighted meshes, then export to Spine or DragonBones. One painted image can then produce unlimited smooth motion.
- [SpineFactory](https://spinefactory.com/image-to-spine)
- [Riggy](https://riggyapp.com/blog/mesh-animation-by-chat)
- [TextRig](https://github.com/blackoutbuild/textrig): runs locally and exports DragonBones.

**4. Add game feel ("juice") on top of the frames.** Common techniques:
- squash and stretch on jumps and landings
- anticipation before attacks, plus follow-through and overlapping action
- easing
- hit-stop of about 30-120 ms on meaningful hits
- hit flashes and particles
- short screen shake that decays
- idle breathing

Add these one at a time, and drop any that hurt readability or feel like lag.
- [playtested.guide game-feel guide](https://playtested.guide/make-games/guides/game-feel/)
- Vlambeer, ["The art of screenshake"](https://www.youtube.com/watch?v=AJdEqssNZ-U)
- [RPG Playground on Juice It or Lose It](https://rpgplayground.com/research-making-a-juicy-game/)

## What Boss Rush Wii uses, and why

| Technique | Where | Why this choice on Wii |
| --- | --- | --- |
| **Key poses from reference images** (Grok Imagine, with the v0.4 sprite as the reference) | Kraken open beak; Megajaw bite and thrash; hammerhead leap; Grindz throw and launch; 8 riders x push/air/wipeout | A few strong poses carry most of the readability. Full video-derived cycles would cost about 1-2 MB per character even in 16-bit, so they don't fit. |
| **16-bit textures** (RGB5A3 for sprites, RGB565 for backgrounds) | `art.c` repacks the RGBA8 that GRRLIB loads | Halves memory. All new frames fit while the peak stays at 3.6 MB (common + one boss + one background). |
| **Code cutout / strip deformation** (`spr_wave`, `spr_ribbon`) | Tentacle sway and follow-through; shark and hammerhead tail wiggle; rider upper-body bob; Grindz beard/cardigan sway | This is the Spine idea without a runtime: the sprite is cut into strips and bent by a smoothstep weight, so the head and hitbox stay fixed while the tail or arms move. It's cheap on GX. |
| **Anticipation** matching each telegraph | Kraken leans and puffs before ink; tentacle windup jitter; Megajaw trembles 0.35 s before the snap; Grindz crouches and rears back before the throw | Players read the attack from the body as well as the red zone. Timings are unchanged. |
| **Squash and stretch** | Kraken body on strike, roar and recoil; tentacle tips; shark breach in and out; Grindz landing and slam; rider landings; Grindz turnaround flip | Classic weight cue, done with a separate x/y scale. |
| **Smear ghosts** | Tentacle slam; shark breach | Three fading copies along the path. This stands in for hand-drawn smear frames at no texture cost. |
| **Hit-stop** | Charged weak hits 0.07 s; blocks 0.06-0.09; bite stopped 0.1; bail 0.11; phase changes 0.1; boss kill 0.12 | The whole fight freezes: boss, projectiles and timers. Crosshairs keep moving, A presses are buffered, and shake keeps decaying. Each freeze is capped at 0.12 s, with a cooldown of 0.3 s + its length, and the balance sim applies the same freeze, so no timer is shortened. |
| **Hit flashes and particles** | Silhouette flash; spray of water drops with white heads; spark streaks; ink streaks; star particles on air KOs; splash and dust sprites that pop and spread | Particle kinds are DISC/STREAK/DROP/STAR. Effects are capped (MAX_SPARKS 20). |
| **Easing and idle breathing** | HP bars ease, and a light "damage chunk" lingers; heal pulse; body breathing; eye pop on hurt; fin bob and sink | Things settle into place instead of snapping. |
| **Rumble** | Boss start; big hits; kill (everyone 0.45 s) | Cheap physical feedback through the Wii Remote motor. |
| **Unisphere spins** | The painted globe was removed from the background and redrawn as a textured 24x12 sphere with steel rings in front and behind | It sits on the painted pedestal. The spin speeds up each phase and during the frenzy. |

Rejected for now:
- **Full AI-video cycles**: too much memory, and they would need per-frame hitbox alignment.
- **A Spine runtime**: no maintained Wii port, and strip deformation covers our cases.
- **Long screen shake**: hurts aiming with a pointer.

## Pipeline

- `art/src/*_poses.jpg`, `kraken_open.jpg`, `shark_bite.jpg`, `shark_thrash.jpg`, `hammer_leap.jpg`, `grindz_throw.jpg`, `grindz_launch.jpg`, `bg_megajaw_noglobe.jpg`, `globe_map.jpg`: raw Grok Imagine outputs, each made with the matching v0.4 render as the reference image.
- `tools/process_art.py`:
  - keys out shadows on the pose sheets and erases the splash from the leap (then reuses it as the `SPLASH` effect)
  - anchors new frames to the same weak-point marks as the base frames: the Grindz head is pinned per frame, the shark bite uses the nose mapping, and the Kraken open beak is pixel-aligned
  - builds the globe texture and ring strip
- Clips: `tools/dolphin_clip.sh <dol> <start> <secs> <out.mp4>` records Dolphin with ffmpeg x11grab.
