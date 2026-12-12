"""What sampling may choose from (spec section 10). Every choice inside these limits is the model's.

Times are in beats from the start of the range being written.
"""

MAJOR = (0, 2, 4, 5, 7, 9, 11)
MINOR = (0, 2, 3, 5, 7, 8, 10)

RANGES = {
    "bass": (28, 60),
    "keys": (36, 96),
    "pad": (36, 84),
    "lead": (48, 100),
    "drums": (35, 51),
}

DRUM_KIT = (36, 38, 42, 46, 49, 51)  # kick, snare, closed hat, open hat, crash, ride


def _int(value, default, lo, hi):
    try:
        v = int(value)
    except (TypeError, ValueError):
        return default
    return max(lo, min(hi, v))


class Constraints:
    def __init__(self, plan, role):
        self.role = role if role in RANGES else "keys"
        self.beats_per_bar = _int(plan.get("beatsPerBar"), 4, 1, 16)
        self.num_bars = _int(plan.get("numBars"), 4, 1, 512)
        self.key_root = _int(plan.get("keyRoot"), 0, 0, 11)
        self.minor = bool(plan.get("minor", False))
        chords = plan.get("chords") if isinstance(plan.get("chords"), list) else []
        self.chords = []
        for i in range(self.num_bars):
            c = chords[i] if i < len(chords) and isinstance(chords[i], dict) else {}
            self.chords.append((_int(c.get("root"), self.key_root, 0, 11), bool(c.get("minor", self.minor))))
        self.grid = 0.5 if self.role == "bass" else 0.25
        self.low, self.high = RANGES[self.role]
        self.max_gap = 2.0 * self.beats_per_bar  # the longest silence allowed, in beats
        self.end = float(self.num_bars * self.beats_per_bar)

    # ---- pitches
    def scale(self):
        return {(self.key_root + s) % 12 for s in (MINOR if self.minor else MAJOR)}

    def chord_tones(self, bar):
        root, minor = self.chords[max(0, min(bar, self.num_bars - 1))]
        pcs = (root, (root + (3 if minor else 4)) % 12, (root + 7) % 12)
        centre = (self.low + self.high) // 2
        return [min((p for p in range(self.low, self.high + 1) if p % 12 == pc), key=lambda p: abs(p - centre)) for pc in pcs]

    def allowed_pitches(self, start):
        """Pitches allowed for a note starting at `start` (beats)."""
        if self.role == "drums":
            return [p for p in DRUM_KIT if self.low <= p <= self.high]
        bar = int(start // self.beats_per_bar)
        root, minor = self.chords[max(0, min(bar, self.num_bars - 1))]
        in_bar = start - bar * self.beats_per_bar
        if self.role == "bass" and in_bar == 0:
            return [p for p in range(self.low, self.high + 1) if p % 12 == root]  # the root at a chord's start
        on_beat = abs(in_bar - round(in_bar)) < 1e-9
        if on_beat:
            tones = {root, (root + (3 if minor else 4)) % 12, (root + 7) % 12}
            return [p for p in range(self.low, self.high + 1) if p % 12 in tones]  # chord tones on the beat
        scale = self.scale()
        return [p for p in range(self.low, self.high + 1) if p % 12 in scale]

    # ---- times
    def allowed_starts(self, after, notes_so_far=0):
        """Slots on the grid from `after`, no later than the longest gap allows, inside the range."""
        first = after if after == 0 else after
        slots = []
        t = round(first / self.grid) * self.grid
        if t < first - 1e-9:
            t += self.grid
        limit = min(self.end - self.grid, after + self.max_gap)
        while t <= limit + 1e-9:
            slots.append(round(t, 6))
            t += self.grid
        return slots

    def paced(self, slots, now, notes_so_far, target_density=1.0):
        """Pacing: if the part is behind (too few notes for the time gone), keep only the nearer slots so the end
        is not left empty."""
        if not slots:
            return slots
        expected = (now / self.beats_per_bar) * target_density
        if notes_so_far + 1 < expected:
            return slots[: max(1, len(slots) // 2)]
        return slots

    def allowed_lengths(self, start):
        longest = min(4.0, self.end - start)
        lengths = []
        n = 1
        while n * self.grid <= longest + 1e-9:
            lengths.append(round(n * self.grid, 6))
            n += 1
        return lengths or [round(min(self.grid, max(0.0, self.end - start)), 6)]
