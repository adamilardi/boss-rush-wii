"""Render Boss Rush's eight-bar music loops using FluidSynth and TimGM6mb.

Each track is a lush 4-channel + drums 8-bar arcade arrangement on a 16th-note
grid with genuine A (bars 0-3) and B (bars 4-7) sections:
  ch0 bass    (genre bassline with bar-4/8 turnaround fills)
  ch1 lead    (melody with call/answer in bars 0-3 and lifted/varied B section in 4-7)
  ch2 comp    (chords / brass stabs / pads / guitar skanks)
  ch3 counter (sparkle arpeggios / counter-melody / harmony double, lifting bars 4-7)
  ch9 drums   (genre groove with ghost notes, percussion accents & bar-3/7 fills)

Tracks: title, kraken, megajaw, grindz, robot, park, bakery, deli.
Output: data/<name>.pcm, 22050 Hz mono s16 big-endian, seamlessly looped
(warm-up cycle + 16 ms loop-seam crossfade + DC high-pass + RMS normalization).
"""
import array
import ctypes as C
from ctypes.util import find_library
import math
from pathlib import Path
import sys

RATE = 22050
SOUNDFONT = "/usr/share/sounds/sf2/TimGM6mb.sf2"
OUT = Path(__file__).resolve().parents[1] / "data"
STEPS = 128  # 8 bars x 16 sixteenth-note steps

# GM Percussion notes (channel 9)
KICK, SIDE, SNARE, CLAP, HAT, OHAT = 36, 37, 38, 39, 42, 46
CRASH, RIDE, TAMB, COWBELL, SHAKER = 49, 51, 54, 56, 70
TOM_HI, TOM_MID, TOM_LO, TOM_FL = 48, 45, 43, 41
TIMP_H, TIMP_L = 47, 41  # floor/low toms double for tribal/storm accents
TOMS = [TOM_MID, TOM_LO, TOM_FL, TOM_LO]

