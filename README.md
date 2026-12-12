# TAKE

A desktop music studio for Windows: record, edit, arrange, mix and finish songs.

**Status: early development.** Stages 1 and 2 of 9 are done: the project document, musical time, undo,
saving and loading, the audio engine, synth, bounce to WAV and the demo song. There is no app window yet. See `docs/SPEC.md` for the full specification and build order.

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

## Licence

TAKE is built with [JUCE](https://juce.com), which is licensed under the GNU AGPLv3 or a commercial licence.
TAKE uses JUCE under the AGPLv3, so TAKE is AGPLv3 too, and every binary ships with its full source code.
