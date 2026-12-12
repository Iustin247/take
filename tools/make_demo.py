#!/usr/bin/env python3
"""Writes resources/demo/low_water.json: the demo song "Low Water" (docs/SPEC.md section 13).

16 bars, 96 BPM, 4/4, D minor. Intro 1-4, Verse 5-8, Chorus 9-12, Outro 13-16.
Tracks: a Rhythm group (Drums audio, Drum machine), Synth bass, Felt piano, Guitar, Lead vocal.

The "recordings" are not stored as audio. Each audio ASSET carries a RECIPE (a synthesized kit,
plucked strings or a formant voice, with its notes) and TAKE renders it when the demo is opened.
They are labelled as demo material. The output is deterministic: run it again and the file is the
same.

Usage:  python tools/make_demo.py
"""

import json
import pathlib
import random

Q = 960            # ticks per quarter note
BAR = 4 * Q
SECONDS_PER_BAR = 2.5   # at 96 BPM

ROOT = pathlib.Path(__file__).resolve().parent.parent
OUT = ROOT / "resources" / "demo" / "low_water.json"

CHORDS = ["Dm", "Bb", "F", "C",      # Intro
          "Dm", "Bb", "F", "C",      # Verse
          "Bb", "C", "Am", "Dm",     # Chorus
          "Dm", "Bb", "C", "Dm"]     # Outro

BASS_ROOT = {"Dm": 38, "Bb": 34, "F": 41, "C": 36, "Am": 33}
PIANO = {"Dm": [62, 65, 69], "Bb": [62, 65, 70], "F": [60, 65, 69], "C": [60, 64, 67], "Am": [60, 64, 69]}
GUITAR = {"Dm": [50, 57, 62, 65], "Bb": [46, 53, 58, 62, 65], "F": [53, 57, 60, 65],
          "C": [48, 52, 55, 60, 64], "Am": [45, 52, 57, 60, 64]}


class Ids:
    def __init__(self):
        self.n = 0

    def __call__(self, prefix):
        self.n += 1
        return f"{prefix}{self.n}"


new_id = Ids()


def node(kind, props=None, children=None):
    n = {"type": kind}
    if props:
        n["props"] = props
    if children:
        n["children"] = children
    return n


def note(p, t, d, v, ot=None):
    props = {"id": new_id("n"), "p": p, "t": t, "d": d, "v": v}
    props["ot"] = t if ot is None else ot
    return node("NOTE", props)


def recipe_note(p, t, d, v):
    return node("NOTE", {"p": p, "t": t, "d": d, "v": v})


def track(name, family, kind, children, **props):
    p = {"id": new_id("t"), "name": name, "family": family, "kind": kind}
    p.update(props)
    return node("TRACK", p, children)


def clip(name, start_bar, bars, children=None, **props):
    p = {"id": new_id("c"), "name": name, "start": (start_bar - 1) * BAR, "length": bars * BAR}
    p.update(props)
    return node("CLIP", p, children)


def take(label, source, notes=None, **props):
    p = {"id": new_id("k"), "label": label, "source": source}
    p.update(props)
    return node("TAKE", p, notes)


def with_active(clip_node, take_node):
    clip_node["props"]["activeTake"] = take_node["props"]["id"]
    return clip_node


# ---- Recordings (recipes) ----------------------------------------------------------------------------

