"""TAKE - HACKSTAGE presentation. One script, everything drawn as vectors with ReportLab.

Run:  C:\\tk\\pyvenv\\Scripts\\python.exe build.py          -> TAKE_HACKSTAGE_PRESENTATION.pdf
      C:\\tk\\pyvenv\\Scripts\\python.exe build.py --png    -> also preview/page-NN.png (needs pypdfium2)
"""
import os, sys, random
from reportlab.pdfgen import canvas
from reportlab.lib.colors import HexColor
from reportlab.pdfbase import pdfmetrics
from reportlab.pdfbase.ttfonts import TTFont
from reportlab.lib.utils import simpleSplit

HERE = os.path.dirname(os.path.abspath(__file__))
FONTS = os.path.join(HERE, "..", "resources", "fonts")
OUT = os.path.join(HERE, "TAKE_HACKSTAGE_PRESENTATION.pdf")
W, H = 960, 540

pdfmetrics.registerFont(TTFont("Sans", os.path.join(FONTS, "IBMPlexSans-Regular.ttf")))
pdfmetrics.registerFont(TTFont("SansM", os.path.join(FONTS, "IBMPlexSans-Medium.ttf")))
pdfmetrics.registerFont(TTFont("Mono", os.path.join(FONTS, "IBMPlexMono-Regular.ttf")))
pdfmetrics.registerFont(TTFont("MonoM", os.path.join(FONTS, "IBMPlexMono-Medium.ttf")))

# ---- palette (from the TAKE website) ----
X = HexColor
CANVAS, LANE, PANE, RAISE, RULE = X("#15140f"), X("#1f1e1a"), X("#2b2a25"), X("#3b3932"), X("#3a3831")
TEXT, DIM, INK = X("#f3efe4"), X("#b9b3a3"), X("#1e1c16")
ORANGE, ON_ORANGE = X("#f2985b"), X("#2b1709")
DRUMS, BASS, KEYS, LEAD = X("#c6a9c9"), X("#d8be7c"), X("#a9cdae"), X("#98bcd0")
G_ORANGE, G_MINT, G_LAV, G_CHAR = X("#f2985b"), X("#a8cbb0"), X("#c6a9c9"), X("#15140f")
VOCAL = X("#e7a6a0")

c = canvas.Canvas(OUT, pagesize=(W, H))
c.setTitle("TAKE - HACKSTAGE 2026")
c.setAuthor("TAKE")
PAGE = [0]

# ---------------- primitives (top-left coordinates, y grows downward) ----------------

def Y(y):
    return H - y

def ground(col):
    c.setFillColor(col)
    c.rect(0, 0, W, H, stroke=0, fill=1)

def rect(x, y, w, h, col, r=0, alpha=1.0, stroke=None, lw=1, dash=None):
    c.saveState()
    fill = 1 if col is not None else 0
    if col is not None:
        c.setFillColor(col)
    if stroke is not None:
        c.setStrokeColor(stroke)
    if alpha < 1:
        c.setFillAlpha(alpha)
        c.setStrokeAlpha(alpha)
    if stroke is not None:
        c.setLineWidth(lw)
        if dash:
            c.setDash(*dash)
    if r:
        c.roundRect(x, Y(y + h), w, h, r, stroke=1 if stroke is not None else 0, fill=fill)
    else:
        c.rect(x, Y(y + h), w, h, stroke=1 if stroke is not None else 0, fill=fill)
    c.restoreState()

def line(x1, y1, x2, y2, col, lw=1, alpha=1.0, dash=None):
    c.saveState()
    c.setStrokeColor(col)
    c.setLineWidth(lw)
    if alpha < 1:
        c.setStrokeAlpha(alpha)
    if dash:
        c.setDash(*dash)
    c.line(x1, Y(y1), x2, Y(y2))
    c.restoreState()

def head(lines, x, y, size, col, lead=0.95, weight=0.028, alpha=1.0):
    """Oversized headline. Plex Sans Medium filled and stroked (the repo ships no Plex Bold)."""
    if isinstance(lines, str):
        lines = [lines]
    c.saveState()
    c.setFillColor(col)
    c.setStrokeColor(col)
    if alpha < 1:
        c.setFillAlpha(alpha)
        c.setStrokeAlpha(alpha)
    c.setLineWidth(size * weight)
    c.setLineJoin(1)
    t = c.beginText()
    t.setTextRenderMode(2)
    t.setFont("SansM", size)
    for i, s in enumerate(lines):
        t.setTextOrigin(x, Y(y + size * 0.73 + i * size * lead))
        t.textOut(s)
    c.drawText(t)
    c.restoreState()

def text(s, x, y, size=14, col=TEXT, font="Sans", width=None, lead=1.38, alpha=1.0, anchor="l"):
    """Body text; y is the top of the first line. Returns the y below the block."""
    c.saveState()
    c.setFillColor(col)
    if alpha < 1:
        c.setFillAlpha(alpha)
    c.setFont(font, size)
    lines = simpleSplit(s, font, size, width) if width else [s]
    for i, ln in enumerate(lines):
        yy = Y(y + size * 0.78 + i * size * lead)
        if anchor == "r":
            c.drawRightString(x, yy, ln)
        elif anchor == "c":
            c.drawCentredString(x, yy, ln)
        else:
            c.drawString(x, yy, ln)
    c.restoreState()
    return y + len(lines) * size * lead

def mono(s, x, y, size=10, col=DIM, anchor="l", font="Mono", alpha=1.0):
    return text(s, x, y, size, col, font, anchor=anchor, alpha=alpha)

def tw(s, font, size):
    return pdfmetrics.stringWidth(s, font, size)

def tag(s, x, y, col, size=8.5, filled=False, ink=None):
    """Small mono label in a pill: desktop app / web edition / next."""
    w = tw(s, "MonoM", size) + 12
    h = size + 8
    if filled:
        rect(x, y, w, h, col, r=h / 2)
        text(s, x + 6, y + 4, size, ink or CANVAS, "MonoM")
    else:
        rect(x, y, w, h, None, r=h / 2, stroke=col, lw=0.9)
        text(s, x + 6, y + 4, size, col, "MonoM")
    return x + w + 6

def folio(col=DIM, label=""):
    PAGE[0] += 1
    mono("TAKE  /  HACKSTAGE 2026", 40, H - 30, 8.5, col)
    mono("%02d / 15" % PAGE[0], W - 40, H - 30, 8.5, col, anchor="r")
    if label:
        mono(label.upper(), W / 2, H - 30, 8.5, col, anchor="c")

# ---------------- musical artefacts ----------------

