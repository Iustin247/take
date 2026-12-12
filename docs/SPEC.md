# Build TAKE: a desktop music studio

You are building **TAKE**, a desktop DAW (digital audio workstation) for Windows, from an empty folder.
It is for musicians who record, edit, arrange, mix and finish songs. This document is the full
specification. Build it in the stages of section 16, and finish, test and look at each stage before
starting the next.

## 1. What matters most

1. **It really works.** Every control does what it says. No placeholders, fake meters, invented
   waveforms or made-up progress.
2. **Nothing is lost.** Every project edit is one undoable step. Processing audio makes a new take and
   keeps the original. Anything generated is heard first and added only when the user says so.
3. **One source of truth.** What is drawn is what is heard: playback, bounce, overviews, the oscilloscope
   and auditioning use the same functions.
4. **The audio thread is sacred.** No allocation, locks, file access or logging on it.
5. **Plain language.** Musicians' words, short labels, a tooltip with the shortcut on every control.
6. **Honest AI.** Always say which engine is at work. Rule-based features are labelled "not AI". Never
   switch engine silently, and never send anything online unless the user chose that.
7. **Original look.** Workflow ideas common to studio software are fine. Do not copy another product's
   artwork, icons, names or sounds.

If something is ambiguous, pick the simplest choice that fits these rules and carry on. Ask only before
spending money, sending data online, or downloading something large.

## 2. Technology

- C++20, **JUCE 8** (tag `8.0.17-security`; check it is still current), custom-drawn components.
- CMake + Ninja + MSVC (Visual Studio 2022), static runtime. Dependencies through FetchContent, pinned.
- **Catch2 v3** for unit tests.
- IBM Plex Sans and IBM Plex Mono (Regular, Medium), embedded with `juce_add_binary_data`. Include the OFL.
- Audio: WASAPI and DirectSound. No ASIO, no browser component, no Electron.
- A **Python worker** in a separate process for AI models only. The app is fully usable without Python.
- JUCE is AGPLv3 or commercial: say so in the README and ship the source with the binary.

```
CMakeLists.txt  cmake/Deps.cmake  tools/(build.cmd, package.ps1, setup_model.ps1, make_demo.py)
resources/(fonts, demo/low_water.json)   packaging/(README.txt, THIRD-PARTY.txt)
src/core     document, musical time, modifiers, workflows, patches, effects (no UI, no audio device)
src/engine   audio engine, synth, plan builder, offline renderer, recorder
src/assets   decoded audio, real min/max peaks
src/ai       words, sounds, plugins, song planner, composer, worker client, service
src/ui       session, commands, widgets, panes, editors, popups
src/app      main, window, screenshot mode, self-test
worker/take_worker   JSON-lines server and model adapters      tests/  worker/tests/
```
`take_lib` = core + engine + assets + ai. `take_ui` sits on top. `Take.exe` and `take_tests.exe` link them.

## 3. Musical time and the document

- `Tick` is int64 at **960 per quarter note**. `TempoMap` converts ticks, seconds and samples; `TimeAxis`
  converts ticks and pixels. Nothing else converts time. The counter reads `009.1.1` (bar.beat.16th).
- The project is a `juce::ValueTree` with a `juce::UndoManager`, owned by the message thread. One helper
  module knows the property names.

```
PROJECT {title bpm tsNum tsDen keyTonic keyMinor lengthBars loopOn loopStart loopEnd playhead countIn
         punchOn punchIn punchOut reverbReturnDb echoReturnDb scaleRoot scaleType}
  SECTIONS > SECTION {id name start end}
  TRACKS > TRACK {id name family colour kind(audio|midi|drums|group) group collapsed patch input monitor arm
                  gainDb pan mute solo locked height showAuto autoParam eqLow eqMid eqHigh compOn compThresh
                  delayMix delayFb reverbSend echoSend}
     ROWS > ROW {name patch pitch}                      drum machine pads
     CLIPS > CLIP {id name start length offset locked mute activeTake gainDb fadeIn fadeOut fadeInCurve
                   fadeOutCurve transpose velScale qGrid qStrength pattern}        a "region"
               TAKE {id label source asset assetOffset} > NOTE {id p t d v ot}
               COMP > SEG
     CELLS > CLIP {... scene}                           live grid loops
     AUTOMATION > LANE {param} > POINT {t v}
     INSERTS > INSERT {id fx fxOn p0 p1 p2 ...}         plugins, see section 9
     SAMPLER {smode asset rootKey firstKey sampleFrom sampleTo slices attackMs releaseMs oneShot}
  ASSETS, PATCHES (the exact versions this project uses), PATTERNS {s0 s1 s2 swing + chance + ratchets}
  SNAPSHOTS, COMMENTS
```
- Region times are ticks. Audio fades are seconds, because they belong to the recording. `NOTE.ot` keeps the
  performed onset, so quantizing again never tightens progressively.