def kit_recipe(rng):
    """12 bars from bar 5: kick, snare, hats, a fill at the end of the verse, a little human timing."""
    notes = []
    for bar in range(12):
        bar_notes = []
        for t in (0, Q + Q // 2, 2 * Q):
            bar_notes.append((36, t, 400, 110 if t == 0 else 95))
        for t in (Q, 3 * Q):
            bar_notes.append((38, t, 300, 105))
        for i in range(8):
            if bar == 3 and i >= 6:
                continue
            bar_notes.append((42, i * Q // 2, 120, 88 if i % 2 == 0 else 58))
        if bar == 3:   # fill into the chorus
            for i in range(4):
                bar_notes.append((38, 3 * Q + i * Q // 4, 150, 70 + 10 * i))
        for p, t, d, v in bar_notes:
            jitter = rng.randint(-8, 8) if (bar > 0 or t > 0) else 0
            notes.append(recipe_note(p, bar * BAR + t + jitter, d, v + rng.randint(-6, 6)))
    return notes

def guitar_recipe(rng):
    """8 bars from bar 9: strummed chords on 1, 2&, 3 and 4."""
    notes = []
    for bar in range(8):
        chord = GUITAR[CHORDS[8 + bar]]
        for beat_t, v, down in ((0, 96, True), (Q + Q // 2, 74, False), (2 * Q, 90, True), (3 * Q, 70, False)):
            strings = chord if down else list(reversed(chord))
            start = bar * BAR + beat_t + rng.randint(-6, 6)
            for i, p in enumerate(strings):
                notes.append(recipe_note(p, start + i * 14, 880, v - i * 3))
    return notes


VERSE_MELODY = [(0, 900, 69), (960, 900, 69), (1920, 900, 67), (2880, 900, 65),
                (3840, 1800, 62), (5760, 900, 65), (6720, 900, 67),
                (7680, 2700, 69), (10560, 900, 72),
                (11520, 3000, 69)]

CHORUS_MELODY = [(0, 900, 74), (960, 900, 72), (1920, 1800, 70),
                 (3840, 900, 72), (4800, 900, 70), (5760, 1800, 69),
                 (7680, 900, 69), (8640, 900, 67), (9600, 900, 65), (10560, 900, 64),
                 (11520, 2880, 62)]


def vocal_recipe(melody, rng, spread):
    notes = []
    for t, d, p in melody:
        jitter = rng.randint(-spread, spread) if t > 0 else rng.randint(0, spread)
        notes.append(recipe_note(p, t + jitter, d, 96 + rng.randint(-10, 8)))
    return notes


def asset(file_name, label, kind, seed, peak_db, length_bars, notes):
    a = node("ASSET", {"id": new_id("a"), "file": file_name, "name": label, "channels": 1,
                       "sampleRate": 48000.0, "samples": 0, "demo": True},
             [node("RECIPE", {"kind": kind, "seed": seed, "peakDb": peak_db, "lengthBars": length_bars}, notes)])
    return a


def audio_take(label, asset_node, offset_seconds):
    return take(label, "demo", asset=asset_node["props"]["id"], assetOffset=float(offset_seconds))


# ---- The song ----------------------------------------------------------------------------------------

def build():
    rng = random.Random(1996)

    # Sounds this project uses (the app fills in the factory values).
    patches = {name: node("PATCH", {"id": new_id("p"), "name": name})
               for name in ("Round Bass", "Felt Keys", "Round Kick", "Wood Rim", "Tight Hat")}

    def pid(name):
        return patches[name]["props"]["id"]

    # Drum machine patterns.
    p_sparse = node("PATTERN", {"id": new_id("q"), "name": "Sparse",
                                "s0": "9000000000000000", "s1": "0000000000000000", "s2": "0050005000500050",
                                "swing": 0.0, "chance": "9" * 48, "ratchets": "1" * 48})
    p_groove = node("PATTERN", {"id": new_id("q"), "name": "Groove",
                                "s0": "0000000000000000", "s1": "0000500000005000", "s2": "4040504040405045",
                                "swing": 0.25, "chance": "9" * 32 + "9969996999699969",
                                "ratchets": "1" * 32 + "1" * 15 + "2"})
    p_fill = node("PATTERN", {"id": new_id("q"), "name": "Fill",
                              "s0": "0000000000000000", "s1": "0000500000506067", "s2": "4040404040404040",
                              "swing": 0.25, "chance": "9" * 48, "ratchets": "1" * 16 + "1" * 13 + "212" + "1" * 16})

    def pq(p):
        return p["props"]["id"]

    # Recordings
    a_drums = asset("Drums demo.wav", "Drums (demo recording)", "kit", 7, -3.0, 12, kit_recipe(rng))
    a_guitar = asset("Guitar demo.wav", "Guitar (demo recording)", "pluck", 9, -5.0, 8, guitar_recipe(rng))
    a_verse = asset("Vocal verse demo.wav", "Verse vocal (demo recording)", "voice", 11, -0.1, 4,
                    vocal_recipe(VERSE_MELODY, rng, 10))
    a_ch = [asset(f"Vocal chorus take {i} demo.wav", f"Chorus vocal take {i} (demo recording)", "voice", 20 + i, -4.0, 4,
                  vocal_recipe(CHORUS_MELODY, rng, 28 - 8 * i))
            for i in (1, 2, 3)]

    # Rhythm group
    rhythm = track("Rhythm", "group", "group", [], gainDb=-1.0)
    rhythm_id = rhythm["props"]["id"]

    # Drums (audio): one recording from bar 5, cut into three regions. The chorus region is locked.
    drum_clips = []
    for name, start, offset, locked in (("Verse drums", 5, 0.0, False), ("Chorus drums", 9, 10.0, True),
                                        ("Outro drums", 13, 20.0, False)):
        t = audio_take("Demo take", a_drums, offset)
        drum_clips.append(with_active(clip(name, start, 4, [t], locked=locked), t))
    drums = track("Drums", "drums", "audio", [node("CLIPS", None, drum_clips)], group=rhythm_id, gainDb=-3.0)

    # Drum machine: patterns, plus two live grid scenes.
    rows = node("ROWS", None, [node("ROW", {"name": "Kick", "patch": pid("Round Kick"), "pitch": 36}),
                               node("ROW", {"name": "Rim", "patch": pid("Wood Rim"), "pitch": 37}),
                               node("ROW", {"name": "Hat", "patch": pid("Tight Hat"), "pitch": 42})])
    dm_clips = [clip("Intro beat", 1, 4, pattern=pq(p_sparse)),
                clip("Groove", 5, 8, pattern=",".join([pq(p_groove)] * 3 + [pq(p_fill)])),
                clip("Outro beat", 13, 4, pattern=",".join([pq(p_groove)] * 3 + [pq(p_sparse)]))]
    dm_cells = [clip("Groove loop", 1, 1, pattern=pq(p_groove), scene=0),
                clip("Sparse loop", 1, 1, pattern=pq(p_sparse), scene=1)]
    drum_machine = track("Drum machine", "drumMachine", "drums",
                         [rows, node("CLIPS", None, dm_clips), node("CELLS", None, dm_cells)],
                         group=rhythm_id, gainDb=-4.0, pan=0.1)

    # Synth bass: eighth notes on the root, from bar 5.
    def bass_notes(first_bar, bars):
        notes = []
        for b in range(bars):
            root = BASS_ROOT[CHORDS[first_bar - 1 + b]]
            for i in range(8):
                p = root + (12 if i == 2 else 7 if i == 6 else 0)
                notes.append(note(p, b * BAR + i * Q // 2, 420, 100 if i % 2 == 0 else 84))
        return notes

    bass_clips = []
    for name, start in (("Verse bass", 5), ("Chorus bass", 9), ("Outro bass", 13)):
        t = take("Take 1", "drawn", bass_notes(start, 4))
        bass_clips.append(with_active(clip(name, start, 4, [t]), t))

    def pulse(chord):
        notes = [note(BASS_ROOT[chord], i * Q // 2, 420, 96) for i in range(8)]
        return notes

    t_dm, t_bb = take("Take 1", "drawn", pulse("Dm")), take("Take 1", "drawn", pulse("Bb"))
    bass_cells = [with_active(clip("Dm pulse", 1, 1, [t_dm], scene=0), t_dm),
                  with_active(clip("Bb pulse", 1, 1, [t_bb], scene=1), t_bb)]
    bass = track("Synth bass", "bass", "midi", [node("CLIPS", None, bass_clips), node("CELLS", None, bass_cells)],
                 patch=pid("Round Bass"), gainDb=-2.0)

    # Felt piano: a slightly late performance (each note 20 to 55 ticks behind the beat).
    piano_clips = []
    for name, start in (("Intro piano", 1), ("Verse piano", 5), ("Chorus piano", 9), ("Outro piano", 13)):
        notes = []
        for b in range(4):
            chord = CHORDS[start - 1 + b]
            late = rng.randint(20, 55)
            notes.append(note(BASS_ROOT[chord] + 12, b * BAR + late, 3500, 78))
            for beat in (0, 2):
                late = rng.randint(20, 55)
                for i, p in enumerate(PIANO[chord]):
                    notes.append(note(p, b * BAR + beat * Q + late + i * 6, 1750, 74 + rng.randint(-6, 10)))
        t = take("Take 1", "recorded", notes)
        piano_clips.append(with_active(clip(name, start, 4, [t]), t))
    piano = track("Felt piano", "keys", "midi", [node("CLIPS", None, piano_clips)],
                  patch=pid("Felt Keys"), gainDb=-3.0, pan=-0.15, reverbSend=0.2)

    # Guitar (audio) from the chorus.
    guitar_clips = []
    for name, start, offset in (("Chorus guitar", 9, 0.0), ("Outro guitar", 13, 10.0)):
        t = audio_take("Demo take", a_guitar, offset)
        guitar_clips.append(with_active(clip(name, start, 4, [t], fadeOut=0.02), t))
    guitar = track("Guitar", "guitar", "audio", [node("CLIPS", None, guitar_clips)],
                   gainDb=-5.0, pan=0.35, reverbSend=0.15)

    # Lead vocal: a hot verse phrase, and three takes of the chorus.
    t_verse = audio_take("Demo take", a_verse, 0.0)
    verse_clip = with_active(clip("Verse vocal", 5, 4, [t_verse], fadeIn=0.01, fadeOut=0.05), t_verse)
    chorus_takes = [audio_take(f"Take {i}", a_ch[i - 1], 0.0) for i in (1, 2, 3)]
    chorus_clip = with_active(clip("Chorus vocal", 9, 4, chorus_takes, fadeIn=0.01, fadeOut=0.05), chorus_takes[1])
    vocal = track("Lead vocal", "vocals", "audio", [node("CLIPS", None, [verse_clip, chorus_clip])],
                  gainDb=-2.0, reverbSend=0.25, echoSend=0.12, compOn=True, compThresh=-16.0)

    sections = [node("SECTION", {"id": new_id("s"), "name": name, "start": (b - 1) * BAR, "end": (b + 3) * BAR})
                for name, b in (("Intro", 1), ("Verse", 5), ("Chorus", 9), ("Outro", 13))]

    project = node("PROJECT", {
        "title": "Low Water", "bpm": 96.0, "tsNum": 4, "tsDen": 4, "keyTonic": 2, "keyMinor": True,
        "lengthBars": 16, "loopOn": False, "loopStart": 8 * BAR, "loopEnd": 12 * BAR, "playhead": 0,
        "countIn": 0, "punchOn": False, "punchIn": 8 * BAR, "punchOut": 12 * BAR,
        "reverbReturnDb": -6.0, "echoReturnDb": -9.0, "mainGainDb": -5.0,   # headroom: the master stays below -1 dBTP
        "scaleRoot": 2, "scaleType": "minor"}, [
        node("SECTIONS", None, sections),
        node("TRACKS", None, [rhythm, drums, drum_machine, bass, piano, guitar, vocal]),
        node("ASSETS", None, [a_drums, a_guitar, a_verse] + a_ch),
        node("PATCHES", None, list(patches.values())),
        node("PATTERNS", None, [p_sparse, p_groove, p_fill]),
        node("SNAPSHOTS"),
        node("COMMENTS"),
    ])
    return {"format": "take", "version": 1, "project": project}


def main():
    OUT.parent.mkdir(parents=True, exist_ok=True)
    text = json.dumps(build(), indent=1, ensure_ascii=True) + "\n"
    OUT.write_text(text, encoding="utf-8", newline="\n")
    print(f"wrote {OUT.relative_to(ROOT)} ({len(text)} bytes)")


if __name__ == "__main__":
    main()
