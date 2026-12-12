"""The Anticipatory Music Transformer (stanford-crfm/music-small-800k, revision fa800530) with the
`anticipation` library (commit af37397), on the CPU.

Each part is infilled with the music before it as the prompt and the other parts as anticipated controls,
in the order keys, pad, bass, drums, lead. Sampling only chooses inside the limits of `Constraints`; every
choice inside them is the model's. The key/value cache is kept between notes; the history window moves only
when it is full (re-reading the history for every note is about eight times slower).

Never uses the network: the model is loaded with local_files_only from the folder setup_model.ps1 filled.
"""

import math
import os
import random

from .constraints import Constraints

MODEL = "stanford-crfm/music-small-800k"
REVISION = "fa800530"
ORDER = ("keys", "pad", "bass", "drums", "lead")
PROGRAM = {"keys": 0, "pad": 89, "bass": 33, "lead": 80, "drums": 128}  # General MIDI; 128 is drums in AMT
DELTA_SECONDS = 5  # how far ahead anticipated controls appear


def interleave(events, controls, delta_ticks):
    """Event and control triples merged in sequence order: a control at time t goes in once the events reach
    t - delta (anticipation). Both are lists of (time, dur, note) in ticks; returns ('e'|'c', triple) pairs."""
    out = []
    pending = sorted(controls)
    for e in sorted(events):
        while pending and pending[0][0] - delta_ticks <= e[0]:
            out.append(("c", pending.pop(0)))
        out.append(("e", e))
    out.extend(("c", c) for c in pending)
    return out


def beats_to_ticks(beats, bpm, resolution):
    return int(round(beats * 60.0 / bpm * resolution))


def ticks_to_beats(ticks, bpm, resolution):
    return ticks / resolution * bpm / 60.0