- Track families and colours: drums `D7957A`, bass `D8BE7C`, keys `A9CDAE`, guitar `BFC98F`, vocals `98BCD0`,
  drum machine `C6A9C9`, group `A6AAA4`. Dark ink must stay readable on all of them.
- Files are JSON (`.take`), with audio in a `<name> Audio` folder beside them. Batch edits are explicit
  edit lists (region id, property, expected old value, new value); applying rechecks locks and stale values.
- Rapid edits of one control (a drag, held keys) within about a second join into one undo step.

## 4. Audio engine

- The message thread builds an immutable **RenderPlan** from the document (sorted note events, audio regions,
  automation) and publishes it through an atomic pointer. Old plans are freed on the message thread once the
  audio thread has moved on. Track processors are cached by track id, so voices survive a new plan.
- Gain, pan, mute, solo and effect settings are atomics. Voices and buffers are preallocated. An effect that
  needs a lot of memory (echo, reverb) gets it on the message thread, then receives an atomic pointer.
- On a new plan while playing: keep notes that still exist, release the ones that are gone, start the ones
  that span the playhead. Loops wrap on the exact sample. Count-in clicks without moving the transport.
- Signal path per track: instrument or audio, 3-band EQ, compressor, tempo delay, plugins, automation, gain
  and pan, group, main. Two buses: **Bus 1 Reverb** and **Bus 2 Echo** (tempo-synced ping-pong), with return faders.
- A soloed track keeps its group audible; a soloed group keeps its members audible.
- The **offline renderer uses the same engine code** as live playback. Bounce is deterministic: 48 kHz, 24-bit WAV.
- Recording: lock-free FIFO to a writer thread. With Cycle on, each pass is a take of one region.
  Autopunch keeps only the punch range.

## 5. The synth, sounds and sampler

- One voice plays tracks, pads, audition, bounce and the oscilloscope.
- **Two layers, A and B.** Each has: wave (sine, triangle, saw, square, noise, felt), tone, ADSR, pitch drop and
  drop time, noise, level, detune, octave (-3 to 3), unison (1 to 7) and spread in stereo.
- **Shared:** blend, B tuning in semitones, one-shot pitch for drum hits, gain, filter (low, high or band-pass)
  with resonance, its own ADSR, envelope and velocity amounts, LFO (sine, triangle, square, random; to pitch,
  filter, volume or pan; with fade-in), glide, velocity sensitivity.
- **15 factory sounds:** Felt Keys, Tine Keys, Round Bass, Glass Pluck, Warm Pad, Supersaw Lead, Acid Bass,
  Wobble Bass, Sub Bass, Tremolo Keys, Brass Stab, String Pad, Round Kick, Wood Rim, Tight Hat.
- User sounds are JSON in `~/.take/sounds`, shared by all projects. Projects store the version they use.
- **Sound designer:** a prompt row (section 10); a list (Factory, My sounds, Recordings); pages Sound, Oscillators,
  Filter, Envelopes and LFO; the name, destination and a "Use" button; an oscilloscope of A, B and the mix; a
  22-white-key keyboard (mouse or A to K). The Sound page has eight plain knobs: Brightness, Character,
  Attack, Release, Movement, Thickness, Glide, Volume. Envelope graphs can be dragged. A "Sound" menu holds
  Save, Randomize (repeatable from a seed), start over and revert. Everything edits a draft until Use or Save.
- **Sampler** on an instrument track or a drum pad: Classic (repitched around a root key) or Slice (one key per
  slice from MIDI 36; at transients, evenly or by hand). Slicing a region to a new sampler track also makes a
  MIDI region that plays it back the same, and mutes the original.

## 6. Editing and arranging

- **Arrangement:** track headers with M S R I in fixed places, sections above the bar ruler, cycle band, real
  waveforms and notes, zoom, scroll, snap. Move, trim, split, duplicate, repeat, mute, lock, rename; move between
  tracks of the same kind. Overlapping audio regions crossfade. Groups collapse.