def melody(seed, beats, density=0.6, rows=14, lens=(0.5, 1, 1, 2), rest=0.25, start_row=None, jump=2):
    """Seeded random walk on scale rows -> [(start_beat, length, row)]. Looks like a line, not tiles."""
    rnd = random.Random(seed)
    out, t = [], 0.0
    row = start_row if start_row is not None else rows // 2
    while t < beats:
        L = rnd.choice(lens)
        if rnd.random() < density:
            row = max(0, min(rows - 1, row + rnd.randint(-jump, jump)))
            out.append((t, min(L * rnd.choice((0.85, 0.95, 1.0)), beats - t), row))
        t += L if rnd.random() > rest else L + 0.5
    return out

def chords(seed, beats, rows=14, every=4, voices=3, base=3):
    rnd = random.Random(seed)
    out = []
    for b in range(0, int(beats), every):
        root = base + rnd.choice((0, 2, 3, 5, 1))
        for v in range(voices):
            out.append((b, every * rnd.choice((0.9, 0.97)), min(rows - 1, root + v * 2 + (1 if v == 2 else 0))))
    return out

def drums(seed, beats, busy=0.3, rows=(0, 1, 2)):
    """rows: kick, snare, hat. busy adds rolls and extra kicks."""
    rnd = random.Random(seed)
    out = []
    steps = int(beats * 4)
    for s in range(steps):
        b = s / 4
        if s % 16 in (0, 10) or (rnd.random() < busy * 0.35 and s % 2 == 0):
            out.append((b, 0.22, rows[0]))
        if s % 16 in (8,) or (busy > 0.5 and s % 16 == 15 and rnd.random() < 0.5):
            out.append((b, 0.22, rows[1]))
        if s % 2 == 0 or rnd.random() < busy:
            out.append((b, 0.14 if rnd.random() < busy else 0.2, rows[2]))
    return out

def roll(x, y, w, h, notes, beats, rows, col, alpha=1.0, panel=LANE, grid=RULE, beat_lines=True, r=10,
         note_h=None, bar=4, pad=8):
    """A piano-roll strip on a dark rounded panel."""
    if panel is not None:
        rect(x, y, w, h, panel, r=r)
    ix, iy, iw, ih = x + pad, y + pad, w - 2 * pad, h - 2 * pad
    rh = ih / rows
    if beat_lines:
        for b in range(0, int(beats) + 1):
            xx = ix + iw * b / beats
            line(xx, iy, xx, iy + ih, grid, 0.8 if b % bar == 0 else 0.35, alpha=1 if b % bar == 0 else 0.6)
    nh = note_h or max(2.0, rh * 0.78)
    for (t, L, row) in notes:
        nx = ix + iw * t / beats
        nw = max(2.0, iw * L / beats - 1.2)
        ny = iy + ih - (row + 1) * rh + (rh - nh) / 2
        rect(nx, ny, nw, nh, col, r=min(1.8, nh / 2), alpha=alpha)

def wave(x, y, w, h, seed, col, alpha=1.0, step=1.6, env=None):
    """Seeded waveform drawn as mirrored vertical strokes."""
    rnd = random.Random(seed)
    c.saveState()
    c.setStrokeColor(col)
    if alpha < 1:
        c.setStrokeAlpha(alpha)
    c.setLineWidth(step * 0.7)
    mid = y + h / 2
    n = int(w / step)
    a = 0.3
    for i in range(n):
        p = i / max(1, n - 1)
        a = 0.75 * a + 0.25 * rnd.random()
        e = env(p) if env else (0.35 + 0.65 * abs(((p * 7.3) % 1) - 0.5) * 2) * 0.9 + 0.1
        amp = max(0.04, min(1, a * e * 1.4)) * h / 2
        xx = x + i * step
        c.line(xx, Y(mid - amp), xx, Y(mid + amp))
    c.restoreState()

def keyboard(x, y, w, h, octaves=2, lit=(), lit_col=ORANGE, white=TEXT, black=CANVAS, edge=RULE):
    """lit: semitone indexes from the first C."""
    whites = [0, 2, 4, 5, 7, 9, 11]
    blacks = {1: 0, 3: 1, 6: 3, 8: 4, 10: 5}
    nW = 7 * octaves
    ww = w / nW
    for o in range(octaves):
        for i, s in enumerate(whites):
            k = o * 12 + s
            xx = x + (o * 7 + i) * ww
            rect(xx, y, ww - 1.2, h, lit_col if k in lit else white, r=2.5)
    for o in range(octaves):
        for s, wi in blacks.items():
            k = o * 12 + s
            xx = x + (o * 7 + wi + 1) * ww - ww * 0.3
            rect(xx, y, ww * 0.6, h * 0.62, lit_col if k in lit else black, r=2)

def fader(x, y, h, level, col, track=RAISE, knob=TEXT, label=None, lcol=DIM):
    """Vertical fader; level 0..1."""
    rect(x - 2, y, 4, h, track, r=2)
    rect(x - 2, y + h * (1 - level), 4, h * level, col, r=2)
    ky = y + h * (1 - level)
    rect(x - 11, ky - 5, 22, 10, knob, r=3)
    if label:
        mono(label, x, y + h + 8, 8, lcol, anchor="c")

def ruler(x, y, w, bars, col=DIM, start=1, every=1, size=8):
    for b in range(bars + 1):
        xx = x + w * b / bars
        line(xx, y + 9, xx, y + 14, col, 0.8)
        if b < bars and (b % every == 0):
            mono(str(start + b), xx + 3, y, size, col)

# ================================ PAGES ================================

def p01_cover():
    ground(G_ORANGE)
    head("TAKE.", 30, 18, 250, INK, weight=0.03)
    text("Every idea deserves another take.", 44, 262, 30, INK, "SansM")
    text("A music studio that writes every part twice, so you can turn one down.", 44, 304, 15, ON_ORANGE, "Sans")
    # two stacked takes, 2 is turned down
    x0, w = 44, 760
    for i, (lab, alpha, lvl) in enumerate((("TAKE 1", 1.0, 0.78), ("TAKE 2", 0.22, 0.12))):
        y = 352 + i * 78
        rect(x0, y, w, 66, INK, r=10)
        mono(lab, x0 + 14, y + 10, 9, ORANGE if i == 0 else DIM, "MonoM")
        mono("DARK TRAP  F# MIN  140" if i == 0 else "turned down", x0 + 14, y + 46, 7.5, DIM)
        notes = melody(11 + i * 30, 32, density=0.75 - i * 0.05, rows=10, lens=(0.5, 0.5, 1, 1.5, 2) if i == 0 else (0.25, 0.5, 0.5, 1))
        roll(x0 + 120, y + 4, w - 130, 58, notes, 32, 10, ORANGE, alpha=alpha, panel=None, grid=RAISE)
        # fader on the right of the strip
    for i, lvl in enumerate((0.8, 0.14)):
        fader(860 + i * 44, 360, 132, lvl, INK if i == 0 else ON_ORANGE, track=X("#d97f45"), knob=INK)
        mono("T%d" % (i + 1), 860 + i * 44, 500, 8.5, ON_ORANGE, anchor="c", font="MonoM")
    mono("HACKSTAGE 2026  /  BUCHAREST  /  12-13 DEC", W - 40, 30, 9, ON_ORANGE, anchor="r", font="MonoM")
    PAGE[0] += 1

