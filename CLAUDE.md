# TAKE: notes for working on this repo

TAKE is a Windows DAW in C++20 / JUCE 8. **`docs/SPEC.md` is the source of truth** for every feature,
formula and rule. Build it in the stages of SPEC section 16. Finish, test and look at each stage before
starting the next.

## Stage status

| Stage | What | Status |
|---|---|---|
| 0 | Toolchain, repo | done |
| 1 | Document, musical time, undo, save/load | done |
| 2 | Engine, synth, offline renderer, peaks, demo song | next |
| 3 | Theme, widgets, top bar, panes, arrangement, commands, screenshot mode, self-test | |
| 4 | Audio editor, piano roll, step sequencer, Inspector, Mixer, region menu | |
| 5 | Recording, takes, comping, workflows, snapshots, comments, auto-save, loudness, deliverables | |
| 6 | Sound designer, Smart Controls, automation, plugins, sampler, live grid, library, workspaces | |
| 7 | MIDI keyboards, MIDI learn | |
| 8 | Built-in rules, popups, worker, local model, Gemini | |
| 9 | Polish, docs, package | |

After each stage, report what works, what was tested and what was not, then wait for the user's go-ahead.

## Build and test

```
tools\build.cmd test          # Release build into C:\tk\b, then runs take_tests.exe
tools\build.cmd debug test    # Debug build into C:\tk\bd
tools\build.cmd clean test    # from scratch
C:\tk\b\take_tests.exe "[io]" # one tag
```

- Builds live in `C:\tk\b` because this repo's path is long and MSVC fails on object paths over 260 characters.
  `TAKE_BUILD_DIR` overrides it.
- Dependency archives are cached in `C:\tk\dl` (`TAKE_DOWNLOAD_CACHE`). They are pinned by SHA-256 in `cmake/Deps.cmake`.
- A running `Take.exe` blocks the linker. `build.cmd` renames it aside. Never kill the user's window.
- Windows Smart App Control can refuse to run freshly built unsigned programs ("An Application Control policy has
  blocked this file"). On the dev machine it blocked the Debug build's `juceaide.exe` but allowed the Release builds.
  Use Release builds. Turning Smart App Control off is the machine owner's decision, never the build's.
- JUCE modules are compiled once in `take_juce` (CMakeLists.txt). Don't link `juce::juce_*` modules into
  another target, or their code is compiled twice and the link fails with duplicate symbols.

## Layout

- `src/core`: document (`Ids.h` is the only place with property names; `Doc.h` handles defaults and navigation),
  `MusicalTime` (the only place that converts time), `Project` (tree + undo), `ProjectIO` (JSON .take),
  `EditList`, `UndoCoalescer`, `Fades`, `Quantize`, `Paths`. No UI and no audio device here.
- `src/engine`, `src/assets`, `src/ai`: also part of `take_lib`. `src/ui` and `src/app` sit on top.
- `tests/`: Catch2. `tests/main.cpp` points the user folder (`~/.take`) at a temp folder.

## Rules that are easy to break

- **Audio thread:** no allocation, locks, file access or logging. Settings reach it through atomics. Plans are
  immutable and published through an atomic pointer, then freed on the message thread.
- **Undo:** every edit goes through `project.um()`. Call `beginGesture()` once per gesture (mouse-down, menu command).
  A drag edits without calling it again. Streams of key repeats or wheel ticks use `beginControlEdit(key)`.
- **Quantize** always works from `NOTE.ot` (the performed onset), never from the current `t`.
- **Fades** use `Fades.h` everywhere: playback, bounce, drawing.
- Region times are ticks. Audio fades and take offsets are seconds.
- Tests and the self-test never touch the real `~/.take`, the network or real models.
- When a bug is reported, write a failing test first, then fix it.
- Never trust model output. Clamp, drop and cap (SPEC section 10).
