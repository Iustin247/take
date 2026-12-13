# TAKE at HACKSTAGE

Challenge: **Tools for Artists & Talents**, with a link to **Content & Production**.

- Presentation: [presentation/TAKE_HACKSTAGE_PRESENTATION.pdf](presentation/TAKE_HACKSTAGE_PRESENTATION.pdf)
  (15 pages; regenerate with [presentation/README.md](presentation/README.md))
- Web edition (runs in a browser, no install): [web/](web/), see [web/README.md](web/README.md)
- Desktop app (Windows, C++20 / JUCE 8): the rest of this repository, see [README.md](README.md)

## In one line

TAKE writes every part of your song twice, so you never have to settle for the first take: play both, keep one,
or keep the best sections of each, then edit every note.

## Problem

The first version of an idea is rarely the best one, but trying a second version costs an evening, so most people
keep the first. AI song generators make it worse: they hand back one finished file you can't edit, and the artist
is left choosing between “take it” and “try again”.

## Solution

TAKE gives two different takes of the same idea at once, in the same key and chords, as editable notes, not audio.
The artist compares them while they play, comps the best sections of each in a take folder (the way a producer comps
vocal takes), changes any note, plays over it on a keyboard, and exports WAV, MIDI and stems.

## Who it's for

Artists, producers and songwriters who start from an idea; studios and teams who need alternatives fast; labels
and managers who want to hear two directions before a session.

## What is new

- Two takes with different characters, side by side, instead of one answer and a retry button.
- Comping generated music like recorded takes, per section and per instrument.
- Notes, not a rendered file: everything stays editable and exports as MIDI.
- The artist chooses who writes: built-in rules, a music model running offline on their own PC, or Gemini with
  their own key. Every answer is checked and clamped before it touches the song.

## Impact

Less time from idea to a choice between real alternatives, and the artist stays the one deciding. Nothing is final
until they keep it, and keeping is undoable.

## 60-second demo script (web edition)

1. (0:00) Open http://localhost:8765. “TAKE writes your song twice.” Click **Open the demo**: Dark Trap in F# minor, 140 BPM.
2. (0:08) Press **space**. Take 01 plays: spacious, a flute over dark bells.
3. (0:15) Click **B** while it plays. Same bar, Take 02: harder drums, rolling hats, a bouncing 808. Back to **A**, back to **B**.
4. (0:25) **Take folder**. Drag across Take 02's middle two sections: the comp lane turns lavender there. Switch to
   **Keys**, click Take 01's last section. “Best bars of each take.” Ctrl+Z, then redo.
5. (0:38) **Studio**. Click Melody, click in the piano roll to add a note, drag it, press Delete. Play F# minor on
   A to K: every key fits.
6. (0:50) **Export → WAV** and **MIDI**. “Two takes, one song, and it's yours to edit.”

## Pitch for the judges (about 45 seconds)

Every producer knows the feeling: you have a hook at 2 am and you keep the first idea because trying another would
take all night. AI generators don't fix that. They give you one finished file and a retry button.

TAKE writes your song twice. Same key, same chords, two different characters. You switch between them while they
play, keep the one you like, or drag across the bars you like from each, the way a producer comps vocal takes. Then
it's a studio: every note is editable, you can play over it, and you export WAV and MIDI.

We built it twice too: a full Windows studio with a local music model and Gemini, and the browser edition you just
saw. Nothing is final until the artist keeps it.

## Disclosure (rules, Art. 5.2)

- Built with AI assistance: Claude Code (Anthropic) wrote most of the code, the presentation script and these
  documents, directed and reviewed by the team.
- Libraries and assets: JUCE 8 (AGPLv3), Catch2, IBM Plex fonts (SIL OFL), ReportLab (PDF), Python with the
  `anticipation` package, PyTorch and Hugging Face `transformers` for the optional local model
  `stanford-crfm/music-small-800k` (Apache-2.0). The web edition uses no libraries.
- No third-party music, voices or likenesses. All sounds are synthesised; the demo song is generated.