def p02_problem():
    ground(G_CHAR)
    head(["Creative work", "should not depend", "on getting the perfect", "first take."], 40, 40, 66, TEXT, lead=0.96)
    text("Most sessions keep the first idea that works. Not because it was the best one, but because "
         "writing a second costs another evening, and by then the first one already sounds like the song.",
         40, 330, 15, DIM, width=430)
    # artefact: one region committed, the untried ones only exist as outlines
    x, y, w = 520, 330, 400
    rect(x, y, w, 150, LANE, r=10)
    ruler(x + 14, y + 10, w - 28, 8, DIM)
    lanes = 4
    for k in range(lanes):
        ly = y + 34 + k * 27
        line(x + 14, ly + 22, x + w - 14, ly + 22, RULE, 0.6)
        if k == 0:
            rect(x + 14, ly, 180, 21, ORANGE, r=4)
            mono("take 1  (kept, 2 am)", x + 20, ly + 6, 8, ON_ORANGE, "MonoM")
            roll(x + 120, ly + 2, 70, 17, melody(3, 8, rows=6), 8, 6, ON_ORANGE, panel=None, beat_lines=False, pad=2)
        else:
            rect(x + 14 + k * 22, ly + 1, 150 - k * 12, 19, None, r=4, stroke=DIM, lw=0.8, dash=(2, 3))
            mono(("the other chorus", "a slower bass", "never tried")[k - 1], x + 22 + k * 22, ly + 6, 8, DIM, alpha=0.7)
    folio(DIM, "the problem")

def p03_idea():
    ground(G_MINT)
    head(["Every part,", "written twice."], 40, 40, 104, INK, lead=0.93)
    text("TAKE is a music studio that writes each part of a song twice. "
         "You keep one, or you keep the best bars of both.", 44, 258, 17, INK, "Sans", width=420)
    mono("DRUMS / BASS / KEYS / MELODY", 44, 330, 9, ON_ORANGE, font="MonoM")
    # artefact: four parts, A row and B row each, a kept selection crosses both
    x, y, w = 500, 250, 420
    rect(x, y, w, 240, INK, r=10)
    parts = (("drums", DRUMS), ("bass", BASS), ("keys", KEYS), ("melody", LEAD))
    rnd = random.Random(5)
    for i, (nm, col) in enumerate(parts):
        ly = y + 14 + i * 56
        mono(nm, x + 14, ly + 4, 8.5, col, "MonoM")
        for j in range(2):
            ry = ly + 16 + j * 18
            mono("AB"[j], x + 14, ry + 2, 8, DIM)
            if nm == "drums":
                ns = drums(40 + i * 7 + j * 3, 16, busy=0.15 + 0.5 * j)
                rows = 3
            elif nm == "keys":
                ns, rows = chords(60 + j, 16, rows=8, voices=3, base=1), 8
            else:
                ns, rows = melody(70 + i * 9 + j * 17, 16, rows=8, density=0.8,
                                  lens=(1, 2, 2) if nm == "bass" else (0.5, 0.5, 1, 1.5)), 8
            roll(x + 30, ry, w - 44, 16, ns, 16, rows, col, alpha=1.0, panel=PANE, beat_lines=False, r=3, pad=2)
        # the kept bars
        k0 = rnd.choice((0, 1))
        for b in range(4):
            kept = (b + k0 + i) % 2
            bx = x + 30 + (w - 44) * b / 4
            rect(bx, ly + 15 + kept * 18, (w - 44) / 4, 18, None, r=3, stroke=TEXT, lw=1.3)
    mono("white outline = the bars you keep", 44, 350, 8.5, INK)
    folio(INK, "the idea")

def p04_how():
    ground(G_CHAR)
    head(["Describe. Generate.", "Compare. Compose."], 40, 36, 74, TEXT, lead=0.96)
    # one timeline, left to right; four sections like song markers
    x, y, w = 40, 230, 880
    rect(x, y, w, 210, LANE, r=10)
    secs = (("DESCRIBE", 0, 0.24), ("GENERATE", 0.24, 0.50), ("COMPARE", 0.50, 0.75), ("COMPOSE", 0.75, 1.0))
    for nm, a, b in secs:
        sx = x + 14 + (w - 28) * a
        sw = (w - 28) * (b - a)
        rect(sx + 1, y + 12, sw - 2, 20, ORANGE if nm == "DESCRIBE" else RAISE, r=4)
        mono(nm, sx + 8, y + 17, 9, ON_ORANGE if nm == "DESCRIBE" else TEXT, "MonoM")
        line(sx, y + 36, sx, y + 198, RULE, 0.8)
    sx0 = x + 14
    seg = (w - 28) / 4
    # describe: a typed brief on the lane
    brief = ["dark trap, F# minor", "140 bpm, night drive", "808, bell, flute", "energy: high in the hook"]
    for i, s in enumerate(brief):
        mono(s, sx0 + 10, y + 52 + i * 18, 9.5, TEXT if i < 3 else DIM)
    rect(sx0 + 10 + tw(brief[3], "Mono", 9.5) + 2, y + 52 + 3 * 18, 1.2, 12, ORANGE)
    text("Say what you want in words, plus tempo and key if you know them.", sx0 + 10, y + 150, 11, DIM, width=seg - 24)
    # generate: two takes appear
    gx = sx0 + seg
    for j in range(2):
        roll(gx + 10, y + 46 + j * 52, seg - 20, 44, melody(200 + j * 13, 16, rows=10, density=0.7 + j * 0.2,
             lens=(1, 2, 2) if j == 0 else (0.25, 0.5, 0.5)), 16, 10, (LEAD, DRUMS)[j], panel=PANE, r=6, pad=5)
        mono("take %d" % (j + 1), gx + 16, y + 49 + j * 52, 7.5, DIM)
    text("Two takes of every part, each with its own rhythm, melody and energy.", gx + 10, y + 160, 11, DIM, width=seg - 24)
    # compare: A/B with a playhead
    cx = sx0 + 2 * seg
    for j in range(2):
        rect(cx + 10, y + 46 + j * 52, seg - 20, 44, PANE, r=6)
        wave(cx + 16, y + 50 + j * 52, seg - 32, 36, 300 + j, (LEAD, DRUMS)[j], alpha=1.0 if j == 0 else 0.25)
    ph = cx + 10 + (seg - 20) * 0.58
    line(ph, y + 42, ph, y + 146, ORANGE, 1.6)
    tag("A", cx + 10, y + 150, ORANGE, filled=True, ink=ON_ORANGE)
    tag("B", cx + 36, y + 150, DIM)
    text("Switch A and B while it plays. Same bar, other take.", cx + 64, y + 150, 11, DIM, width=seg - 80)
    # compose: comp lane
    kx = sx0 + 3 * seg
    picks = (0, 1, 1, 0)
    for b, pk in enumerate(picks):
        bx = kx + 10 + (seg - 20) * b / 4
        rect(bx + 0.5, y + 46, (seg - 20) / 4 - 1, 44, (LEAD, DRUMS)[pk], r=4)
        roll(bx + 2, y + 48, (seg - 20) / 4 - 4, 40, melody(400 + b, 4, rows=8, lens=(0.5, 1)), 4, 8, CANVAS,
             panel=None, beat_lines=False, pad=2, alpha=0.7)
    mono("comp", kx + 12, y + 96, 8, DIM)
    text("Keep a section from either take. Undo anything.", kx + 10, y + 160, 11, DIM, width=seg - 24)
    tag("DESKTOP APP", 40, 462, DIM)
    tag("WEB EDITION, BUILT AT HACKSTAGE", 140, 462, ORANGE)
    PAGE[0] += 1
    mono("%02d / 15" % PAGE[0], W - 40, H - 30, 8.5, DIM, anchor="r")