- **Sections:** drag a marker to move the section with its regions and automation, Alt-drag to copy; duplicate or
  delete with contents.
- **Region menu** (right-click, the "more" button, Shift+F10), showing only what fits the region:
  - Audio: detect, match or change tempo (WSOLA, pitch kept), speed (pitch kept or tape style), pitch shift, gain
    and normalize, fades, reverse, split at transients, remove silence, sampler.
  - MIDI: quantize, transpose, velocity, double or half speed, humanize, legato, reverse, bounce to audio.
  - Pattern: make unique, clear, pad sounds, bounce.
- **Audio editor:** source waveform faint, edited waveform in the track colour; drag square handles for fades;
  linear, sine or S-curve; gain; silence and transient detection shown before splitting.
- **Piano roll:** draw, move, resize, marquee, velocity lane, key and scale shading, snap to scale, chord tool (triad,
  7th, power), and a Quantize panel previewing old against proposed with a strength slider.
- **Step sequencer:** three rows by sixteen steps, levels, swing, chance per step, ratchets, shared patterns clearly
  labelled, Make unique for a region or one bar. A Drummer writes grooves: pop, rock, hip-hop, house, funk, half-time.
- **Take folder:** takes stacked under the comp; swipe across a take to use that part; joins crossfade 8 ms.
- **Live grid:** tracks by scenes. Click a loop to start it on the next bar, click again to stop; launch whole scenes;
  that track's arrangement is silent meanwhile. Launching is never saved. A scene can be copied into the song.
- **Workflows**, each previewed in a table before applying: add short fades, name regions by section, trim loud
  regions, quantize MIDI. Individual rows can be excluded; "Hear proposed" auditions without changing anything.

Formulas to keep exact: fade shapes `x`, `sin(pi*x/2)` and `x*x*(3-2x)`, reversed for fade-out; quantize is
`original + strength * (nearest grid - original)` from the performed onset.

## 7. Mixing and finishing

- **Mixer:** strips in track order with output, pan, inserts line, fader, dBFS meter with peak hold, M and S; then the
  two returns and Main. Strips narrow before the mixer scrolls, so Main stays in view.
- **Smart Controls:** eight knobs for the selected track.
  - Instruments: Brightness, Attack, Release, Movement, Drive, Space, Echo, Volume.
  - Samplers: Tone, Attack, Release, Drive, Width, Space, Echo, Volume.
  - Audio, drums and groups: Low, High, Compress, Drive, Width, Space, Echo, Volume.
  - A sound shared with another track is copied first. Right-click: automate, reset, MIDI learn.
- **Automation** for volume, pan, both sends and every plugin parameter. Click the lane's name to choose what it shows.
- **Loudness:** BS.1770-4 gated integrated LUFS, maximum short-term, sample peak and 4x oversampled true peak, with a
  preview of what streaming services would do.
- **Export deliverables:** master, instrumental, a cappella, stems, a 15/30/60 s snippet, and a loudness report.
  Also plain WAV bounce, cycle-range bounce and MIDI export.
- **Safety:** named snapshots inside the project (restoring first saves the present state), timeline comments, auto-save
  to `~/.take/autosave` every 90 s without touching the user's file, recover from the File menu.
- **Import:** new tracks take their name and family from the file name; the tempo is detected and reported.

## 8. MIDI keyboards

- Enable every MIDI input at start; notice one plugged in later within about a second.
- The keys play, in this order: the Sound designer's draft while it is open; the open Sampler's track or pad; the armed
  track; the selected track; the selected region's track. Status line: the keyboard's name, where it plays, an activity dot.
- Velocity, sustain pedal (CC 64), pitch bend (2 semitones) and mod wheel (vibrato) work everywhere. Drum machines
  answer to each pad's note, to keys from 36 up, and to General MIDI drum notes.
- MIDI learn: right-click a knob, then move a hardware control. Smart Controls bind by position, so one setup works
  on every track. Never learn CC 1, 64 or 120 and above.
- Capture: the last two minutes played without recording can be turned into a region.

## 9. Plugins (TAKE's own)

Twelve effects, up to three parameters each, from one table that drives the engine and the UI:

