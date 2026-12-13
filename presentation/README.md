# TAKE - HACKSTAGE presentation

`build.py` draws the whole 15-page, 960x540 pt deck as vectors with ReportLab and writes
`TAKE_HACKSTAGE_PRESENTATION.pdf`. Fonts are IBM Plex Sans / Plex Mono from `../resources/fonts` (OFL), embedded.
The repo has no Plex Bold, so headlines use Plex Sans Medium filled and stroked.

## Regenerate

Use a real Python 3.12 (in Git Bash a bare `python` is the Store stub). The venv at `C:\tk\pyvenv` works:

```
C:\tk\pyvenv\Scripts\python.exe -m pip install reportlab pypdfium2
C:\tk\pyvenv\Scripts\python.exe build.py          # PDF only
C:\tk\pyvenv\Scripts\python.exe build.py --png    # PDF + preview\page-01.png ... page-15.png
```

Or with `"C:\Program Files\Python312\python.exe"` after `pip install reportlab` (and `pypdfium2` for `--png`).
All notes and waveforms come from seeded random, so every build is identical.