def p05_two_takes():
    ground(G_LAV)
    head(["Dark Trap in F# Minor."], 40, 30, 62, INK)
    head(["Twice."], 40, 92, 62, INK, alpha=0.45)
    mono("DEMO PROJECT  /  140 BPM  /  F# MINOR  /  8 BARS SHOWN", 44, 168, 9, INK, font="MonoM")
    takes = (
        ("TAKE 01", "spacious, melodic, atmospheric", 0.25, (2, 2, 3, 4), 0.55, (1, 2, 3), 1),
        ("TAKE 02", "aggressive, rhythmic, busier percussion, another melody", 0.85, (0.25, 0.5, 0.5, 0.75), 0.9, (0.5, 1), 3),
    )
    for i, (nm, desc, busy, lens, dens, blens, jump) in enumerate(takes):
        x, y, w, h = 40 + i * 446, 196, 434, 300
        rect(x, y, w, h, CANVAS, r=10)
        mono(nm, x + 16, y + 14, 11, TEXT, "MonoM")
        text(desc, x + 16, y + 32, 11, DIM, width=w - 32)
        beats = 32
        iw = w - 74
        rows_y = (("melody", LEAD, 86, 70, melody(500 + i * 77, beats, density=dens, rows=12, lens=lens, jump=jump), 12),
                  ("keys", KEYS, 162, 40, chords(520 + i, beats, rows=8, every=8 if i == 0 else 2, voices=3, base=1), 8),
                  ("808", BASS, 208, 28, melody(530 + i * 5, beats, density=0.9, rows=5, lens=blens, jump=1), 5),
                  ("drums", DRUMS, 242, 44, drums(540 + i, beats, busy=busy), 3))
        for (nm2, col, yy, hh, ns, rows) in rows_y:
            mono(nm2, x + 16, y + yy + hh / 2 - 5, 8, col)
            roll(x + 58, y + yy, iw, hh, ns, beats, rows, col, panel=LANE, r=4, pad=3, bar=4)
        ruler(x + 61, y + 66, iw - 6, 8, DIM, size=7)
    PAGE[0] += 1
    mono("%02d / 15" % PAGE[0], W - 40, H - 30, 8.5, INK, anchor="r")
    mono("same brief, two writers that disagree", W - 40, 30, 9, INK, anchor="r")

def p06_take_folder():
    ground(G_CHAR)
    head(["Keep the best bars", "of every take."], 40, 30, 80, TEXT, lead=0.95)
    text("A take folder, like comping vocals. Swipe the bars you like on any take; "
         "the comp lane on top plays them in order and joins them with 8 ms crossfades.",
         600, 118, 13, DIM, width=320)
    x, y, w, h = 40, 210, 880, 290
    rect(x, y, w, h, LANE, r=10)
    hx = 160  # header width
    gx, gw = x + hx, w - hx - 16
    bars = 16
    ruler(gx, y + 10, gw, bars, DIM, every=1)
    # section markers
    for nm, a, b in (("INTRO", 0, 4), ("HOOK", 4, 8), ("VERSE", 8, 12), ("HOOK", 12, 16)):
        mono(nm, gx + gw * a / bars + 3, y + 26, 7.5, ORANGE, "MonoM")
    picks = [0, 0, 1, 1, 1, 0, 0, 0, 1, 1, 0, 0, 1, 1, 1, 0]
    cols = (LEAD, DRUMS)
    lanes = [("COMP", None, 46), ("Take 1", 0, 112), ("Take 2", 1, 184)]
    for nm, k, ly in lanes:
        lh = 58 if k is None else 62
        rect(x + 10, y + ly, hx - 20, lh, PANE, r=6)
        mono(nm, x + 20, y + ly + 10, 10, TEXT if k is None else cols[k], "MonoM")
        if k is None:
            mono("plays the kept bars", x + 20, y + ly + 28, 7.5, DIM)
        else:
            mono("%d of 16 bars kept" % sum(1 for p in picks if p == k), x + 20, y + ly + 28, 7.5, DIM)
            for j, s in enumerate("MS"):
                rect(x + 20 + j * 20, y + ly + 42, 16, 13, RAISE, r=3)
                mono(s, x + 28 + j * 20, y + ly + 44, 7.5, DIM, anchor="c")
        rect(gx, y + ly, gw, lh, PANE, r=6)
    bw = gw / bars
    # take lanes: full waveform dimmed, selected runs bright and outlined
    for k, ly in ((0, 112), (1, 184)):
        wave(gx + 4, y + ly + 6, gw - 8, 50, 900 + k, cols[k], alpha=0.22, step=1.5)
        b = 0
        while b < bars:
            if picks[b] == k:
                e = b
                while e < bars and picks[e] == k:
                    e += 1
                sx = gx + b * bw
                rect(sx + 1, y + ly + 2, (e - b) * bw - 2, 58, cols[k], r=5, alpha=0.16)
                c.saveState()
                p = c.beginPath()
                p.roundRect(sx + 1, Y(y + ly + 60), (e - b) * bw - 2, 58, 5)
                c.clipPath(p, stroke=0, fill=0)
                wave(gx + 4, y + ly + 6, gw - 8, 50, 900 + k, cols[k], alpha=1.0, step=1.5)
                c.restoreState()
                rect(sx + 1, y + ly + 2, (e - b) * bw - 2, 58, None, r=5, stroke=cols[k], lw=1.4)
                b = e
            else:
                b += 1
    # comp lane: same audio, assembled
    for b in range(bars):
        k = picks[b]
        c.saveState()
        p = c.beginPath()
        p.rect(gx + b * bw, Y(y + 46 + 58), bw, 58)
        c.clipPath(p, stroke=0, fill=0)
        wave(gx + 4, y + 50, gw - 8, 50, 900 + k, cols[k], step=1.5)
        c.restoreState()
    for b in range(1, bars):
        if picks[b] != picks[b - 1]:
            xx = gx + b * bw
            rect(xx - 4, y + 46, 8, 58, TEXT, alpha=0.18)
            line(xx, y + 44, xx, y + 250, ORANGE, 1.0, dash=(2, 2))
    mono("8 ms", gx + 2 * bw + 5, y + 106, 7.5, ORANGE)
    # playhead
    ph = gx + bw * 9.4
    line(ph, y + 20, ph, y + 252, ORANGE, 1.8)
    tag("DESKTOP APP: AUDIO TAKES, ANY BAR RANGE", x + 10, y + 260, DIM)
    tag("WEB EDITION: COMP BY SECTION, WITH UNDO", x + 290, y + 260, ORANGE)
    PAGE[0] += 1
    mono("%02d / 15" % PAGE[0], W - 40, H - 30, 8.5, DIM, anchor="r")