| Group | Effects (parameters) |
|---|---|
| Colour | Drive (drive dB, tone, mix), Filter (low/high-pass, cutoff, resonance), Lo-fi (bits, sample rate, mix) |
| Dynamics | Noise gate (threshold, release, range), Limiter (gain, ceiling, release), Compressor (threshold, ratio, make-up) |
| Movement | Chorus, Tremolo, Phaser |
| Space | Stereo width, Reverb (size, damping, mix), Echo (time, feedback, mix) |

- Six plugins per track: add, change, bypass, reorder, remove, automate.
- A **rack** is one plugin made of up to four effects, with its own name and up to three macro knobs (0 to 100), each
  moving parameters between two values (geometrically for logarithmic ones):
  `INSERT{fx="rack" name why p0 p1 p2} > DEVICE{fx p0 p1 p2}, MACRO{name} > MOVE{device param from to}`.
  Lay racks out flat into engine slots. Automating a macro drives everything it moves.
- User racks are JSON in `~/.take/plugins` ("My plugins").

## 10. Generating

A **Create** menu in the top bar, and a **Generation** submenu when right-clicking the project, a track, a lane or a region.

**Engines**, chosen by the user in a "With" dropdown and remembered separately for notes and for words:

| Engine | Notes | Words (sounds, plugins) |
|---|---|---|
| Music model on this PC (default for notes) | yes | no, it cannot read text |
| Gemini (online) | yes | yes |
| Built in, labelled "not AI" (default for words) | yes | yes, a fixed vocabulary |

**Two takes popup.** Small, floating, draggable, not modal. It asks: prompt (optional), Where (whole song, a section,
these bars, the cycle), Write (new version, only missing parts, or a part type beside an audio track), With. It says what
it will write and roughly how long it takes.
- Takes appear one at a time, drawn as notes over the song with the playhead. "Yours | Take 1 | Take 2" compares them.
- Listening renders a changed **copy** of the project. The project itself does not change.
- "Keep this take" is one undo step and saves a snapshot of before. "Two more" tries again. It can be stopped.
- Show measured progress with a time left once there is enough to judge by; until then, movement without a number.

**Planning a song:**
- Targets are the unlocked instrument and drum tracks plus missing roles (keys, bass, drums, lead), unless an audio track
  already has that role. Never touch audio, locked tracks or locked regions.
- Sections with the same base name share a block of up to 4 bars, so the second chorus restates the first. Intro and
  outro leave out drums and lead.
- Detect a chord per bar from existing MIDI. With too little to go on, use a progression in the project's key.
- An empty project gets Intro 4, Verse 8, Chorus 8, Verse 8, Chorus 8, Outro 4.
- Drum notes become step patterns, with a different fourth bar when the second bar differs.

**Music model:** the Anticipatory Music Transformer `stanford-crfm/music-small-800k` (Apache-2.0, revision `fa800530`) with
the `anticipation` library (commit `af37397`), CPU PyTorch and `transformers>=4.40,<5`, installed by `setup_model.ps1` into
`~/.take` (about 0.75 GB to download; ask first).
- Infill each part with the music before it as the prompt and the other parts as anticipated controls. Order: keys, pad,
  bass, drums, lead.
