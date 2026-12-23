"""Render Boss Rush's eight-bar loops using FluidSynth and TimGM6mb.

Each track is a proper 8-bar arrangement on a 16th-note grid:
  ch0 bass (style per track), ch1 lead melody (call bars 0-1, answer 2-3,
  repeat 4-7), ch2 comp (pad / stabs / brass), ch9 drums (per-track groove).
Tracks: title (96, C major), kraken (108, Dm tribal toms), megajaw (134,
surf rock), grindz (148, skate punk), robot (126, mechanical synth loop).
Output: data/<name>.pcm, 22050 Hz mono s16, loop-ready (rendered for a
warm-up cycle first so reverb tails carry across the seam).
"""
import array
import ctypes as C
from ctypes.util import find_library
from pathlib import Path
import sys

RATE = 22050
SOUNDFONT = "/usr/share/sounds/sf2/TimGM6mb.sf2"
OUT = Path(__file__).resolve().parents[1] / "data"
STEPS = 128  # 8 bars x 16 steps

# (name, bpm, (bass, lead, comp) GM programs, chords[(bass_root, third)] x8,
#  bass_style, comp_style, drum_style, call, answer)
# Phrases run over 32 steps (2 bars): (step, duration, midi).
TRACKS = [
    ("title", 96, (32, 73, 48),
     [(36, 4), (33, 3), (41, 4), (43, 4)] * 2, "half", "pad", "soft",
     [(0, 4, 72), (4, 2, 76), (6, 2, 79), (8, 4, 81), (12, 4, 79),
      (16, 3, 76), (19, 2, 74), (21, 2, 72), (24, 8, 69)],
     [(0, 4, 76), (4, 4, 79), (8, 3, 81), (11, 2, 79), (13, 2, 76),
      (16, 4, 74), (20, 2, 72), (24, 8, 67)]),
    ("kraken", 108, (35, 68, 48),
     [(38, 3), (38, 3), (46, 4), (45, 4)] * 2, "drone", "swell", "toms",
     [(0, 6, 69), (6, 2, 65), (8, 4, 62), (12, 4, 64),
      (16, 6, 65), (22, 2, 69), (24, 8, 70)],
     [(0, 6, 69), (6, 2, 67), (8, 8, 65),
      (16, 2, 64), (18, 2, 62), (20, 2, 60), (24, 8, 62)]),
    ("megajaw", 134, (33, 27, 29),
     [(45, 3), (41, 4), (43, 4), (40, 4)] * 2, "surf", "stab", "surf",
     [(0, 2, 69), (2, 2, 72), (4, 2, 76), (6, 2, 79), (8, 4, 81),
      (12, 2, 79), (14, 2, 76), (16, 2, 74), (18, 2, 72), (20, 4, 69),
      (24, 4, 71), (28, 4, 72)],
     [(0, 2, 76), (2, 2, 79), (4, 2, 81), (6, 4, 79), (10, 2, 76),
      (12, 2, 74), (16, 2, 72), (18, 2, 69), (20, 4, 67), (24, 8, 69)]),
    ("grindz", 148, (33, 30, 56),
     [(45, 3), (41, 4), (43, 4), (45, 3), (45, 3), (41, 4), (43, 4), (40, 4)],
     "gallop", "brass", "punk",
     [(0, 1, 57), (1, 1, 57), (2, 2, 60), (4, 1, 57), (6, 2, 62),
      (8, 1, 57), (9, 1, 60), (10, 2, 62), (12, 2, 64), (14, 2, 62),
      (16, 1, 57), (17, 1, 57), (18, 2, 60), (20, 1, 62), (22, 2, 64),
      (24, 4, 65), (28, 4, 62)],
     [(0, 1, 57), (1, 1, 57), (2, 2, 60), (4, 1, 57), (6, 2, 62),
      (8, 1, 60), (9, 1, 62), (10, 2, 64), (12, 3, 67),
      (16, 1, 57), (17, 1, 57), (18, 2, 60), (20, 2, 59), (22, 2, 60),
      (24, 6, 57)]),
    ("robot", 126, (38, 80, 61),
     [(38, 3), (46, 4), (43, 3), (45, 4)] * 2, "ostinato", "synthstab", "machine",
     [(0, 1, 62), (3, 1, 62), (6, 1, 65), (8, 1, 69), (11, 1, 65),
      (12, 2, 62), (14, 2, 66), (16, 1, 62), (19, 1, 64), (22, 1, 65),
      (24, 1, 69), (27, 1, 70), (28, 2, 69), (30, 2, 66)],
     [(0, 1, 62), (3, 1, 62), (6, 1, 65), (8, 1, 69), (11, 1, 68),
      (12, 2, 67), (14, 2, 65), (16, 1, 64), (19, 1, 62), (22, 1, 65),
      (24, 1, 69), (27, 1, 74), (28, 4, 70)]),
    ("park", 124, (33, 65, 56),
     [(43, 4), (40, 3), (36, 4), (38, 4)] * 2, "surf", "brass", "surf",
     [(0, 2, 67), (2, 2, 71), (4, 2, 74), (6, 2, 76), (8, 4, 74),
      (12, 2, 71), (14, 2, 67), (16, 2, 64), (18, 2, 67), (20, 4, 71),
      (24, 4, 69), (28, 4, 67)],
     [(0, 2, 74), (2, 2, 76), (4, 2, 79), (6, 2, 76), (8, 4, 74),
      (12, 2, 71), (14, 2, 69), (16, 2, 67), (18, 2, 69), (20, 4, 71),
      (24, 8, 67)]),
    ("bakery", 152, (32, 21, 45),
     [(40, 3), (40, 3), (45, 3), (47, 4), (40, 3), (36, 4), (38, 4), (47, 4)],
     "gallop", "stab", "punk",
     [(0, 2, 76), (2, 1, 79), (3, 1, 76), (4, 2, 74), (6, 2, 71),
      (8, 2, 72), (10, 2, 74), (12, 4, 76),
      (16, 2, 79), (18, 1, 81), (19, 1, 79), (20, 2, 76), (22, 2, 74),
      (24, 4, 71), (28, 4, 76)],
     [(0, 2, 76), (2, 2, 79), (4, 2, 83), (6, 2, 81), (8, 2, 79),
      (10, 2, 76), (12, 4, 74),
      (16, 2, 72), (18, 2, 74), (20, 2, 76), (22, 2, 71),
      (24, 4, 74), (28, 4, 76)]),
]
BAR_DYN = [0.85, 0.95, 1.0, 1.0, 0.9, 1.0, 1.0, 1.05]