def p07_studio():
    ground(G_ORANGE)
    head(["Then it", "is a", "studio."], 40, 30, 76, INK, lead=0.93)
    text("Five tracks, regions you can move, mute and solo, a volume per track, "
         "and a piano roll behind every region. The two takes are where it starts, not the whole app.",
         40, 262, 13.5, ON_ORANGE, width=300)
    tag("DESKTOP APP", 40, 366, INK)
    tag("WEB EDITION", 128, 366, INK)
    text("Desktop also has an audio editor, a step sequencer, a mixer with 12 effects, automation, a sampler "
         "and a live grid.", 40, 394, 11.5, ON_ORANGE, width=300)
    x, y, w, h = 370, 40, 550, 460
    rect(x, y, w, h, CANVAS, r=10)
    # transport strip
    rect(x + 12, y + 12, w - 24, 30, LANE, r=6)
    mono("DARK TRAP IN F# MINOR", x + 24, y + 22, 9, TEXT, "MonoM")
    mono("140  F#m  4/4   009.3.1", x + w - 24, y + 22, 9, ORANGE, anchor="r", font="MonoM")
    hx = 120
    gx, gw = x + hx + 12, w - hx - 24
    ruler(gx, y + 52, gw, 16, DIM, every=2, size=7)
    tracks = (("Drums", DRUMS, 0.78, "", 1), ("Bass", BASS, 0.66, "", 2), ("Keys", KEYS, 0.55, "M", 3),
              ("Melody", LEAD, 0.72, "S", 4), ("Vocals", VOCAL, 0.6, "", 5))
    rnd = random.Random(77)
    for i, (nm, col, vol, on, sd) in enumerate(tracks):
        ty = y + 72 + i * 76
        rect(x + 12, ty, hx - 6, 68, LANE, r=6)
        rect(x + 12, ty, 4, 68, col, r=2)
        text(nm, x + 24, ty + 8, 12, TEXT, "SansM")
        for j, s in enumerate("MS"):
            act = (s == on)
            rect(x + 24 + j * 22, ty + 30, 18, 14, (ORANGE if s == "S" else BASS) if act else RAISE, r=3)
            mono(s, x + 33 + j * 22, ty + 32, 8, INK if act else DIM, anchor="c", font="MonoM")
        rect(x + 24, ty + 54, hx - 30, 3, RAISE, r=1.5)
        rect(x + 24, ty + 54, (hx - 30) * vol, 3, col, r=1.5)
        rect(gx, ty, gw, 68, LANE, r=6)
        # regions
        segs = {0: [(0, 4), (4, 12), (12, 16)], 1: [(4, 16)], 2: [(0, 8), (8, 16)], 3: [(4, 8), (12, 16)], 4: [(8, 12), (12, 16)]}[i]
        muted = (on == "M")
        for (a, b) in segs:
            rx = gx + gw * a / 16 + 1
            rw = gw * (b - a) / 16 - 2
            rect(rx, ty + 3, rw, 62, col, r=5, alpha=0.35 if muted else 1.0)
            if nm == "Vocals":
                wave(rx + 4, ty + 16, rw - 8, 44, 1000 + a, CANVAS, alpha=0.6, step=1.4)
            elif nm == "Drums":
                roll(rx, ty + 14, rw, 50, drums(1100 + a, (b - a) * 4, busy=0.4), (b - a) * 4, 3, CANVAS,
                     panel=None, beat_lines=False, pad=3, alpha=0.6)
            elif nm == "Keys":
                roll(rx, ty + 14, rw, 50, chords(1200 + a, (b - a) * 4, rows=8, every=4, base=1), (b - a) * 4, 8, CANVAS,
                     panel=None, beat_lines=False, pad=3, alpha=0.6)
            else:
                roll(rx, ty + 14, rw, 50, melody(1300 + a + i * 50, (b - a) * 4, rows=9,
                     lens=(1, 2) if nm == "Bass" else (0.5, 0.5, 1)), (b - a) * 4, 9, CANVAS,
                     panel=None, beat_lines=False, pad=3, alpha=0.6)
            mono(nm.lower() + (" (muted)" if muted and a == 0 else ""), rx + 5, ty + 5, 7, CANVAS, "MonoM")
    ph = gx + gw * 9.3 / 16
    line(ph, y + 50, ph, y + 450, ORANGE, 1.6)
    PAGE[0] += 1
    mono("%02d / 15" % PAGE[0], 40, H - 30, 8.5, ON_ORANGE)