# Track definitions:
# name, bpm,
# progs = (bass, lead, comp, counter),
# mix   = ((vol, rev, cho, mod) for ch0..ch3) + drum_vol,
# chords = [(bass_root, third_interval, seventh_or_0)] x 8,
# styles = (bass_style, comp_style, counter_style, drum_style),
# call_a, answer_a, call_b, answer_b  (each 32 steps: (step, len, midi))
TRACKS = [
    # 1. TITLE: Bright, heroic arcade attract theme (C major, 102 BPM)
    dict(
        name="title", bpm=102,
        progs=(33, 73, 48, 11),  # finger bass, flute, string ensemble, vibraphone
        mix=((108, 18, 0, 0), (118, 56, 18, 22), (82, 64, 34, 0), (88, 62, 24, 0)),
        drum_vol=92,
        chords=[(36, 4, 11), (33, 3, 10), (41, 4, 11), (43, 4, 10),
                (36, 4, 11), (33, 3, 10), (38, 3, 10), (43, 4, 10)],
        styles=("hero", "pad", "sparkle", "arcade_light"),
        call_a=[(0, 4, 72), (4, 2, 76), (6, 2, 79), (8, 4, 81), (12, 4, 79),
                (16, 3, 76), (19, 2, 74), (21, 3, 72), (24, 6, 69), (30, 2, 71)],
        ans_a=[(0, 4, 76), (4, 4, 79), (8, 3, 81), (11, 2, 79), (13, 3, 76),
               (16, 4, 74), (20, 2, 72), (22, 2, 74), (24, 8, 67)],
        call_b=[(0, 4, 76), (4, 2, 79), (6, 2, 84), (8, 4, 83), (12, 4, 79),
                (16, 3, 81), (19, 2, 79), (21, 3, 76), (24, 6, 72), (30, 2, 74)],
        ans_b=[(0, 4, 77), (4, 2, 76), (6, 2, 74), (8, 4, 81), (12, 4, 79),
               (16, 3, 79), (19, 2, 81), (21, 3, 83), (24, 8, 84)],
    ),
    # 2. KRAKEN: Stormy, dramatic sea-monster orchestral rock (D minor, 112 BPM)
    dict(
        name="kraken", bpm=112,
        progs=(35, 60, 48, 46),  # fretless bass, french horn, strings, harp
        mix=((114, 22, 0, 0), (122, 58, 16, 18), (88, 72, 28, 0), (92, 68, 12, 0)),
        drum_vol=108,
        chords=[(38, 3, 10), (38, 3, 10), (46, 4, 0), (45, 4, 10),
                (38, 3, 10), (43, 3, 10), (46, 4, 0), (45, 4, 10)],
        styles=("drone", "swell", "arp_minor", "toms"),
        call_a=[(0, 6, 69), (6, 2, 65), (8, 4, 62), (12, 4, 64),
                (16, 6, 65), (22, 2, 69), (24, 8, 70)],
        ans_a=[(0, 6, 69), (6, 2, 67), (8, 8, 65),
               (16, 2, 64), (18, 2, 62), (20, 2, 60), (22, 2, 61), (24, 8, 62)],
        call_b=[(0, 6, 74), (6, 2, 72), (8, 4, 69), (12, 4, 70),
                (16, 6, 72), (22, 2, 74), (24, 8, 77)],
        ans_b=[(0, 6, 76), (6, 2, 74), (8, 4, 70), (12, 4, 69),
               (16, 2, 67), (18, 2, 65), (20, 2, 64), (22, 2, 67), (24, 8, 69)],
    ),
    # 3. MEGAJAW: High-energy surf-rock monster chase (A minor, 138 BPM)
    dict(
        name="megajaw", bpm=138,
        progs=(33, 27, 29, 17),  # finger bass, clean surf guitar, OD guitar, perc organ
        mix=((114, 14, 0, 0), (122, 68, 24, 24), (88, 36, 18, 0), (80, 48, 32, 0)),
        drum_vol=110,
        chords=[(45, 3, 0), (41, 4, 0), (43, 4, 0), (40, 4, 10),
                (45, 3, 0), (41, 4, 0), (38, 3, 0), (40, 4, 10)],
        styles=("surf", "stab", "surf_organ", "surf"),
        call_a=[(0, 2, 69), (2, 2, 72), (4, 2, 76), (6, 2, 79), (8, 4, 81),
                (12, 2, 79), (14, 2, 76), (16, 2, 74), (18, 2, 72), (20, 4, 69),
                (24, 4, 71), (28, 4, 72)],
        ans_a=[(0, 2, 76), (2, 2, 79), (4, 2, 81), (6, 4, 79), (10, 2, 76),
               (12, 2, 74), (16, 2, 72), (18, 2, 69), (20, 4, 68), (24, 8, 69)],
        call_b=[(0, 1, 81), (1, 1, 81), (2, 2, 79), (4, 2, 76), (6, 2, 79),
                (8, 2, 81), (10, 2, 83), (12, 4, 84),
                (16, 1, 79), (17, 1, 79), (18, 2, 77), (20, 2, 74), (22, 2, 77),
                (24, 4, 76), (28, 4, 72)],
        ans_b=[(0, 2, 74), (2, 2, 77), (4, 2, 81), (6, 2, 77), (8, 4, 76),
               (12, 4, 74), (16, 2, 76), (18, 2, 79), (20, 2, 80), (22, 2, 83),
               (24, 8, 81)],
    ),
    # 4. OLD MAN GRINDZ: Tony-Hawk skate-punk / ska-punk session (A minor, 150 BPM)
    dict(
        name="grindz", bpm=150,
        progs=(34, 30, 56, 61),  # pick bass, distortion guitar, trumpet, brass section
        mix=((114, 12, 0, 0), (118, 30, 16, 0), (96, 38, 12, 0), (88, 42, 16, 0)),
        drum_vol=114,
        chords=[(45, 3, 0), (41, 4, 0), (43, 4, 0), (45, 3, 0),
                (45, 3, 0), (41, 4, 0), (43, 4, 0), (40, 4, 10)],
        styles=("gallop", "ska_brass", "horn_harmony", "punk"),
        call_a=[(0, 1, 57), (1, 1, 57), (2, 2, 60), (4, 1, 57), (6, 2, 62),
                (8, 1, 57), (9, 1, 60), (10, 2, 62), (12, 2, 64), (14, 2, 62),
                (16, 1, 57), (17, 1, 57), (18, 2, 60), (20, 1, 62), (22, 2, 64),
                (24, 4, 65), (28, 4, 62)],
        ans_a=[(0, 1, 57), (1, 1, 57), (2, 2, 60), (4, 1, 57), (6, 2, 62),
               (8, 1, 60), (9, 1, 62), (10, 2, 64), (12, 4, 67),
               (16, 1, 57), (17, 1, 57), (18, 2, 60), (20, 2, 59), (22, 2, 60),
               (24, 8, 57)],
        call_b=[(0, 2, 69), (2, 2, 67), (4, 2, 64), (6, 2, 67),
                (8, 2, 69), (10, 2, 72), (12, 4, 71),
                (16, 2, 69), (18, 2, 67), (20, 2, 65), (22, 2, 64),
                (24, 4, 67), (28, 4, 64)],
        ans_b=[(0, 2, 67), (2, 2, 69), (4, 2, 71), (6, 2, 72),
               (8, 4, 74), (12, 4, 72),
               (16, 2, 71), (18, 2, 68), (20, 2, 64), (22, 2, 68), (24, 8, 69)],
    ),
    # 5. MEGA ROBOT: Mechanical Virtua-Cop synth-rock street sweep (D minor, 128 BPM)
    dict(
        name="robot", bpm=128,
        progs=(38, 80, 61, 81),  # synth bass, square lead, brass, sawtooth arp
        mix=((116, 14, 10, 0), (116, 44, 24, 16), (92, 40, 16, 0), (78, 52, 32, 0)),
        drum_vol=112,
        chords=[(38, 3, 10), (46, 4, 0), (43, 3, 10), (45, 4, 10),
                (38, 3, 10), (46, 4, 0), (40, 3, 10), (45, 4, 10)],
        styles=("ostinato", "synthstab", "cyber_arp", "machine"),
        call_a=[(0, 1, 62), (3, 1, 62), (6, 1, 65), (8, 1, 69), (11, 1, 65),
                (12, 2, 62), (14, 2, 66), (16, 1, 62), (19, 1, 64), (22, 1, 65),
                (24, 1, 69), (27, 1, 70), (28, 2, 69), (30, 2, 66)],
        ans_a=[(0, 1, 62), (3, 1, 62), (6, 1, 65), (8, 1, 69), (11, 1, 68),
               (12, 2, 67), (14, 2, 65), (16, 1, 64), (19, 1, 62), (22, 1, 65),
               (24, 1, 69), (27, 1, 74), (28, 4, 70)],
        call_b=[(0, 2, 74), (2, 1, 74), (3, 1, 72), (4, 2, 69), (6, 2, 72),
                (8, 2, 74), (10, 2, 77), (12, 4, 76),
                (16, 2, 74), (18, 2, 72), (20, 2, 70), (22, 2, 69),
                (24, 4, 70), (28, 4, 67)],
        ans_b=[(0, 2, 70), (2, 2, 72), (4, 2, 74), (6, 2, 77),
               (8, 4, 79), (12, 4, 77),
               (16, 2, 76), (18, 2, 73), (20, 2, 69), (22, 2, 73), (24, 8, 74)],
    ),
    # 6. CORONA PARK: Blue-sky Sega arcade Queens adventure (G major, 128 BPM)
    dict(
        name="park", bpm=128,
        progs=(33, 65, 56, 4),   # finger bass, alto sax, trumpet, bright e-piano
        mix=((112, 16, 0, 0), (122, 48, 18, 24), (92, 44, 14, 0), (84, 48, 28, 0)),
        drum_vol=108,
        chords=[(43, 4, 11), (40, 3, 10), (36, 4, 11), (38, 4, 10),
                (43, 4, 11), (40, 3, 10), (45, 3, 10), (38, 4, 10)],
        styles=("funk_walk", "brass", "ep_comp", "adventure"),
        call_a=[(0, 2, 67), (2, 2, 71), (4, 2, 74), (6, 2, 76), (8, 4, 74),
                (12, 2, 71), (14, 2, 67), (16, 2, 64), (18, 2, 67), (20, 4, 71),
                (24, 4, 69), (28, 4, 67)],
        ans_a=[(0, 2, 74), (2, 2, 76), (4, 2, 79), (6, 2, 76), (8, 4, 74),
               (12, 2, 71), (14, 2, 69), (16, 2, 67), (18, 2, 69), (20, 4, 71),
               (24, 8, 67)],
        call_b=[(0, 2, 79), (2, 2, 76), (4, 2, 74), (6, 2, 76), (8, 4, 79),
                (12, 2, 83), (14, 2, 79), (16, 2, 76), (18, 2, 74), (20, 4, 71),
                (24, 4, 74), (28, 4, 76)],
        ans_b=[(0, 2, 79), (2, 2, 81), (4, 2, 83), (6, 2, 81), (8, 4, 79),
               (12, 2, 76), (14, 2, 74), (16, 2, 76), (18, 2, 79), (20, 2, 81),
               (22, 2, 78), (24, 8, 79)],
    ),
    # 7. PIZZA PANIC: Frantic Italian tarantella-punk bakery chaos (E minor, 154 BPM)
    dict(
        name="bakery", bpm=154,
        progs=(32, 21, 45, 12),  # upright bass, accordion, pizzicato strings, marimba
        mix=((114, 18, 0, 0), (120, 48, 22, 16), (92, 42, 10, 0), (88, 44, 14, 0)),
        drum_vol=110,
        chords=[(40, 3, 0), (40, 3, 0), (45, 3, 0), (47, 4, 10),
                (40, 3, 0), (36, 4, 0), (38, 4, 0), (47, 4, 10)],
        styles=("tarantella", "stab", "mandolin_arp", "tarantella_drums"),
        call_a=[(0, 2, 76), (2, 1, 79), (3, 1, 76), (4, 2, 74), (6, 2, 71),
                (8, 2, 72), (10, 2, 74), (12, 4, 76),
                (16, 2, 79), (18, 1, 81), (19, 1, 79), (20, 2, 76), (22, 2, 74),
                (24, 4, 71), (28, 4, 76)],
        ans_a=[(0, 2, 76), (2, 2, 79), (4, 2, 83), (6, 2, 81), (8, 2, 79),
               (10, 2, 76), (12, 4, 74),
               (16, 2, 72), (18, 2, 74), (20, 2, 76), (22, 2, 71),
               (24, 4, 75), (28, 4, 76)],
        call_b=[(0, 1, 83), (1, 1, 83), (2, 2, 81), (4, 2, 79), (6, 2, 76),
                (8, 2, 79), (10, 2, 81), (12, 4, 83),
                (16, 2, 84), (18, 2, 83), (20, 2, 81), (22, 2, 79),
                (24, 4, 78), (28, 4, 79)],
        ans_b=[(0, 2, 81), (2, 2, 79), (4, 2, 78), (6, 2, 79), (8, 2, 83),
               (10, 2, 81), (12, 4, 79),
               (16, 2, 78), (18, 2, 75), (20, 2, 71), (22, 2, 75), (24, 8, 76)],
    ),
    # 8. BAGEL INVASION: Funky Forest Hills NYC street-jazz + UFO invasion (C minor, 134 BPM)
    dict(
        name="deli", bpm=134,
        progs=(36, 81, 61, 7),   # slap bass, sci-fi saw lead, NYC brass, funky clavinet
        mix=((114, 14, 0, 0), (118, 52, 26, 22), (96, 44, 14, 0), (88, 32, 18, 0)),
        drum_vol=110,
        chords=[(36, 3, 10), (44, 4, 11), (46, 4, 10), (43, 4, 10),
                (36, 3, 10), (41, 3, 10), (44, 4, 11), (43, 4, 10)],
        styles=("slap_funk", "brass", "clav_funk", "disco_funk"),
        call_a=[(0, 2, 72), (2, 1, 75), (3, 1, 77), (4, 2, 78), (6, 2, 79),
                (8, 2, 82), (10, 2, 79), (12, 4, 75),
                (16, 2, 72), (18, 2, 75), (20, 2, 77), (22, 2, 79),
                (24, 4, 74), (28, 4, 71)],
        ans_a=[(0, 2, 79), (2, 2, 82), (4, 2, 84), (6, 2, 82), (8, 2, 79),
               (10, 2, 78), (12, 4, 77),
               (16, 2, 75), (18, 2, 72), (20, 2, 74), (22, 2, 75),
               (24, 4, 74), (28, 4, 72)],
        call_b=[(0, 2, 84), (2, 2, 82), (4, 2, 79), (6, 2, 78),
                (8, 2, 79), (10, 2, 82), (12, 4, 84),
                (16, 2, 80), (18, 2, 79), (20, 2, 77), (22, 2, 75),
                (24, 4, 77), (28, 4, 79)],
        ans_b=[(0, 2, 80), (2, 2, 82), (4, 2, 84), (6, 2, 86),
               (8, 4, 87), (12, 4, 84),
               (16, 2, 82), (18, 2, 79), (20, 2, 78), (22, 2, 79), (24, 8, 84)],
    ),
    # 9. HUNTS POINT GROUCH: Bouncy Bronx salsa-funk market groove (G minor, 136 BPM)
    dict(
        name="produce", bpm=136,
        progs=(36, 56, 12, 16),  # slap bass, Bronx trumpet lead, marimba, rock organ
        mix=((114, 14, 0, 0), (120, 46, 16, 22), (96, 38, 12, 0), (84, 44, 24, 0)),
        drum_vol=112,
        chords=[(43, 3, 10), (36, 3, 10), (38, 4, 10), (43, 3, 10),
                (43, 3, 10), (39, 4, 11), (36, 3, 10), (38, 4, 10)],
        styles=("slap_funk", "ska_brass", "mandolin_arp", "disco_funk"),
        call_a=[(0, 2, 67), (2, 1, 70), (3, 1, 72), (4, 2, 74), (6, 2, 72),
                (8, 2, 70), (10, 2, 67), (12, 4, 65),
                (16, 2, 67), (18, 2, 70), (20, 2, 72), (22, 2, 73),
                (24, 4, 74), (28, 4, 70)],
        ans_a=[(0, 2, 74), (2, 2, 72), (4, 2, 70), (6, 2, 67),
               (8, 2, 69), (10, 2, 70), (12, 4, 72),
               (16, 2, 74), (18, 2, 72), (20, 2, 70), (22, 2, 66), (24, 8, 67)],
        call_b=[(0, 2, 79), (2, 2, 77), (4, 2, 74), (6, 2, 72),
                (8, 2, 74), (10, 2, 77), (12, 4, 79),
                (16, 2, 75), (18, 2, 74), (20, 2, 72), (22, 2, 70),
                (24, 4, 72), (28, 4, 74)],
        ans_b=[(0, 2, 75), (2, 2, 77), (4, 2, 79), (6, 2, 81),
               (8, 4, 82), (12, 4, 79),
               (16, 2, 77), (18, 2, 74), (20, 2, 73), (22, 2, 74), (24, 8, 79)],
    ),
]