lib = C.CDLL(find_library("fluidsynth"))
ptr, num = C.c_void_p, C.c_int

def bind(name, result, *args):
    func = getattr(lib, name)
    func.argtypes, func.restype = args, result
    return func

settings = bind("new_fluid_settings", ptr)()
bind("fluid_settings_setnum", num, ptr, C.c_char_p, C.c_double)(
    settings, b"synth.sample-rate", RATE)
new_synth = bind("new_fluid_synth", ptr, ptr)
load_bank = bind("fluid_synth_sfload", num, ptr, C.c_char_p, num)
program = bind("fluid_synth_program_change", num, ptr, num, num)
on = bind("fluid_synth_noteon", num, ptr, num, num, num)
off = bind("fluid_synth_noteoff", num, ptr, num)
write = bind("fluid_synth_write_s16", num, ptr, num, ptr, num, num, ptr, num, num)
free = bind("delete_fluid_synth", None, ptr)

KICK, SNARE, HAT, OHAT, CRASH = 36, 38, 42, 46, 49
TOMS = [45, 43, 41, 43]  # rolling tom pattern (kraken)

def render(track):
    name, bpm, progs, chords, bass_style, comp_style, drum_style, call, answer = track
    synth = new_synth(settings)
    assert load_bank(synth, SOUNDFONT.encode(), 1) >= 0, SOUNDFONT
    for ch, gmp in enumerate(progs):
        program(synth, ch, gmp)
    events = [[] for _ in range(STEPS)]

    def note(step, ch, pitch, length, velocity):
        velocity = max(1, min(127, round(velocity)))
        events[step % STEPS].append((ch, pitch, velocity))
        events[(step + length) % STEPS].append((ch, pitch, 0))

    def drum(step, pitch, length, velocity):
        note(step, 9, pitch, length, velocity)

    for bar in range(8):
        root, third = chords[bar]
        dyn = BAR_DYN[bar]
        start = 16 * bar
        triad = lambda base: [base, base + third, base + 19]

        # --- bass (ch0)
        if bass_style == "half":
            note(start, 0, root, 7, 72 * dyn)
            note(start + 8, 0, root + 7, 7, 62 * dyn)
            if bar % 4 == 3:
                note(start + 14, 0, root + 2, 2, 66 * dyn)
        elif bass_style == "drone":
            note(start, 0, root, 10, 82 * dyn)
            note(start + 10, 0, root + 7, 6, 66 * dyn)
            if bar % 4 == 3:
                note(start + 12, 0, root + 5, 2, 70 * dyn)
                note(start + 14, 0, root + 7, 2, 70 * dyn)
        elif bass_style == "surf":
            for s8 in range(0, 16, 2):
                note(start + s8, 0, root + (12 if s8 % 4 == 2 else 0), 1,
                     (88 if s8 % 4 == 0 else 70) * dyn)
        elif bass_style == "gallop":
            for s16 in (0, 2, 3, 6, 8, 10, 11, 14):
                note(start + s16, 0, root + (12 if s16 in (6, 14) else 0), 1,
                     (92 if s16 % 4 == 0 else 78) * dyn)
        elif bass_style == "ostinato":
            for s16 in range(16):
                note(start + s16, 0, root + (12 if s16 % 8 == 6 else 0), 1,
                     (102 if s16 == 0 else 80) * dyn)

        # --- comp (ch2)
        if comp_style == "pad":
            for p in triad(root + 12):
                note(start, 2, p, 14, 36 * dyn)
            note(start + 8, 2, root + 31, 6, 28 * dyn)
        elif comp_style == "swell":
            for s16, ln, v in ((0, 6, 52), (8, 6, 46)):
                for p in triad(root + 12):
                    note(start + s16, 2, p, ln, v * dyn)
        elif comp_style == "stab":
            for s16 in (2, 6, 10, 14):
                for p in triad(root + 12):
                    note(start + s16, 2, p, 1, 56 * dyn)
        elif comp_style == "brass":
            for s16, ln in ((0, 2), (6, 2), (10, 2)):
                for p in triad(root + 24):
                    note(start + s16, 2, p, ln, 68 * dyn)
        elif comp_style == "synthstab":
            for s16, ln in ((0, 2), (7, 1), (10, 2)):
                for p in triad(root + 12):
                    note(start + s16, 2, p, ln, 64 * dyn)

        # --- lead melody (ch1): call over bars 0-1 and 4-5, answer over 2-3 and 6-7
        phrase = call if bar in (0, 1, 4, 5) else answer
        rel = 16 * (bar % 2)
        for offs, ln, pitch in phrase:
            if rel <= offs < rel + 16:
                note(start + offs - rel, 1, pitch, ln, 84 * dyn)

        # --- drums (ch9)
        if drum_style == "soft":
            drum(start + 0, KICK, 1, 68 * dyn); drum(start + 8, KICK, 1, 62 * dyn)
            drum(start + 4, SNARE, 1, 52 * dyn); drum(start + 12, SNARE, 1, 52 * dyn)
            for s16 in range(0, 16, 2):
                drum(start + s16, HAT, 1, 30 * dyn)
        elif drum_style == "toms":
            drum(start + 0, KICK, 1, 82 * dyn); drum(start + 10, KICK, 1, 64 * dyn)
            for s16, tp in zip((0, 4, 8, 12), TOMS):
                drum(start + s16, tp, 2, 52 * dyn)
            for s16 in range(2, 16, 4):
                drum(start + s16, HAT, 1, 16 * dyn)
            if bar % 4 == 3:
                for k, tp in enumerate((48, 47, 45, 43)):
                    drum(start + 12 + k, tp, 1, 68 * dyn)
        elif drum_style == "surf":
            for s16 in (0, 4, 8, 12):
                drum(start + s16, KICK, 1, 86 * dyn)
            drum(start + 4, SNARE, 1, 92 * dyn); drum(start + 12, SNARE, 1, 92 * dyn)
            for s16 in range(0, 16, 2):
                drum(start + s16, OHAT if s16 == 14 else HAT, 1, 42 * dyn)
        elif drum_style == "punk":
            drum(start + 0, KICK, 1, 96 * dyn); drum(start + 8, KICK, 1, 96 * dyn)
            drum(start + 6, KICK, 1, 72 * dyn)
            drum(start + 4, SNARE, 1, 100 * dyn); drum(start + 12, SNARE, 1, 100 * dyn)
            for s16 in range(16):
                drum(start + s16, OHAT if s16 == 14 else HAT, 1,
                     (56 if s16 % 4 == 0 else 32) * dyn)
            if bar == 0:
                drum(start, CRASH, 2, 66 * dyn)
            if bar % 4 == 3:
                for k, tp in enumerate((48, 47, 45)):
                    drum(start + 13 + k, tp, 1, 66 * dyn)
        elif drum_style == "machine":
            for s16 in (0, 4, 8, 12):
                drum(start + s16, KICK, 1, 104 * dyn)
            drum(start + 4, SNARE, 1, 94 * dyn); drum(start + 12, SNARE, 1, 94 * dyn)
            for s16 in range(16):
                drum(start + s16, HAT, 1, (48 if s16 % 2 == 0 else 30) * dyn)
            if bar in (0, 4):
                drum(start, CRASH, 2, 72 * dyn)

    frames = round(RATE * STEPS * 60 / bpm / 4)
    pcm = array.array("h")
    for cycle in range(2):  # warm-up pass carries tails across the loop seam
        for step, notes in enumerate(events):
            for ch, pitch, velocity in sorted(notes, key=lambda e: e[2]):
                if velocity:
                    on(synth, ch, pitch, velocity)
                else:
                    off(synth, ch, pitch)
            n = round((step + 1) * frames / STEPS) - round(step * frames / STEPS)
            stereo = (C.c_short * (2 * n))()
            write(synth, n, stereo, 0, 2, stereo, 1, 2)
            if cycle:
                pcm.extend((stereo[i] + stereo[i + 1]) // 2 for i in range(0, 2 * n, 2))
    free(synth)
    # Loudness-normalize by RMS (equal peaks still sounded uneven between
    # tracks on TV speakers), then soft-clip so hot peaks saturate smoothly.
    import math
    rms0 = (sum(int(x) * int(x) for x in pcm) / max(len(pcm), 1)) ** 0.5
    gain = min(20.0, 4500 / max(rms0, 1.0))
    pcm = array.array("h", (round(24000 * math.tanh(x * gain / 24000.0)) for x in pcm))
    peak = max(map(abs, pcm))
    secs = len(pcm) / RATE
    seg = len(pcm) // 8
    rms = []
    for b in range(8):
        part = pcm[b * seg:(b + 1) * seg]
        rms.append(round((sum(int(x) * int(x) for x in part) / max(len(part), 1)) ** 0.5))
    print(f"{name}: {secs:.1f}s peak {peak} gain {gain:.2f} barRMS {rms}")
    if sys.byteorder == "little":
        pcm.byteswap()
    (OUT / (name + ".pcm")).write_bytes(pcm.tobytes())

if __name__ == "__main__":
    wanted = set(sys.argv[1:])
    for track in TRACKS:
        if not wanted or track[0] in wanted:
            render(track)