def p08_music():
    ground(G_CHAR)
    head(["Four parts.", "Four sections."], 40, 30, 80, TEXT, lead=0.95)
    head(["One song."], 40, 182, 80, ORANGE)
    text("Each take is a whole arrangement: drums, bass, keys and melody across intro, hook, verse and hook. "
         "Parts drop out and come back, so the energy moves the way a real song does.",
         560, 50, 13.5, DIM, width=360)
    x, y, w, h = 40, 290, 880, 210
    hx = 92
    gx, gw = x + hx, w - hx
    secs = (("INTRO", 0, 4, 0.35), ("HOOK", 4, 8, 1.0), ("VERSE", 8, 12, 0.6), ("HOOK", 12, 16, 1.0))
    parts = (("drums", DRUMS), ("bass", BASS), ("keys", KEYS), ("melody", LEAD))
    present = {"INTRO": ("keys", "melody"), "HOOK": ("drums", "bass", "keys", "melody"), "VERSE": ("drums", "bass", "keys")}
    for si, (nm, a, b, en) in enumerate(secs):
        sx = gx + gw * a / 16
        sw = gw * (b - a) / 16
        mono(nm, sx + 4, y, 9, ORANGE if nm == "HOOK" else TEXT, "MonoM")
        mono("bars %d-%d" % (a + 1, b), sx + sw - 6, y, 8, DIM, anchor="r")
        # energy line
        rect(sx + 4, y + 16, (sw - 8) * en, 3, ORANGE if nm == "HOOK" else DIM, r=1.5)
    for pi, (pn, col) in enumerate(parts):
        ly = y + 30 + pi * 44
        mono(pn, x, ly + 14, 9, col, "MonoM")
        rect(gx, ly, gw, 38, LANE, r=6)
        for si, (nm, a, b, en) in enumerate(secs):
            if pn not in present[nm]:
                continue
            sx = gx + gw * a / 16 + 2
            sw = gw * (b - a) / 16 - 4
            rect(sx, ly + 2, sw, 34, col, r=5, alpha=0.18)
            beats = (b - a) * 4
            if pn == "drums":
                ns, rows = drums(1400 + si, beats, busy=0.6 if nm == "HOOK" else 0.2), 3
            elif pn == "keys":
                ns, rows = chords(1500 + (si % 2), beats, rows=8, every=4, base=1), 8
            elif pn == "bass":
                ns, rows = melody(1600 + si, beats, rows=6, lens=(1, 2, 2), jump=1), 6
            else:
                ns, rows = melody(1700 + (0 if nm == "HOOK" else si), beats, rows=9,
                                  lens=(0.5, 1, 1) if nm == "HOOK" else (2, 3), density=0.85), 9
            roll(sx, ly + 2, sw, 34, ns, beats, rows, col, panel=None, beat_lines=False, pad=4)
    mono("the hooks share one melody; the verse leaves it out", gx + gw, y + 212, 8.5, DIM, anchor="r")
    PAGE[0] += 1
    mono("%02d / 15" % PAGE[0], W - 40, 30, 8.5, DIM, anchor="r")

def p09_control():
    ground(G_MINT)
    head(["Your hands", "stay on it."], 40, 30, 62, INK, lead=0.95)
    lines = (("click", "add a note where you click"),
             ("drag", "move it, or pull its end to make it longer"),
             ("delete", "take it out"),
             ("play", "on screen, on the computer keyboard, or a USB / MIDI keyboard"))
    yy = 190
    for k, v in lines:
        mono(k.upper(), 44, yy + 2, 10, ON_ORANGE, "MonoM")
        yy = text(v, 120, yy, 14, INK, width=250) + 10
    tag("DESKTOP APP: MIDI KEYBOARDS, MIDI LEARN", 44, 350, INK)
    tag("WEB EDITION: WEB MIDI, ON-SCREEN PIANO", 44, 376, INK)
    x, y, w, h = 440, 40, 480, 460
    rect(x, y, w, h, CANVAS, r=10)
    mono("MELODY  /  TAKE 02  /  BARS 5-8", x + 16, y + 14, 9, TEXT, "MonoM")
    rows, beats = 16, 16
    kx, kw = x + 16, 56
    gx, gy, gw, gh = x + 16 + kw, y + 36, w - 32 - kw, 300
    # side keys
    for r in range(rows):
        ry = gy + gh - (r + 1) * gh / rows
        blk = r % 12 in (1, 3, 6, 8, 10)
        rect(kx, ry + 0.5, kw - 4, gh / rows - 1, RAISE if blk else DIM, r=2)
        if blk:
            rect(gx, ry, gw, gh / rows, LANE)
    ns = melody(1800, beats, rows=rows, density=0.85, lens=(0.5, 0.5, 1, 1, 2), jump=3)
    roll(gx - 8, gy - 8, gw + 16, gh + 16, ns, beats, rows, LEAD, panel=None, pad=8)
    # editing marks: a selected note being dragged, a new note added, a deleted ghost
    rh = gh / rows
    bx = lambda b: gx + gw * b / beats
    sel = (bx(6), gy + gh - 11 * rh, bx(8) - bx(6), rh * 0.8)
    rect(sel[0], sel[1] + rh * 0.1, sel[2], sel[3], ORANGE, r=1.8)
    rect(sel[0] - 2, sel[1] + rh * 0.1 - 2, sel[2] + 4, sel[3] + 4, None, r=3, stroke=TEXT, lw=1)
    rect(bx(4.5), gy + gh - 9 * rh + rh * 0.1, bx(6) - bx(4.5) - 1, rh * 0.8, None, r=1.8, stroke=ORANGE, lw=0.8, dash=(2, 2))
    line(bx(6) - 1, gy + gh - 8.5 * rh, sel[0] + 2, sel[1] + rh * 0.5, ORANGE, 0.8, dash=(1, 2))
    mono("drag", sel[0] + sel[2] + 6, sel[1] + 1, 8, ORANGE)
    rect(bx(12), gy + gh - 4 * rh + rh * 0.1, bx(13) - bx(12) - 1, rh * 0.8, None, r=1.8, stroke=DIM, lw=0.8, dash=(1.5, 2))
    mono("deleted", bx(12), gy + gh - 4 * rh - 11, 8, DIM)
    # velocity lane
    vy = gy + gh + 10
    rect(gx, vy, gw, 30, LANE, r=4)
    rnd = random.Random(9)
    for (t, L, r) in ns:
        v = 0.4 + 0.6 * rnd.random()
        line(bx(t) + 1, vy + 28, bx(t) + 1, vy + 28 - 24 * v, LEAD, 1.6)
    keyboard(x + 16, y + 386, w - 32, 60, octaves=3, lit=(6, 9, 13, 18), lit_col=ORANGE, white=TEXT, black=CANVAS)
    mono("F#  A  C#  F#", x + w - 16, y + 372, 8, ORANGE, anchor="r", font="MonoM")
    PAGE[0] += 1
    mono("%02d / 15" % PAGE[0], 40, H - 30, 8.5, INK)