BAR_DYN = [0.94, 0.98, 1.00, 1.02, 0.98, 1.02, 1.04, 1.05]

lib = C.CDLL(find_library("fluidsynth"))
ptr, num, dbl = C.c_void_p, C.c_int, C.c_double

def bind(name, result, *args):
    func = getattr(lib, name)
    func.argtypes, func.restype = args, result
    return func

settings = bind("new_fluid_settings", ptr)()
set_num = bind("fluid_settings_setnum", num, ptr, C.c_char_p, dbl)
set_int = bind("fluid_settings_setint", num, ptr, C.c_char_p, num)
set_num(settings, b"synth.sample-rate", RATE)
set_int(settings, b"synth.reverb.active", 1)
set_int(settings, b"synth.chorus.active", 1)
set_num(settings, b"synth.reverb.room-size", 0.58)
set_num(settings, b"synth.reverb.damp", 0.35)
set_num(settings, b"synth.reverb.width", 0.85)
set_num(settings, b"synth.reverb.level", 0.42)
set_int(settings, b"synth.chorus.nr", 3)
set_num(settings, b"synth.chorus.level", 0.65)
set_num(settings, b"synth.chorus.speed", 0.35)
set_num(settings, b"synth.chorus.depth", 4.5)

new_synth = bind("new_fluid_synth", ptr, ptr)
load_bank = bind("fluid_synth_sfload", num, ptr, C.c_char_p, num)
program = bind("fluid_synth_program_change", num, ptr, num, num)
cc = bind("fluid_synth_cc", num, ptr, num, num, num)
on = bind("fluid_synth_noteon", num, ptr, num, num, num)
off = bind("fluid_synth_noteoff", num, ptr, num)
write = bind("fluid_synth_write_s16", num, ptr, num, ptr, num, num, ptr, num, num)
free = bind("delete_fluid_synth", None, ptr)