class AmtEngine:
    def __init__(self, model_dir):
        import torch  # noqa: F401  (fail early if the environment is incomplete)
        from anticipation import vocab
        from transformers import AutoModelForCausalLM

        self.torch = __import__("torch")
        self.v = vocab
        self.torch.set_num_threads(max(1, (os.cpu_count() or 2) - 1))
        self.model = AutoModelForCausalLM.from_pretrained(
            MODEL, revision=REVISION, cache_dir=os.path.join(model_dir, "hf"), local_files_only=True
        ).eval()

    # ---- tokens
    def tokens_of(self, triple, control=False):
        t, d, n = triple
        v = self.v
        offset = v.CONTROL_OFFSET if control else 0
        return [offset + v.TIME_OFFSET + t, offset + v.DUR_OFFSET + d, offset + v.NOTE_OFFSET + n]

    # ---- sampling with the key/value cache
    def _feed(self, state, tokens):
        if not tokens:
            return
        ids = self.torch.tensor([tokens], dtype=self.torch.long)
        with self.torch.no_grad():
            out = self.model(input_ids=ids, past_key_values=state["past"], use_cache=True)
        state["past"] = out.past_key_values
        state["logits"] = out.logits[0, -1]
        state["tokens"].extend(tokens)

    def _choose(self, state, allowed, rng, top_p=0.98):
        """Sample one of `allowed` token ids from the model's next-token distribution."""
        logits = state["logits"]
        idx = self.torch.tensor(allowed, dtype=self.torch.long)
        probs = self.torch.softmax(logits[idx].float(), dim=0).tolist()
        ranked = sorted(zip(probs, allowed), reverse=True)
        kept, total = [], 0.0
        for p, tok in ranked:
            kept.append((p, tok))
            total += p
            if total >= top_p:
                break
        r = rng.random() * total
        for p, tok in kept:
            r -= p
            if r <= 0:
                return tok
        return kept[-1][1]

    def _restart(self, state, history, controls_left):
        """Builds the cache from the history (the window moved, or the first note)."""
        v = self.v
        state["past"] = None
        state["tokens"] = []
        state.setdefault("origin", 0)
        seq = [v.ANTICIPATE if controls_left else v.AUTOREGRESS]
        for kind, triple in history:
            seq.extend(self.tokens_of(triple, control=(kind == "c")))
        self._feed(state, seq)

    def generate(self, plan, progress, partial, cancelled):
        v = self.v
        bpm = float(plan.get("bpm", 120) or 120)
        seed = int(plan.get("seed", 1) or 1)
        rng = random.Random(seed)
        res = v.TIME_RESOLUTION
        delta = DELTA_SECONDS * res
        roles = [p.get("role") for p in plan.get("parts", []) if isinstance(p, dict) and p.get("role") in ORDER]
        roles.sort(key=ORDER.index)

        # The music already there: before the range (prompt) and, per role, inside it (controls for the others).
        context = [c for c in plan.get("context", []) if isinstance(c, dict)]
        written = {}
        parts_out = []
        for done_parts, role in enumerate(roles):
            if cancelled():
                break
            c = Constraints(plan, role)
            program = PROGRAM[role]
            lead_in = 8.0 * c.beats_per_bar  # at most 8 bars of what came before
            prompt, controls = [], []
            for n in context:
                start = float(n.get("start", 0))
                triple = (beats_to_ticks(start + lead_in, bpm, res), max(1, beats_to_ticks(float(n.get("length", 0.25)), bpm, res)),
                          PROGRAM.get(n.get("role"), 0) * 128 + int(n.get("pitch", 60)))
                if -lead_in <= start < 0:
                    prompt.append(triple)
                elif start >= 0 and n.get("role") != role:
                    controls.append(triple)
            for other, notes in written.items():
                for n in notes:
                    controls.append((beats_to_ticks(n[1] + lead_in, bpm, res), max(1, beats_to_ticks(n[2], bpm, res)), PROGRAM[other] * 128 + n[0]))

            # Song time in ticks from the start of the prompt; the window's origin moves when it is full,
            # so times stay below the model's limit (100 s).
            lead_ticks = beats_to_ticks(lead_in, bpm, res)
            state = {"past": None, "tokens": [], "logits": None, "origin": 0}

            def rel(triple):
                return (triple[0] - state["origin"], triple[1], triple[2])

            history = interleave(prompt, [x for x in controls if x[0] - delta <= lead_ticks], delta)
            pending = sorted(x for x in controls if x[0] - delta > lead_ticks)
            self._restart(state, history, bool(pending))

            notes = []
            now = 0.0
            while not cancelled():
                starts = c.paced(c.allowed_starts(now, len(notes)), now, len(notes), 2.0)
                if not starts:
                    break
                # Controls that are now due go into the sequence first.
                first_tick = beats_to_ticks(starts[0] + lead_in, bpm, res)
                due = [x for x in pending if x[0] - delta <= first_tick]
                if due:
                    pending = pending[len(due):]
                    self._feed(state, [tok for x in due for tok in self.tokens_of(rel(x), control=True)])
                    history.extend(("c", x) for x in due)

                time_tokens = []
                for s in starts:
                    t_rel = beats_to_ticks(s + lead_in, bpm, res) - state["origin"]
                    if 0 <= t_rel < v.MAX_TIME:
                        time_tokens.append(v.TIME_OFFSET + t_rel)
                if not time_tokens:
                    break
                t_tok = self._choose(state, time_tokens, rng)
                self._feed(state, [t_tok])
                abs_tick = t_tok - v.TIME_OFFSET + state["origin"]
                start = round((ticks_to_beats(abs_tick, bpm, res) - lead_in) / c.grid) * c.grid

                lengths = c.allowed_lengths(start)
                d_tokens = sorted({v.DUR_OFFSET + max(1, min(v.MAX_DUR - 1, beats_to_ticks(L, bpm, res))) for L in lengths})
                d_tok = self._choose(state, d_tokens, rng)
                self._feed(state, [d_tok])
                length = max(c.grid, round(ticks_to_beats(d_tok - v.DUR_OFFSET, bpm, res) / c.grid) * c.grid)

                pitches = c.allowed_pitches(start)
                n_tok = self._choose(state, [v.NOTE_OFFSET + program * 128 + p for p in pitches], rng)
                self._feed(state, [n_tok])
                pitch = (n_tok - v.NOTE_OFFSET) % 128
                notes.append([pitch, start, length, 96])
                history.append(("e", (abs_tick, d_tok - v.DUR_OFFSET, n_tok - v.NOTE_OFFSET)))
                now = start + c.grid
                progress((done_parts + min(1.0, now / c.end)) / max(1, len(roles)), role)

                # The window is full: keep the newer half, move the origin, build the cache again (only now).
                if len(state["tokens"]) >= v.CONTEXT_SIZE - 4:
                    history = history[len(history) // 2:]
                    state["origin"] = history[0][1][0] if history else 0
                    self._restart(state, [(k, rel(x)) for k, x in history], bool(pending))

            written[role] = notes
            part = {"role": role, "notes": notes}
            parts_out.append(part)
            partial(part)
        return {"parts": parts_out}