def p10_ai():
    ground(G_CHAR)
    head(["You choose who", "does the writing."], 40, 28, 70, TEXT, lead=0.95)
    text("Whichever engine writes, it only answers in structured notes, and nothing it says reaches the song "
         "before TAKE has clamped it.", 600, 40, 13, DIM, width=320)
    # the pipeline as arrangement regions on staggered lanes
    x, y, w = 40, 176, 880
    rect(x, y, w, 214, LANE, r=10)
    ruler(x + 14, y + 8, w - 28, 7, DIM, size=7)
    steps = (("brief", "words, plus bpm|and key if known", ORANGE, 0),
             ("interpretation", "tempo, key, chords,|sections, parts", BASS, 1),
             ("two takes", 'JSON notes|{"t":4.5,"p":66}', LEAD, 2),
             ("sanitizer", "clamps, drops, caps|every answer", ORANGE, 3),
             ("compare", "A / B while|playing", DRUMS, 2),
             ("comp", "best sections|of each take", KEYS, 1),
             ("export", "WAV, MIDI, stems,|project JSON", TEXT, 0))
    sw = (w - 28) / 7
    for i, (nm, sub, col, lane) in enumerate(steps):
        rx = x + 14 + i * sw + 2
        ry = y + 28 + lane * 44
        rect(rx, ry, sw * 1.0 - 4, 41, col, r=5)
        mono(nm, rx + 6, ry + 5, 8.5, INK, "MonoM")
        for j, sl in enumerate(sub.split("|")):
            mono(sl, rx + 6, ry + 19 + j * 10, 7, INK)
        if i:
            px = x + 14 + i * sw
            line(px, y + 28 + steps[i - 1][3] * 44 + 20, px, ry + 20, DIM, 0.8, dash=(1.5, 2))
    mono("one pass, left to right", x + w - 14, y + 196, 8, DIM, anchor="r")
    # the three engines as three lanes
    ey = 400
    engines = (("built-in rules", "not AI. Seeded rules for rhythm, harmony and melody. Instant, offline.", DIM),
               ("music model on your PC", "Anticipatory Music Transformer, stanford-crfm/music-small-800k. Runs offline.", KEYS),
               ("Gemini, your own key", "shows exactly what will be sent before anything leaves the machine.", LEAD))
    for i, (nm, sub, col) in enumerate(engines):
        ex = 40 + i * 296
        rect(ex, ey, 288, 74, PANE, r=10)
        rect(ex, ey, 5, 74, col, r=2)
        text(nm, ex + 16, ey + 10, 13, TEXT, "SansM")
        text(sub, ex + 16, ey + 32, 10.5, DIM, width=262, lead=1.3)
    tag("DESKTOP APP: ALL THREE ENGINES", 40, 486, DIM)
    tag("WEB EDITION: RULE-BASED COMPOSER, NO MODEL IN THE BROWSER", 236, 486, ORANGE)
    PAGE[0] += 1
    mono("%02d / 15" % PAGE[0], W - 40, H - 30, 8.5, DIM, anchor="r")

def p11_who():
    ground(G_LAV)
    head(["For whoever is in", "the room at 2 am."], 40, 30, 78, INK, lead=0.95)
    people = (
        ("producer", "Has a hook at 2 am and no bassline. Gets two, keeps the second one's first half.", BASS),
        ("artist", "Hums the idea into a brief, hears it two ways, chooses without a producer in the room yet.", VOCAL),
        ("songwriter", "Keeps the lyric, tries the chorus over a busier take before committing to it.", KEYS),
        ("studio", "Starts a session with sketches instead of a blank grid. Stems out when the band arrives.", LEAD),
        ("A&R / label", "Hears two versions of the same idea before the session is booked, not after.", DRUMS),
        ("music team", "Passes one .take file around. The takes and the comp come with it.", TEXT),
    )
    x, y, w = 40, 200, 880
    rect(x, y, w, 300, INK, r=10)
    hx = 130
    for i, (nm, s, col) in enumerate(people):
        ly = y + 12 + i * 47.5
        mono(nm, x + 16, ly + 14, 10, col, "MonoM")
        rect(x + hx, ly, w - hx - 14, 42, LANE, r=6)
        rnd = random.Random(2000 + i)
        st = rnd.uniform(0.0, 0.2)
        rx = x + hx + (w - hx - 14) * st
        rw = tw(s, "Sans", 12.5) + 30
        rect(rx, ly + 3, rw, 36, col, r=5)
        text(s, rx + 12, ly + 13, 12.5, INK)
        # a few notes after the region, as if the idea goes on
        rest = x + w - 14 - (rx + rw) - 10
        if rest > 40:
            roll(rx + rw + 6, ly + 4, rest, 34, melody(2100 + i, 8, rows=6, lens=(0.5, 1, 1)), 8, 6, col,
                 panel=None, beat_lines=False, pad=2, alpha=0.5)
    PAGE[0] += 1
    mono("%02d / 15" % PAGE[0], W - 40, 30, 8.5, INK, anchor="r")

def p12_impact():
    ground(G_CHAR)
    head(["Nothing is final", "until you keep it."], 40, 30, 82, TEXT, lead=0.95)
    items = (("time", "The second version of an idea costs seconds, not another evening. Alternatives stop being a luxury."),
             ("control", "The software proposes; the artist chooses, bar by bar. Nothing is written into the song behind their back."),
             ("reversible", "Every generate, keep and comp is one undo step. The take you turned down is still in the folder."))
    yy = 236
    for k, v in items:
        mono(k.upper(), 40, yy + 3, 9.5, ORANGE, "MonoM")
        yy = text(v, 150, yy, 14, TEXT, width=330) + 18
    # artefact: undo history lane + two faders
    x, y, w, h = 530, 220, 390, 280
    rect(x, y, w, h, LANE, r=10)
    mono("HISTORY", x + 16, y + 14, 9, DIM, "MonoM")
    hist = ("generate two takes", "keep take 2, bars 5-8", "keep take 1, hook", "move melody up an octave", "undo")
    for i, s in enumerate(hist):
        ry = y + 34 + i * 26
        last = (i == len(hist) - 1)
        rect(x + 16, ry, 210, 21, ORANGE if last else PANE, r=4, alpha=1.0 if i < 4 or last else 1)
        mono(s, x + 24, ry + 6, 8.5, ON_ORANGE if last else (TEXT if i < 3 else DIM), "MonoM" if last else "Mono")
    line(x + 16 + 220, y + 34 + 3 * 26 + 10, x + 16 + 220, y + 34 + 4 * 26 + 10, ORANGE, 1)
    for i, (lv, col) in enumerate(((0.8, LEAD), (0.18, DRUMS))):
        fader(x + 290 + i * 54, y + 40, 180, lv, col)
        mono("TAKE %d" % (i + 1), x + 290 + i * 54, y + 232, 8, col, anchor="c", font="MonoM")
    mono("turned down, not deleted", x + 317, y + 252, 7.5, DIM, anchor="c")
    PAGE[0] += 1
    mono("%02d / 15" % PAGE[0], W - 40, H - 30, 8.5, DIM, anchor="r")