def build_events(t):
    events = [[] for _ in range(STEPS)]
    bass_style, comp_style, counter_style, drum_style = t["styles"]
    chords = t["chords"]

    def note(step, ch, pitch, length, velocity):
        velocity = max(1, min(127, round(velocity)))
        events[step % STEPS].append((ch, pitch, velocity))
        events[(step + length) % STEPS].append((ch, pitch, 0))

    def drum(step, pitch, length, velocity):
        note(step, 9, pitch, length, velocity)

    for bar in range(8):
        root, third, sev = chords[bar]
        next_root = chords[(bar + 1) % 8][0]
        dyn = BAR_DYN[bar]
        start = 16 * bar
        is_b = bar >= 4

        def triad(base):
            out = [base, base + third, base + 7]
            if sev and is_b:
                out.append(base + sev)
            return out

        # --- ch0: bass ---
        if bass_style == "hero":
            note(start + 0, 0, root, 6, 86 * dyn)
            note(start + 6, 0, root + 7, 2, 72 * dyn)
            note(start + 8, 0, root + 12, 4, 80 * dyn)
            note(start + 12, 0, root + 7, 2, 74 * dyn)
            if bar in (3, 7):
                note(start + 14, 0, next_root - 1, 2, 82 * dyn)
            else:
                note(start + 14, 0, root + 5, 2, 72 * dyn)
        elif bass_style == "drone":
            note(start + 0, 0, root, 6, 94 * dyn)
            note(start + 6, 0, root, 2, 78 * dyn)
            note(start + 8, 0, root + 7, 4, 84 * dyn)
            note(start + 12, 0, root + 5, 2, 76 * dyn)
            note(start + 14, 0, root + (7 if bar % 2 == 0 else 10), 2, 82 * dyn)
        elif bass_style == "surf":
            for s8 in range(0, 16, 2):
                p = root + (12 if s8 in (2, 10) else 7 if s8 in (6, 14) else 0)
                if bar in (3, 7) and s8 == 14:
                    p = next_root - 1
                note(start + s8, 0, p, 1, (94 if s8 % 4 == 0 else 76) * dyn)
        elif bass_style == "gallop":
            for s16 in (0, 2, 3, 6, 8, 10, 11, 14):
                p = root + (12 if s16 in (6, 14) else 7 if s16 == 11 else 0)
                if bar in (3, 7) and s16 == 14:
                    p = root + 10
                note(start + s16, 0, p, 1, (96 if s16 % 4 == 0 else 80) * dyn)
        elif bass_style == "ostinato":
            for s16 in range(16):
                p = root + (12 if s16 % 8 == 6 else 7 if s16 == 14 else 0)
                v = 104 if s16 % 4 == 0 else (88 if s16 % 2 == 0 else 70)
                note(start + s16, 0, p, 1, v * dyn)
        elif bass_style == "funk_walk":
            pats = [(0, 0, 2, 96), (3, 0, 1, 72), (4, 7, 2, 82), (6, 12, 2, 88),
                    (8, 0, 2, 92), (10, third, 2, 78), (12, 7, 2, 84), (14, 10 if sev else 9, 2, 82)]
            for s16, off_n, ln, v in pats:
                note(start + s16, 0, root + off_n, ln, v * dyn)
        elif bass_style == "tarantella":
            for s16, off_n, v in ((0, 0, 96), (2, 12, 78), (4, 7, 88), (6, 12, 78),
                                  (8, 0, 94), (10, 12, 78), (12, 7, 88), (14, 11 if bar in (3, 7) else 10, 82)):
                note(start + s16, 0, root + off_n, 1, v * dyn)
        elif bass_style == "slap_funk":
            pats = [(0, 0, 2, 100), (2, 12, 1, 86), (4, 0, 1, 82), (6, 10, 2, 88),
                    (8, 0, 2, 96), (11, 12, 1, 88), (12, 7, 2, 84), (14, 10, 2, 90)]
            for s16, off_n, ln, v in pats:
                note(start + s16, 0, root + off_n, ln, v * dyn)

        # --- ch2: comp ---
        if comp_style == "pad":
            for p in triad(root + 12):
                note(start + 0, 2, p, 15, (44 if not is_b else 52) * dyn)
            note(start + 8, 2, root + 24 + third, 7, 36 * dyn)
        elif comp_style == "swell":
            for s16, ln, v in ((0, 7, 56), (8, 7, 52)):
                for p in triad(root + 12):
                    note(start + s16, 2, p, ln, v * dyn)
        elif comp_style == "stab":
            for s16 in (2, 6, 10, 14):
                for p in triad(root + 12):
                    note(start + s16, 2, p, 1, (62 if is_b else 54) * dyn)
        elif comp_style == "ska_brass":
            hits = ((2, 1, 66), (6, 2, 72), (10, 1, 66), (14, 2, 74))
            for s16, ln, v in hits:
                for p in triad(root + 12):
                    note(start + s16, 2, p, ln, v * dyn)
        elif comp_style == "brass":
            hits = ((0, 2, 72), (6, 2, 66), (10, 2, 72), (14, 1, 62))
            for s16, ln, v in hits:
                for p in triad(root + 12):
                    note(start + s16, 2, p, ln, v * dyn)
        elif comp_style == "synthstab":
            for s16, ln, v in ((0, 2, 70), (6, 1, 58), (10, 2, 68), (14, 2, 62)):
                for p in triad(root + 12):
                    note(start + s16, 2, p, ln, v * dyn)

        # --- ch3: counter-melody / arpeggio / harmony ---
        arp_notes = [root + 24, root + 24 + third, root + 31, root + 36]
        if counter_style == "sparkle":
            step_list = (0, 2, 4, 6, 8, 10, 12, 14) if is_b else (0, 4, 8, 12)
            for idx, s16 in enumerate(step_list):
                note(start + s16, 3, arp_notes[idx % 4], 2, (58 if is_b else 46) * dyn)
        elif counter_style == "arp_minor":
            for idx, s16 in enumerate((0, 2, 4, 6, 8, 10, 12, 14)):
                p = arp_notes[idx % 4] - (0 if is_b else 12)
                note(start + s16, 3, p, 2, (62 if is_b else 48) * dyn)
        elif counter_style == "surf_organ":
            for s16 in (0, 8):
                for p in (root + 12, root + 12 + third, root + 19):
                    note(start + s16, 3, p, 7, (56 if is_b else 42) * dyn)
        elif counter_style == "horn_harmony":
            if is_b:
                for s16, ln, deg in ((0, 2, 7), (4, 2, 12), (8, 2, 7 + third), (12, 3, 12)):
                    note(start + s16, 3, root + 12 + deg, ln, 76 * dyn)
            else:
                for s16 in (0, 8):
                    note(start + s16, 3, root + 19, 3, 62 * dyn)
        elif counter_style == "cyber_arp":
            for s16 in range(0, 16, 2):
                p = arp_notes[(s16 // 2 + bar) % 4]
                note(start + s16, 3, p, 1, (64 if is_b else 46) * dyn)
        elif counter_style == "ep_comp":
            for s16, ln in ((0, 3), (3, 2), (6, 2), (10, 2), (14, 2)):
                for p in (root + 12 + third, root + 19, root + 24):
                    note(start + s16, 3, p, ln, (58 if is_b else 46) * dyn)
        elif counter_style == "mandolin_arp":
            for s16 in range(0, 16, 2):
                p = arp_notes[(s16 // 2) % 4]
                note(start + s16, 3, p, 1, (66 if is_b else 50) * dyn)
        elif counter_style == "clav_funk":
            for s16, deg in ((0, 0), (2, third), (3, 7), (6, 10), (8, 0), (10, 7), (12, third), (14, 7)):
                note(start + s16, 3, root + 12 + deg, 1, (72 if is_b else 56) * dyn)

        # --- ch1: lead melody (A section bars 0-3, B section bars 4-7) ---
        if bar in (0, 1):
            phrase = t["call_a"]
        elif bar in (2, 3):
            phrase = t["ans_a"]
        elif bar in (4, 5):
            phrase = t["call_b"]
        else:
            phrase = t["ans_b"]
        rel = 16 * (bar % 2)
        for offs, ln, pitch in phrase:
            if rel <= offs < rel + 16:
                v = (94 if is_b else 88) * dyn
                note(start + offs - rel, 1, pitch, ln, v)

        # --- ch9: drums & percussion ---
        if bar in (0, 4):
            drum(start, CRASH, 2, (74 if bar == 0 else 82) * dyn)

        if drum_style == "arcade_light":
            for s16 in (0, 8, 10 if is_b else 0):
                drum(start + s16, KICK, 1, 78 * dyn)
            drum(start + 4, SNARE, 1, 66 * dyn)
            drum(start + 12, SNARE, 1, 68 * dyn)
            for s16 in range(0, 16, 2):
                drum(start + s16, OHAT if s16 == 14 else HAT, 1, (38 if s16 % 4 == 0 else 28) * dyn)
            if is_b:
                for s16 in (2, 6, 10, 14):
                    drum(start + s16, TAMB, 1, 40 * dyn)
            if bar in (3, 7):
                for k, tp in enumerate((TOM_HI, TOM_MID, TOM_LO, SNARE)):
                    drum(start + 12 + k, tp, 1, (64 + k * 6) * dyn)
        elif drum_style == "toms":
            drum(start + 0, KICK, 1, 92 * dyn)
            drum(start + 6, KICK, 1, 66 * dyn)
            drum(start + 10, KICK, 1, 78 * dyn)
            for s16, tp in zip((0, 4, 8, 12), TOMS):
                drum(start + s16, tp, 2, (68 if is_b else 58) * dyn)
            if is_b:
                drum(start + 4, SNARE, 1, 74 * dyn)
                drum(start + 12, SNARE, 1, 80 * dyn)
            for s16 in range(2, 16, 4):
                drum(start + s16, RIDE if is_b else HAT, 1, 34 * dyn)
            if bar in (3, 7):
                for k, tp in enumerate((TOM_HI, TOM_MID, TOM_LO, TOM_FL)):
                    drum(start + 12 + k, tp, 1, (74 + k * 5) * dyn)
        elif drum_style == "surf":
            for s16 in (0, 4, 8, 12):
                drum(start + s16, KICK, 1, 90 * dyn)
            drum(start + 4, SNARE, 1, 96 * dyn)
            drum(start + 12, SNARE, 1, 98 * dyn)
            drum(start + 15, SNARE, 1, 46 * dyn)  # ghost lift
            for s16 in range(0, 16, 2):
                cym = RIDE if is_b else (OHAT if s16 == 14 else HAT)
                drum(start + s16, cym, 1, 48 * dyn)
            if bar in (3, 7):
                for k in range(4):
                    drum(start + 12 + k, SNARE if k < 2 else TOM_LO, 1, (82 + k * 6) * dyn)
        elif drum_style == "punk":
            for s16 in (0, 6, 8, 14 if is_b else 0):
                drum(start + s16, KICK, 1, 98 * dyn)
            drum(start + 4, SNARE, 1, 102 * dyn)
            drum(start + 12, SNARE, 1, 104 * dyn)
            for s16 in range(16):
                drum(start + s16, OHAT if s16 == 14 else HAT, 1, (54 if s16 % 4 == 0 else 30) * dyn)
            if is_b:
                for s16 in (4, 12):
                    drum(start + s16, TAMB, 1, 48 * dyn)
            if bar in (3, 7):
                for k, tp in enumerate((TOM_HI, TOM_MID, TOM_LO)):
                    drum(start + 13 + k, tp, 1, 78 * dyn)
        elif drum_style == "machine":
            for s16 in (0, 4, 8, 12):
                drum(start + s16, KICK, 1, 104 * dyn)
            drum(start + 4, SNARE, 1, 96 * dyn)
            drum(start + 12, SNARE, 1, 98 * dyn)
            if is_b:
                drum(start + 4, CLAP, 1, 66 * dyn)
                drum(start + 12, CLAP, 1, 70 * dyn)
            for s16 in range(16):
                drum(start + s16, OHAT if s16 == 14 else HAT, 1, (50 if s16 % 2 == 0 else 28) * dyn)
            if bar in (3, 7):
                drum(start + 14, SNARE, 1, 86 * dyn)
                drum(start + 15, SNARE, 1, 94 * dyn)
        elif drum_style == "adventure":
            for s16 in (0, 6, 8, 10):
                drum(start + s16, KICK, 1, (90 if s16 in (0, 8) else 70) * dyn)
            drum(start + 4, SNARE, 1, 92 * dyn)
            drum(start + 12, SNARE, 1, 96 * dyn)
            for s16 in range(0, 16, 2):
                drum(start + s16, RIDE if is_b else (OHAT if s16 == 14 else HAT), 1, 46 * dyn)
            for s16 in (2, 6, 10, 14):
                drum(start + s16, SHAKER, 1, 44 * dyn)
            if bar in (3, 7):
                for k, tp in enumerate((TOM_HI, TOM_MID, TOM_LO, SNARE)):
                    drum(start + 12 + k, tp, 1, 80 * dyn)
        elif drum_style == "tarantella_drums":
            for s16 in (0, 6, 8, 14):
                drum(start + s16, KICK, 1, 92 * dyn)
            drum(start + 4, SNARE, 1, 96 * dyn)
            drum(start + 12, SNARE, 1, 98 * dyn)
            for s16 in range(0, 16, 2):
                drum(start + s16, TAMB, 1, (64 if s16 % 4 == 2 else 40) * dyn)
            if bar in (3, 7):
                for k, tp in enumerate((SNARE, TOM_HI, TOM_MID, TOM_LO)):
                    drum(start + 12 + k, tp, 1, 80 * dyn)
        elif drum_style == "disco_funk":
            for s16 in (0, 4, 8, 12):
                drum(start + s16, KICK, 1, 94 * dyn)
            drum(start + 10, KICK, 1, 70 * dyn)
            drum(start + 4, SNARE, 1, 94 * dyn)
            drum(start + 12, SNARE, 1, 98 * dyn)
            drum(start + 12, CLAP, 1, 60 * dyn)
            for s16 in range(16):
                drum(start + s16, OHAT if s16 in (6, 14) else HAT, 1, (50 if s16 % 2 == 0 else 28) * dyn)
            if is_b:
                for s16 in (0, 4, 8, 12):
                    drum(start + s16, COWBELL, 1, 46 * dyn)
            if bar in (3, 7):
                for k, tp in enumerate((SNARE, TOM_HI, TOM_MID, SNARE)):
                    drum(start + 12 + k, tp, 1, 82 * dyn)

    return events


def render(t):
    name, bpm = t["name"], t["bpm"]
    synth = new_synth(settings)
    assert load_bank(synth, SOUNDFONT.encode(), 1) >= 0, SOUNDFONT
    for ch, (gmp, (vol, rev, cho, mod)) in enumerate(zip(t["progs"], t["mix"])):
        program(synth, ch, gmp)
        cc(synth, ch, 7, vol)   # channel volume
        cc(synth, ch, 91, rev)  # reverb send
        cc(synth, ch, 93, cho)  # chorus send
        cc(synth, ch, 1, mod)   # subtle vibrato modulation
    cc(synth, 9, 7, t["drum_vol"])
    cc(synth, 9, 91, 22)

    events = build_events(t)
    frames = round(RATE * STEPS * 60 / bpm / 4)
    xfade = min(352, frames // 32)  # ~16 ms loop-seam crossfade

    # Render warm-up cycle (0), main loop (1), and a tiny tail into cycle 2
    # so reverb/sustain tails blend seamlessly across the loop wrap boundary.
    main_buf = []
    tail_buf = []
    for cycle in range(3):
        steps_this = STEPS if cycle < 2 else 4
        for step in range(steps_this):
            for ch, pitch, velocity in sorted(events[step], key=lambda e: e[2]):
                if velocity:
                    on(synth, ch, pitch, velocity)
                else:
                    off(synth, ch, pitch)
            n = round((step + 1) * frames / STEPS) - round(step * frames / STEPS)
            stereo = (C.c_short * (2 * n))()
            write(synth, n, stereo, 0, 2, stereo, 1, 2)
            if cycle == 1:
                main_buf.extend((stereo[i] + stereo[i + 1]) * 0.5 for i in range(0, 2 * n, 2))
            elif cycle == 2:
                tail_buf.extend((stereo[i] + stereo[i + 1]) * 0.5 for i in range(0, 2 * n, 2))
                if len(tail_buf) >= xfade:
                    break
    free(synth)

    # Blend the post-loop tail into the start of the loop for click-free wrap.
    nxf = min(xfade, len(tail_buf), len(main_buf))
    for i in range(nxf):
        u = i / float(nxf)
        main_buf[i] = main_buf[i] * u + tail_buf[i] * (1.0 - u)

    # Circular steady-state high-pass (~39 Hz) removes sub-rumble & DC offset
    # without introducing any step discontinuity at sample 0.
    hp = 0.0
    alpha = 0.989
    warm = min(2048, len(main_buf))
    prev_x = main_buf[-warm]
    for x in main_buf[-warm:]:
        hp = alpha * (hp + x - prev_x)
        prev_x = x
    for i in range(len(main_buf)):
        x = main_buf[i]
        hp = alpha * (hp + x - prev_x)
        prev_x = x
        main_buf[i] = hp

    # Loudness-normalize by RMS across all tracks, then smooth warm soft-clip.
    rms0 = (sum(x * x for x in main_buf) / max(len(main_buf), 1)) ** 0.5
    gain = min(18.0, 4800.0 / max(rms0, 1.0))
    pcm = array.array("h", (round(25500.0 * math.tanh(x * gain / 25500.0)) for x in main_buf))

    peak = max(map(abs, pcm))
    seam = abs(pcm[0] - pcm[-1])
    secs = len(pcm) / RATE
    seg = len(pcm) // 8
    rms = [round((sum(int(x) * int(x) for x in pcm[b * seg:(b + 1) * seg]) / max(seg, 1)) ** 0.5)
           for b in range(8)]
    print(f"{name:8s}: {secs:4.1f}s {len(pcm)*2/1024:5.0f}KB peak {peak:5d} seam {seam:4d} gain {gain:4.2f} barRMS {rms}")
    if sys.byteorder == "little":
        pcm.byteswap()
    (OUT / (name + ".pcm")).write_bytes(pcm.tobytes())


if __name__ == "__main__":
    wanted = set(sys.argv[1:])
    for track in TRACKS:
        if not wanted or track["name"] in wanted:
            render(track)
