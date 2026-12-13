# TAKE, web edition

A music studio in the browser that writes every song twice. You describe the song, TAKE writes Take 01 and Take 02,
you play them against each other, keep one or keep the best sections of both, edit the notes, and export.
Built at HACKSTAGE (Bucharest, 12–13 December 2026) next to the TAKE desktop app in this repository.

## Run it

It is plain HTML, CSS and JavaScript: no build step, no install, no API key, no network.

```powershell
python -m http.server 8765 --directory web
```

Then open http://localhost:8765. (Opening `index.html` straight from disk also works in Chrome and Edge; a local
server is the safer choice for the demo.) Any static host works too, such as GitHub Pages.

## What it does

| Screen | What works |
|---|---|
| Projects | The demo project “Dark Trap in F# Minor” (always opens fresh), your projects saved in this browser, delete. |
| Brief | Song name, what it is about, genre, mood, tempo, key, instruments, energy, free notes, four presets. The right side shows, as you type, how TAKE reads the brief: tempo, key, chords, and which words changed what. |
| Compare | Both takes drawn as notes per instrument, play either, switch A/B while it plays (keys 1 and 2) without restarting, sections, note counts, melody range, length, Keep. |
| Take folder | Comp lane over Take 01 and Take 02. Click or drag across sections of a take to use them; comp all instruments or one at a time; use one take everywhere; undo. The comp is what plays under “Comp” and what you export. |
| Studio | Drums, Bass, Keys, Melody and Vocals with mute, solo and volume; regions show which take plays in each section. Click a track for its piano roll: click to add, drag to move or change pitch, drag the end to stretch, Delete removes. A note goes into the take that plays at that spot. Record a vocal over the comp from the microphone. |
| Keyboard | The song's scale on A to K (every key fits), Z/X for octave, a USB/MIDI keyboard through Web MIDI, and “Write while playing” to record what you play into the comp. |
| Export | WAV (44.1 kHz, 16-bit stereo, rendered offline, includes the vocal), Standard MIDI file (one track per instrument), the project as JSON, and a Markdown summary of the brief, the takes and the comp. |

Space plays and pauses; Ctrl+Z undoes, Ctrl+Shift+Z redoes; “Two more” replaces both takes (undoable).

## How it is built

- `music.js`: the brief interpreter and the composer. `interpret()` turns the brief into decisions (tempo, key and
  mode, a chord progression, energy, drum style) and records which words caused each one. `generate()` writes two
  takes from two characters on the same key and chords, so any section of one fits next to any section of the other:
  - **Take 01**: spacious, melodic, atmospheric. Intro, Hook, Verse, Hook. Half-time drums with room, long 808
    notes, a slow bell arpeggio, a flute motif with long notes and an answering phrase.
  - **Take 02**: aggressive, rhythmic, percussive. Starts on the hook: Hook, Verse, Break, Hook. Syncopated kicks,
    16th hats with triplet rolls, open hats and rims, a bouncing 808 with octave slides, bell stabs, a shorter,
    higher melody, and a verse left to the drums.
  - Everything is seeded: the same brief and seed always give the same takes.
  - The data is plain JSON: per take, per instrument, notes `{p: MIDI pitch, t: start in 16ths, d: length, v: velocity}`.
    The comp is, per instrument, which take plays each of the four sections. `arrangement()` resolves what plays.
- `audio.js`: Web Audio. Every sound is synthesised: kick, snare, clap, hats, rim and crash from noise and sines, an
  808 with drive and glide, an FM bell, a breathy flute with vibrato, a generated reverb. A look-ahead scheduler
  (25 ms timer, 120 ms ahead) plays the arrangement and reads it again on every tick, which is why A/B switching and
  comp changes are heard straight away. The WAV bounce renders the same voices in an `OfflineAudioContext`.
  `exportMidi()` writes a type-1 MIDI file by hand.
- `app.js`: the screens, canvases, editing, undo (snapshots of the takes and comp), Web MIDI, microphone recording,
  and the exports.
- Fonts: IBM Plex Sans and Mono (SIL Open Font License, `fonts/OFL.txt`).

## AI: what is and isn't in this edition

The web edition's composer is rule-based. There is no model in the browser, and it sends nothing anywhere; the
brief side panel says so. The AI engines are in the TAKE desktop app in this repository: a music model that runs
on the user's PC (the Anticipatory Music Transformer, `stanford-crfm/music-small-800k`, through a local Python
worker) and Gemini with the user's own key. Both answer in the same note format, and the desktop app clamps and
checks every answer before it reaches the song.

## Limits

- Four sections of four bars (16 bars). Comping is by section, not by any bar range (the desktop app comps audio at
  any range).
- Projects are saved in the browser's local storage; the vocal recording is kept only until the page closes (it is
  in the WAV export).
- Web MIDI needs Chrome or Edge. Microphone recording needs permission.
- Played notes in “Write while playing” are rounded to 32nd notes.