def p13_hackstage():
    ground(G_MINT)
    head(["HACKSTAGE."], 40, 26, 120, INK)
    mono("GLOBAL RECORDS GROUP  /  BUCHAREST  /  12-13 DECEMBER 2026  /  24 HOURS", 44, 152, 9.5, INK, font="MonoM")
    text("TAKE answers Tools for Artists & Talents: it puts a second take in the artist's hands. It links to "
         "Content & Production, because what comes out is a produced arrangement with stems, MIDI and a mix.",
         44, 176, 14, INK, width=600)
    # judging as one timeline, widths = weights
    x, y, w = 40, 258, 880
    rect(x, y, w, 158, INK, r=10)
    crit = (("Impact", 30, ORANGE, "Turns 'one more version' from an evening into a click. The artist chooses; nothing is final until kept."),
            ("Functionality", 25, KEYS, "Desktop app: full studio, 167 test cases, 67-check self-test. Web edition runs the whole flow, built here."),
            ("Originality", 20, DRUMS, "Two takes plus a take folder for generated music, comped like vocals."),
            ("Applicability", 15, BASS, "WAV, MIDI, stems, JSON. Fits any studio."),
            ("Presentation", 10, LEAD, "Live demo of the web edition."))
    ix, iw = x + 14, w - 28
    cx = ix
    for nm, pct, col, s in crit:
        cw = iw * pct / 100
        rect(cx + 1, y + 14, cw - 2, 30, col, r=5)
        mono("%s %d%%" % (nm.upper() if pct >= 15 else nm[:7].upper() + ".", pct), cx + 8, y + 24, 8.5 if pct >= 15 else 7.5, INK, "MonoM")
        text(s, cx + 6, y + 56, 11.5 if pct >= 15 else 10, TEXT, width=cw - 14, lead=1.32)
        cx += cw
    mono("width of each region = its weight in the judging", x + w - 14, y + 140, 8, DIM, anchor="r")
    # the 24 hours, as a ruler
    ry = 440
    mono("THE 24 HOURS", 44, ry, 9, INK, "MonoM")
    rx0, rw = 160, 760
    line(rx0, ry + 22, rx0 + rw, ry + 22, INK, 1.2)
    for hh in range(25):
        xx = rx0 + rw * hh / 24
        line(xx, ry + 22, xx, ry + (12 if hh % 6 == 0 else 17), INK, 1 if hh % 6 == 0 else 0.6)
        if hh % 6 == 0:
            mono("%dh" % hh, xx, ry, 8, INK, anchor="c")
    rect(rx0 + 2, ry + 28, rw - 4, 22, INK, r=4)
    rnd = random.Random(31)
    for k in range(70):
        t0 = rnd.random() * 0.97
        rect(rx0 + 6 + (rw - 12) * t0, ry + 31 + rnd.randint(0, 3) * 4, rnd.uniform(4, 16), 3, ORANGE, r=1)
    mono("web edition, written inside these hours", rx0 + rw, ry + 56, 8, INK, anchor="r")
    PAGE[0] += 1
    mono("%02d / 15" % PAGE[0], W - 40, 30, 8.5, INK, anchor="r")

def p14_vision():
    ground(G_CHAR)
    tag("NEXT. PLANNED, NOT BUILT", 40, 34, ORANGE, size=10)
    head(["What comes", "after the take."], 40, 64, 82, TEXT, lead=0.95)
    text("Drawn as empty regions on purpose: none of this exists yet.", 600, 76, 13, DIM, width=320)
    x, y, w = 40, 250, 880
    rect(x, y, w, 250, LANE, r=10)
    ruler(x + 14, y + 10, w - 28, 12, DIM, size=7)
    items = (("regenerate one bar", "Ask again for bar 7 only. The rest stays.", 0.0, 0.34, LEAD),
             ("two takes to the label", "Send both to a manager or A&R; they vote per section.", 0.2, 0.6, DRUMS),
             ("clips for TikTok / Instagram", "Short vertical clips cut from the kept take, ready to post. HACKSTAGE's automated content idea.", 0.42, 0.95, ORANGE),
             ("stems to the label", "Stems and the project go straight to the label's drive.", 0.62, 1.0, BASS))
    for i, (nm, s, a, b, col) in enumerate(items):
        ly = y + 30 + i * 54
        rx = x + 14 + (w - 28) * a
        rw = (w - 28) * (b - a)
        rect(rx, ly, rw, 50, None, r=6, stroke=col, lw=1.3, dash=(4, 3))
        mono(nm, rx + 10, ly + 7, 9.5, col, "MonoM")
        text(s, rx + 10, ly + 23, 10.5, DIM, width=rw - 20)
    PAGE[0] += 1
    mono("%02d / 15" % PAGE[0], W - 40, H - 30, 8.5, DIM, anchor="r")

def p15_close():
    ground(G_CHAR)
    head("TAKE.", 30, 18, 250, ORANGE, weight=0.03)
    text("Never settle for the first take.", 44, 262, 30, TEXT, "SansM")
    text("Go and turn something down.", 44, 304, 15, DIM)
    x0, w = 44, 760
    for i, lab in enumerate(("TAKE 1", "TAKE 2")):
        y = 352 + i * 78
        rect(x0, y, w, 66, LANE, r=10)
        mono(lab, x0 + 14, y + 10, 9, ORANGE, "MonoM")
        mono("kept: bars 1-4, 9-12" if i == 0 else "kept: bars 5-8, 13-16", x0 + 14, y + 46, 7.5, DIM)
        notes = melody(11 + i * 30, 32, density=0.75 - i * 0.05, rows=10, lens=(0.5, 0.5, 1, 1.5, 2) if i == 0 else (0.25, 0.5, 0.5, 1))
        iw = w - 130
        roll(x0 + 120, y + 4, iw, 58, notes, 32, 10, (LEAD, DRUMS)[i], panel=None, grid=RAISE, alpha=0.25)
        for seg in ((0, 8), (16, 24)) if i == 0 else ((8, 16), (24, 32)):
            c.saveState()
            p = c.beginPath()
            p.rect(x0 + 120 + 8 + (iw - 16) * seg[0] / 32, Y(y + 66), (iw - 16) * (seg[1] - seg[0]) / 32, 66)
            c.clipPath(p, stroke=0, fill=0)
            roll(x0 + 120, y + 4, iw, 58, notes, 32, 10, (LEAD, DRUMS)[i], panel=None, beat_lines=False)
            c.restoreState()
    for i, lvl in enumerate((0.8, 0.8)):
        fader(860 + i * 44, 360, 132, lvl, (LEAD, DRUMS)[i])
        mono("T%d" % (i + 1), 860 + i * 44, 500, 8.5, DIM, anchor="c", font="MonoM")
    mono("github.com/Iustin247/take  /  AGPL  /  WINDOWS, C++20, JUCE 8", 44, 512, 9, DIM, font="MonoM")
    PAGE[0] += 1


for fn in (p01_cover, p02_problem, p03_idea, p04_how, p05_two_takes, p06_take_folder, p07_studio, p08_music,
           p09_control, p10_ai, p11_who, p12_impact, p13_hackstage, p14_vision, p15_close):
    fn()
    c.showPage()
c.save()
print("wrote", OUT)

if "--png" in sys.argv:
    import pypdfium2 as pdfium
    prev = os.path.join(HERE, "preview")
    os.makedirs(prev, exist_ok=True)
    pdf = pdfium.PdfDocument(OUT)
    for i in range(len(pdf)):
        pdf[i].render(scale=1.0).to_pil().save(os.path.join(prev, "page-%02d.png" % (i + 1)))
    print("previews in", prev, len(pdf), "pages")