- While sampling, allow only: slots on a sixteenth grid (eighths for bass), the part's range, the key, chord tones on the
  beat (the root at a chord's start for bass), a kit of drum notes. Limit the longest gap and pace the notes so the end is
  not empty. Every choice inside those limits is the model's.
- **Keep the key/value cache between notes** and move the history window only when it is full. Re-reading the history for
  every note is about eight times slower.

**Gemini:** the Interactions API over plain HTTPS, structured JSON output, `store: false`. Check Google's current docs
for the endpoint, revision and model name. Key from `GEMINI_API_KEY` or `~/.take/online.json`; never show, log or put it in
an error. Before the first use say exactly what is sent and that the key may be billed. Show token counts. Pass on
Google's reason when it refuses. For synth sounds, describe number ranges in words rather than as schema limits: a schema
with about 45 hard limits is rejected ("too many states").

**Describe a sound:** two ideas, with "Before | Idea 1 | Idea 2", each played once. "Darker" or "more attack" change the
current sound. The built-in rules know 18 instruments and 28 groups of adjectives, "very" and "slightly", and refusals ("not
bright"). If no word is recognised, say so.

**Plugins:** an empty prompt suggests one per track by measuring it (peak against average, noise floor, dryness, what it
already has), with the reason in one or two sentences. A prompt builds a rack. Each has Listen, Add and Save to My plugins.
Echo times follow the song's tempo.

**Never trust a model's answer.** Clamp every number, drop unknown effects, tracks and blocks, cap counts, ignore what was
not asked for.

**Worker protocol:** launch Python hidden; it prints `TAKE_WORKER_PORT n`; then JSON lines over 127.0.0.1: hello, ping,
generate, cancel; progress, partial, result, error, cancelled. It exits by itself when the app goes away. A request goes
only to the engine it names.

## 11. Interface

**One top bar** (56 px). Left: a "take" menu holding File, Edit, Region, Track, Transport, Workflows, View and Help; the
project's name. Middle: return, round Play, record, cycle, the display (bar and beat, time, tempo, meter), metronome
(right-click for count-in). Right: tool dropdown, undo, redo, **Create**, **View**, search.

**Panes** are rounded cards on a darker canvas with 8 px gaps that double as resize handles: Inspector (left or right),
arrangement, Library (left or right), and one lower pane. The lower pane's title is a dropdown that switches it: Editor,
Mixer, Smart Controls, Live grid, Sound designer. The status line sits below. Minimum window 1024 x 640; below about
1180 px the display drops the clock.

**Fewer buttons, more dropdowns.** A setting is a dropdown with its name inside ("Find: Silence"). Keep side-by-side
segments only for pages and comparisons. Put rows of actions in one menu. Only one or two accent-coloured buttons are
visible at a time.

**Look.** Radii: 14 px panes and cards, 8 px controls, 5 to 6 px regions. Soft filled controls without outlines. Knobs are
domes with a dot pointer and a thick rounded value arc. Faders have rounded caps. Popups have a soft shadow.

| Token | Graphite (default) | Ivory |
|---|---|---|
| canvas | `121316` | `15140F` |
| arrangement | `1B1C20` | `1F1E1A` |
| panel | `24262B` | `2B2A25` |
| raised | `343740` | `3B3932` |
| well (fields, meters) | `16171A` | `1A1915` |
| text / dim | `F1F1F4` / `A0A4AF` | `F3EFE4` / `AFA998` |
| top bar | `24262B` | `EFE8D6` with ink `1E1C16` |
| accent (play, make, values, playhead) | `FFB57D` | `F2985B` |

Record is `F0604F`. Plex Sans 13 px for controls and 11 to 12 px for labels; Plex Mono for values. Text size can be changed.

**Workspaces:** Arrange, Record, Edit, Mix, Produce (Alt+1 to 5), plus the user's own. Preferences are in `~/.take/ui.json`.

**Command palette** (Ctrl+K): every command, every tool for the selected region, sections, tracks, comments, snapshots.

**Empty project:** Generate, Record audio, Add instrument, Import files.

**Accessibility:** real focusable controls with names, visible focus, every drag also possible from the keyboard.

## 12. Shortcuts

One command registry feeds the menus, shortcuts, palette and self-test.

- **Transport:** Space play, R record, Home return, C cycle, K metronome, Ctrl+Shift+C cycle the selection, Ctrl+Alt+P
  autopunch, Ctrl+Shift+R capture MIDI.
- **File:** Ctrl+N, O, S, Shift+S as usual; Ctrl+I import, Ctrl+B bounce, Ctrl+Shift+B bounce cycle, Ctrl+Shift+E deliverables,
  Ctrl+Shift+L loudness, Ctrl+Alt+S snapshot, Ctrl+comma devices, Ctrl+Q quit.
- **Edit:** Ctrl+Z undo, Ctrl+Shift+Z or Ctrl+Y redo, Delete, Ctrl+D duplicate, Ctrl+T split, Ctrl+A all, Ctrl+Shift+A section,
  Esc deselect, Ctrl+1/2/3 pointer, split, pencil, Ctrl+G snap, Ctrl+Alt+C comment, Ctrl+K search.
- **Region:** arrows nudge by the grid (Alt = 10 ticks), Shift+Left/Right trim the end, Ctrl+Shift+Left/Right trim the start,
  Ctrl+[ and ] fade in, Ctrl+Shift+[ and ] fade out, Ctrl+Up/Down gain, Shift+Up/Down transpose, Enter open, F2 rename,
  Q quantize, L lock, Shift+M mute.
- **Track:** M, S; Ctrl+Alt+R arm, I monitor, V automation, A audio track, M instrument track, Up/Down height.
- **View:** A arrangement only, I inspector, E editor, X mixer, B Smart Controls, G live grid, Y library, Shift+Y sound
  designer, Z fit, Ctrl+plus and minus zoom.
- **Create:** Ctrl+Shift+G song, Ctrl+Alt+G part.

## 13. Demo song

"Low Water": 16 bars, 96 BPM, 4/4, D minor. Intro 1-4, Verse 5-8, Chorus 9-12, Outro 13-16. A Rhythm group (Drums audio, Drum
machine), Synth bass, Felt piano, Guitar, Lead vocal. Render the "recordings" from recipes in the app (synthesized kit,
plucked strings, formant voice) and label them as demo material. Include a locked drum region, a hot vocal phrase, a
slightly late piano performance, three takes of a chorus vocal and two live grid scenes. It opens on the first chorus
vocal region with the audio editor below.

## 14. Mistakes to avoid

Each of these really happened or nearly did:

- JUCE's `MidiMessageCollector::removeNextBlockOfMessages` **adds** to the buffer. Clear it every block, or released keys
  play forever. Test this with a press late in one block and a release early in another.
- If the keyboard's target changes while a key is held, release everything it was sounding.
- Many pianos send note-off as a note-on with velocity 0.
- Cache MIDI device names; do not ask Windows for the list on every repaint.
- Quantize from the performed onset, not the current one. Begin a new undo transaction for every gesture.
- Audio that starts inside a launched loop must be trimmed to where the loop stops, not dropped.
- When comparing audio in tests, wait for releases to end, and do not judge a filter by a single sine tone.
- Paint over the panes' corners with one overlay below the popups, so panes can paint plain rectangles.
- MSVC fails on object paths over 260 characters: allow a short build folder.
- A running `Take.exe` blocks the linker. Never kill the user's window; rename the file or ask.

## 15. Testing

- **Unit tests** for every formula and rule above, including: deterministic bounce; loop wrap on the sample; loudness
  against the EBU reference signals; fades in playback; comps; live MIDI through the real audio callback with a fake
  device; hostile model answers; generated takes leaving audio and locked parts byte-identical; keep, then undo,
  restoring the project exactly.
- **`Take.exe --selftest [log]`** drives the real window through the demo song and prints PASS or FAIL per check: every editor,
  workflow, menu command, snapshot, export, the grid, the sampler, Smart Controls, MIDI routing, the two-take popup,
  plugins and the sound prompt. It uses temporary folders and never real models, the network or the user's settings.
- **`Take.exe --screenshot out.png --size WxH --show <pane>`** renders any pane offscreen. Look at the pictures yourself, in both
  themes, at 1100, 1280 and 1440 px wide, and fix overlaps, cut-off words and crowded rows.
- **Python tests** with a faked network.
- When a bug is reported, first write a test that fails because of it, then fix it.

## 16. Build order

1. Project setup, document, musical time, save and load. Tests.
2. Engine, synth, offline renderer, peaks, demo song. Tests.
3. Theme, widgets, top bar, panes, arrangement, command registry, screenshot mode, self-test.
4. Audio editor, piano roll, step sequencer, Inspector, Mixer, region menu.
5. Recording, takes, comping, workflows, snapshots, comments, auto-save, loudness and deliverables.
6. Sound designer, Smart Controls, automation, plugins, sampler, live grid, library, workspaces.
7. MIDI keyboards and MIDI learn.
8. Built-in rules for sounds, plugins and songs; both popups; then the worker, the local model, then Gemini.
9. Polish from screenshots, documentation, package.

After each stage report briefly what works, what was tested, and what was not.

## 17. Package

`tools/package.ps1` makes `TAKE-<version>-win64.zip`: Take.exe, the worker, `setup_model.ps1`, a short README, licences and the
full source. Unzip it somewhere new and run its self-test there. Scan it for personal names, paths and API keys: none.

## 18. Not included

VST or other third-party plugins, generated audio or vocals (generation writes notes), sampler velocity layers, macOS.
Say so plainly in the README instead of hinting at them.

## 19. Done means

All tests and the self-test pass, from the build and from the unzipped package; the screens look right in both themes; a
newcomer can open the demo, press play, generate two takes, keep one, undo it and export a WAV without help; and the
final report lists anything that was not tested, such as real audio hardware or a real MIDI keyboard.
