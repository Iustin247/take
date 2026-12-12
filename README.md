# TAKE

A desktop music studio for Windows: record, edit, arrange, mix and finish songs.

**Status: early development.** Stages 1 to 8 of 9 are done: the project document, musical time, undo,
saving and loading, the audio engine, synth, bounce to WAV, the demo song, the app window with the
arrangement, top bar, commands and shortcuts, the audio editor, piano roll, step sequencer, Inspector,
Mixer and region menu, recording with takes and comping, workflows, snapshots, comments, auto-save,
loudness and export deliverables, plugins and racks, automation, Smart Controls, the sound designer,
the sampler, the live grid, the library and workspaces, MIDI keyboards and MIDI learn, and generating: two takes of a song or a part, describing a sound and plugin ideas, with
built-in rules (not AI), the music model on this PC (after `tools/setup_model.ps1`, about 0.75 GB) or Gemini (your own
API key). Polish and the package come next. See `docs/SPEC.md` for the full specification and build order.

## Building

You need Windows 10 or 11 with:

- Visual Studio 2022 Build Tools, "Desktop development with C++" workload (MSVC, Windows SDK, CMake, Ninja)
- Git

Then:

```
tools\build.cmd test
```

This builds into `C:\tk\b`. The folder is short on purpose, because MSVC fails on paths over 260 characters.
Set `TAKE_BUILD_DIR` to use another short folder. Dependencies are pinned in `cmake/Deps.cmake`:
JUCE 8.0.18-security and Catch2 v3.16.1.

Then run `C:\tk\b\Take.exe`. Choose **Open the demo song** to hear Low Water, a short demo whose recordings TAKE makes itself.
Press Space to play.

## Licence

TAKE is built with [JUCE](https://juce.com), which is licensed under the GNU AGPLv3 or a commercial licence.
TAKE uses JUCE under the AGPLv3, so TAKE is AGPLv3 too, and every binary ships with its full source code.
The fonts are IBM Plex Sans and IBM Plex Mono, under the SIL Open Font License 1.1 (`resources/fonts/OFL.txt`).
