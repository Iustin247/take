"""A fake engine for tests: deterministic chord tones, no model, no network."""

import time

from .constraints import Constraints


class FakeEngine:
    def generate(self, plan, progress, partial, cancelled):
        parts = []
        roles = [p.get("role", "") for p in plan.get("parts", []) if isinstance(p, dict)]
        delay = float(plan.get("fake_delay", 0) or 0)
        for index, role in enumerate(roles):
            if cancelled():
                return {"parts": parts}
            c = Constraints(plan, role)
            notes = []
            for bar in range(c.num_bars):
                start = bar * c.beats_per_bar
                pitches = c.chord_tones(bar)
                if role == "drums":
                    for beat in range(c.beats_per_bar):
                        notes.append([36 if beat % 2 == 0 else 38, start + beat, 0.25, 100])
                        notes.append([42, start + beat + 0.5, 0.25, 80])
                else:
                    pitch = pitches[0] if role == "bass" else pitches[index % len(pitches)]
                    notes.append([pitch, start, c.beats_per_bar, 90])
            part = {"role": role, "notes": notes}
            parts.append(part)
            partial(part)
            progress((index + 1) / max(1, len(roles)), role)
            if delay:
                time.sleep(delay)
        return {"parts": parts}
