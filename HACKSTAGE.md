# TAKE at HACKSTAGE

Challenge: **Tools for Artists & Talents**, with a link to **Content & Production**.

- Presentation: [presentation/TAKE_HACKSTAGE_PRESENTATION.pdf](presentation/TAKE_HACKSTAGE_PRESENTATION.pdf)
  (15 pages; regenerate with [presentation/README.md](presentation/README.md))
- The app (Windows, C++20 / JUCE 8): https://github.com/micuchichu/take (download, site and source)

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

## 60-second demo script

1. (0:00) Open TAKE and the demo song. "TAKE writes your song twice."
2. (0:08) Create > two takes (Ctrl+Shift+G): describe the part, choose who writes it (built-in rules, the music
   model on this PC, or Gemini), and Generate. Take 1 appears over the song as notes, then Take 2.
3. (0:20) Switch Yours | Take 1 | Take 2 while it plays. Keep the one you like: one undo step, with a snapshot first.
4. (0:32) Open the take folder on a recorded part and drag across the bars you want from each take.
5. (0:42) Open the piano roll on the kept part: add a note, drag it, delete one. Play over it on a USB keyboard.
6. (0:52) Deliverables: master WAV, stems and MIDI. "Two takes, one song, and it's yours to edit."

## Pitch for the judges (about 45 seconds)

Every producer knows the feeling: you have a hook at 2 am and you keep the first idea because trying another would
take all night. AI generators don't fix that. They give you one finished file and a retry button.

TAKE writes your song twice. Same key, same chords, two different characters. You switch between them while they
play, keep the one you like, or drag across the bars you like from each, the way a producer comps vocal takes. Then
it's a studio: every note is editable, you can play over it, and you export WAV and MIDI.

It is a full Windows studio, and the artist chooses who writes: built-in rules, a music model that runs offline
on their own PC, or Gemini with their own key. Nothing is final until the artist keeps it.

## Disclosure (rules, Art. 5.2)

- Built with AI assistance: Claude Code (Anthropic) helped write the code, the presentation script and these
  documents, directed and reviewed by the team.
- Libraries and assets: JUCE 8 (AGPLv3), Catch2, IBM Plex fonts (SIL OFL), ReportLab (PDF), Python with the
  `anticipation` package, PyTorch and Hugging Face `transformers` for the optional local model
  `stanford-crfm/music-small-800k` (Apache-2.0).
- No third-party music, voices or likenesses. All sounds are synthesised; the demo song is generated.
