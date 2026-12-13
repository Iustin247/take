'use strict';
// TAKE web edition: reading a brief and writing two takes as plain note data.
// Rule-based (not AI): seeded, so the same brief and seed always give the same takes.

const ROLES = ['drums', 'bass', 'keys', 'lead'];
const ROLE_NAME = { drums: 'Drums', bass: 'Bass', keys: 'Keys', lead: 'Melody', vocals: 'Vocals' };
const NOTE_NAMES = ['C', 'C#', 'D', 'D#', 'E', 'F', 'F#', 'G', 'G#', 'A', 'A#', 'B'];
const DRUM_ROWS = [
  { p: 49, name: 'Crash' }, { p: 46, name: 'Open hat' }, { p: 42, name: 'Hat' }, { p: 37, name: 'Rim' },
  { p: 39, name: 'Clap' }, { p: 38, name: 'Snare' }, { p: 36, name: 'Kick' },
];
const RANGE = { bass: [24, 55], keys: [52, 88], lead: [57, 93] };
const STEPS_PER_BAR = 16;
const BARS_PER_SECTION = 4;
const SECTIONS = 4;

function rng(seed) {
  let s = (seed >>> 0) || 1;
  return () => { s ^= s << 13; s >>>= 0; s ^= s >> 17; s ^= s << 5; s >>>= 0; return s / 4294967296; };
}
function hash(str) {
  let h = 2166136261;
  for (const c of String(str)) { h ^= c.charCodeAt(0); h = Math.imul(h, 16777619); }
  return h >>> 0;
}

const GENRES = {
  'Dark trap': { bpm: 140, minor: true, root: 6, drums: 'trap', sounds: { drums: 'Trap kit', bass: 'Heavy 808', keys: 'Dark bell', lead: 'Air flute' } },
  'Lo-fi': { bpm: 82, minor: false, root: 5, drums: 'boom', sounds: { drums: 'Dusty kit', bass: 'Round bass', keys: 'Felt bell', lead: 'Soft flute' } },
  'House': { bpm: 124, minor: true, root: 9, drums: 'four', sounds: { drums: 'Club kit', bass: 'Pluck bass', keys: 'Glass bell', lead: 'Bright flute' } },
  'Afrobeats': { bpm: 104, minor: false, root: 7, drums: 'afro', sounds: { drums: 'Afro kit', bass: 'Warm 808', keys: 'Kalimba bell', lead: 'Reed flute' } },
};

const PRESETS = [
  { name: 'Dark trap in F# minor', brief: { concept: 'Late-night city, cold streetlights', genre: 'Dark trap', mood: 'Dark', bpm: 140, root: 6, minor: true, energy: 0.6, notes: 'Heavy 808, dark bells, a flute that floats over it' } },
  { name: 'Lo-fi study loop', brief: { concept: 'Rain on the window, homework', genre: 'Lo-fi', mood: 'Warm', bpm: 82, root: 5, minor: false, energy: 0.3, notes: 'Sparse and soft' } },
  { name: 'Peak-time house', brief: { concept: 'The drop at 2 am', genre: 'House', mood: 'Euphoric', bpm: 124, root: 9, minor: true, energy: 0.85, notes: 'Busy hats, driving bass' } },
  { name: 'Sunny afrobeats', brief: { concept: 'Beach in the afternoon', genre: 'Afrobeats', mood: 'Bright', bpm: 104, root: 7, minor: false, energy: 0.55, notes: 'Bouncy, happy' } },
];

// The brief, read into musical decisions. Every decision says which words caused it.
function interpret(brief) {
  const g = GENRES[brief.genre] || GENRES['Dark trap'];
  const text = `${brief.concept || ''} ${brief.mood || ''} ${brief.notes || ''}`.toLowerCase();
  const read = [];
  const has = (...w) => w.find(x => text.includes(x));
  let minor = brief.minor;
  let energy = Number(brief.energy);
  let w;
  if ((w = has('dark', 'sad', 'cold', 'night', 'moody')) && !minor) { minor = true; read.push(`“${w}”: minor key`); }
  if ((w = has('bright', 'happy', 'sunny', 'joy')) && minor) { minor = false; read.push(`“${w}”: major key`); }
  if ((w = has('sparse', 'minimal', 'soft', 'space', 'calm'))) { energy = Math.max(0, energy - 0.15); read.push(`“${w}”: fewer notes`); }
  if ((w = has('busy', 'aggressive', 'hard', 'driving', 'drop'))) { energy = Math.min(1, energy + 0.15); read.push(`“${w}”: more notes`); }
  const noDrums = !!has('no drums', 'without drums');
  if (noDrums) read.push('“no drums”: drums left out');
  const progs = minor ? [[0, 5, 2, 6], [0, 3, 5, 4], [0, 5, 3, 4], [0, 6, 5, 6]] : [[0, 4, 5, 3], [0, 5, 3, 4], [3, 4, 0, 5], [0, 3, 4, 3]];
  const pick = progs[hash(`${brief.concept}|${brief.genre}|${brief.mood}`) % progs.length];
  const scale = minor ? [0, 2, 3, 5, 7, 8, 10] : [0, 2, 4, 5, 7, 9, 11];
  const chords = pick.map(d => chordName(brief.root, scale, d, minor));
  read.unshift(`${brief.bpm} BPM, ${NOTE_NAMES[brief.root]} ${minor ? 'minor' : 'major'}, chords ${chords.join(' – ')}`);
  read.push(`${brief.genre}: ${g.drums === 'trap' ? 'half-time drums, claps on 3' : g.drums === 'four' ? 'kick on every beat' : g.drums === 'boom' ? 'boom-bap drums, swung' : 'syncopated rims and shakers'}`);
  return { bpm: brief.bpm, root: brief.root, minor, energy, noDrums, progression: pick, scale, chords, read, genre: g };
}

function chordName(root, scale, d, minor) {
  const a = scale[d % 7], b = scale[(d + 2) % 7] + ((d + 2) >= 7 ? 12 : 0);
  const third = (b - a + 12) % 12;
  return NOTE_NAMES[(root + a) % 12] + (third === 3 ? 'm' : '');
}

// The chord tones of bar `bar`, as pitch classes relative to C.
function chordTones(plan, bar) {
  const d = plan.progression[bar % plan.progression.length];
  return [0, 2, 4].map(k => (plan.root + plan.scale[(d + k) % 7]) % 12);
}
function scaleNotes(plan, lo, hi) {
  const out = [];
  for (let p = lo; p <= hi; p++) if (plan.scale.includes(((p - plan.root) % 12 + 12) % 12)) out.push(p);
  return out;
}
function nearest(pc, around) {
  let best = around, bd = 99;
  for (let p = around - 7; p <= around + 7; p++) if (((p % 12) + 12) % 12 === pc && Math.abs(p - around) < bd) { bd = Math.abs(p - around); best = p; }
  return best;
}

// Two characters. Same key and chords, so any section of one fits next to any section of the other.
const CHARACTERS = [
  { name: 'Take 01', words: 'Spacious, melodic, atmospheric', structure: ['Intro', 'Hook', 'Verse', 'Hook'], levels: [0, 2, 1, 3], busy: 0 },
  { name: 'Take 02', words: 'Aggressive, rhythmic, percussive', structure: ['Hook', 'Verse', 'Break', 'Hook'], levels: [3, 1, 2, 3], busy: 1 },
];

function generate(brief, seed) {
  const plan = interpret(brief);
  const takes = CHARACTERS.map((c, i) => writeTake(plan, c, rng(seed * 7919 + i * 104729 + hash(brief.concept))));
  return { plan, takes };
}

function writeTake(plan, ch, r) {
  const parts = { drums: [], bass: [], keys: [], lead: [] };
  const motif = makeMotif(plan, ch, r);
  for (let s = 0; s < SECTIONS; s++) {
    const level = ch.levels[s];
    for (let b = 0; b < BARS_PER_SECTION; b++) {
      const bar = s * BARS_PER_SECTION + b;
      const t0 = bar * STEPS_PER_BAR;
      if (!plan.noDrums) drumsBar(parts.drums, plan, ch, level, b, t0, r);
      bassBar(parts.bass, plan, ch, level, bar, t0, r);
      keysBar(parts.keys, plan, ch, level, bar, t0, r);
      leadBar(parts.lead, plan, ch, level, bar, b, t0, motif, r);
    }
  }
  for (const k of ROLES) parts[k].sort((a, b) => a.t - b.t);
  return { name: ch.name, words: ch.words, structure: ch.structure.slice(), parts };
}

function n(arr, p, t, d, v, extra) { arr.push(Object.assign({ p, t: Math.round(t * 1000) / 1000, d, v: Math.max(1, Math.min(127, Math.round(v))) }, extra || {})); }

function drumsBar(out, plan, ch, level, b, t0, r) {
  const e = plan.energy;
  const style = plan.genre.drums;
  if (level === 0) { if (b === 3) n(out, 49, t0 + 12, 4, 60); return; }
  if (b === 0 && level >= 2) n(out, 49, t0, 8, 96);
  const busy = ch.busy;
  if (style === 'four') {
    for (let q = 0; q < 16; q += 4) n(out, 36, t0 + q, 2, 118);
    n(out, 39, t0 + 4, 2, 100); n(out, 39, t0 + 12, 2, 104);
    for (let q = 2; q < 16; q += 4) n(out, 46, t0 + q, 2, 80);
    if (busy || level >= 3) for (let q = 0; q < 16; q++) if (q % 2) n(out, 42, t0 + q, 1, 50 + r() * 25);
    return;
  }
  if (style === 'boom') {
    n(out, 36, t0, 2, 110); n(out, 36, t0 + (busy ? 7 : 10), 2, 95);
    if (busy && r() < 0.5) n(out, 36, t0 + 10, 2, 90);
    n(out, 38, t0 + 4, 2, 105); n(out, 38, t0 + 12, 2, 108);
    for (let q = 0; q < 16; q += 2) n(out, 42, t0 + q + (q % 4 ? 0.33 : 0), 1, 60 + (q % 4 ? 0 : 20));
    return;
  }
  if (style === 'afro') {
    n(out, 36, t0, 2, 110); n(out, 36, t0 + 7, 2, 90); n(out, 36, t0 + 10, 2, 100);
    for (const q of busy ? [3, 6, 11, 14] : [3, 11]) n(out, 37, t0 + q, 1, 90);
    n(out, 39, t0 + 8, 2, 96);
    for (let q = 0; q < 16; q += busy ? 1 : 2) n(out, 42, t0 + q, 1, 45 + (q % 4 === 2 ? 30 : 0));
    return;
  }
  // trap, half time
  const kicks = busy ? [[0, 3, 6, 10, 11], [0, 6, 7, 10, 14], [0, 3, 10, 13]][Math.floor(r() * 3)] : (r() < 0.5 ? [0, 10] : [0, 7, 10]);
  for (const q of kicks) n(out, 36, t0 + q, 2, q === 0 ? 120 : 100);
  n(out, 39, t0 + 8, 2, 112);
  if (busy && (b % 2 === 1)) n(out, 38, t0 + 15, 1, 70);
  if (level >= 1) {
    const step = busy ? 1 : 2;
    for (let q = 0; q < 16; q += step) {
      const roll = busy && level >= 2 && (q === 12 || q === 4 && b % 2) ;
      if (roll) { for (let k = 0; k < 3; k++) n(out, 42, t0 + q + k / 3, 0.33, 60 + k * 15); }
      else n(out, 42, t0 + q, 1, (q % 4 === 0 ? 92 : 64) + r() * 12);
    }
    if (!busy && b % 2 === 1 && level >= 2) for (let k = 0; k < 4; k++) n(out, 42, t0 + 14 + k * 0.5, 0.5, 55 + k * 12);
    if (busy) n(out, 46, t0 + 6, 2, 70);
    if (busy && level >= 3) { n(out, 37, t0 + 3, 1, 80); n(out, 37, t0 + 11, 1, 74); }
  }
}

function bassBar(out, plan, ch, level, bar, t0, r) {
  const root = nearest(chordTones(plan, bar)[0], 37);
  if (level === 0) { if (bar % 2 === 0) n(out, root, t0, 28, 70); return; }
  if (!ch.busy) {
    n(out, root, t0, 10, 112);
    if (r() < 0.6 + plan.energy * 0.3) n(out, root, t0 + 10, 6, 100);
    return;
  }
  const hits = [[0, 3], [3, 3], [6, 2], [10, 1], [11, 3], [14, 2]];
  let k = 0;
  for (const [q, d] of hits) {
    if (q && r() > 0.45 + plan.energy * 0.4) continue;
    const up = k++ > 0 && r() < 0.3 ? 12 : 0;
    n(out, root + up, t0 + q, d, q === 0 ? 120 : 100, up ? { g: 1 } : undefined);
  }
}

function keysBar(out, plan, ch, level, bar, t0, r) {
  const tones = chordTones(plan, bar);
  const centre = ch.busy ? 64 : 74;
  const voiced = tones.map(pc => nearest(pc, centre)).sort((a, b) => a - b);
  if (!ch.busy) {
    const pat = level === 0 ? [[0, 8], [8, 8]] : [[0, 3], [3, 3], [6, 4], [10, 6]];
    pat.forEach(([q, d], i) => n(out, voiced[i % 3] + (i === 3 ? 12 : 0), t0 + q, d, 70 + r() * 20));
    return;
  }
  if (level === 1 && bar % 2) return;
  for (const q of [0, 3, 6, 12]) {
    if (q === 12 && r() < 0.4) continue;
    for (const p of voiced) n(out, p, t0 + q, 2, 84 + r() * 16);
  }
}

function makeMotif(plan, ch, r) {
  // A two-bar rhythm and a contour over scale steps; bars reuse it with changes.
  const rhythm = ch.busy
    ? [[0, 2], [3, 1], [4, 2], [6, 2], [10, 1], [11, 3], [16, 2], [19, 1], [20, 2], [22, 2], [26, 4]]
    : [[0, 6], [6, 2], [8, 8], [20, 4], [24, 8]];
  const contour = rhythm.map(() => Math.floor(r() * 5) - 2);
  return { rhythm, contour, start: ch.busy ? 78 : 73 };
}

function leadBar(out, plan, ch, level, bar, b, t0, motif, r) {
  if (ch.busy && level === 1) return;               // take 02 leaves the verse to the drums
  if (!ch.busy && level === 0 && b < 2) return;     // take 01 lets the intro breathe first
  if (b % 2 === 1) return;                          // motifs span two bars
  const pool = scaleNotes(plan, RANGE.lead[0] + 6, RANGE.lead[1] - 6);
  const tones = chordTones(plan, bar);
  let idx = pool.indexOf(nearest(tones[ch.busy ? 2 : 0], motif.start));
  if (idx < 0) idx = Math.floor(pool.length / 2);
  const answer = b === 2;                           // the second phrase answers the first
  motif.rhythm.forEach(([q, d], i) => {
    if (!ch.busy && answer && i === 1) return;
    idx = Math.max(0, Math.min(pool.length - 1, idx + motif.contour[i] * (answer ? -1 : 1)));
    let p = pool[idx];
    if (q % 8 === 0) {                              // strong beats land on chord tones
      const bt = chordTones(plan, bar + Math.floor(q / 16));
      p = nearest(bt[Math.floor(r() * 3)], p);
    }
    n(out, p, t0 + q, d, (ch.busy ? 96 : 80) + r() * 18);
  });
}

// What plays: a take on its own, or the comp (per instrument, per section).
function arrangement(project, source) {
  const out = {};
  for (const role of ROLES) {
    out[role] = [];
    for (let s = 0; s < SECTIONS; s++) {
      const ti = source === 'comp' ? project.comp[role][s] : source;
      const lo = s * BARS_PER_SECTION * STEPS_PER_BAR, hi = lo + BARS_PER_SECTION * STEPS_PER_BAR;
      for (const note of project.takes[ti].parts[role]) if (note.t >= lo && note.t < hi) out[role].push({ n: note, take: ti });
    }
  }
  return out;
}

function songSteps() { return SECTIONS * BARS_PER_SECTION * STEPS_PER_BAR; }
function sectionOf(step) { return Math.max(0, Math.min(SECTIONS - 1, Math.floor(step / (BARS_PER_SECTION * STEPS_PER_BAR)))); }

function newProject(brief, seed) {
  const { plan, takes } = generate(brief, seed);
  const comp = {};
  for (const r of ROLES) comp[r] = [0, 0, 0, 0];
  return {
    id: 'p' + Date.now().toString(36) + Math.floor(Math.random() * 1e4).toString(36),
    name: brief.concept && brief.title ? brief.title : (brief.title || brief.concept || 'Untitled'),
    created: new Date().toISOString(), brief, seed, read: plan.read, chords: plan.chords,
    minor: plan.minor, takes, comp, kept: null,
    mix: Object.fromEntries([...ROLES, 'vocals'].map(r => [r, { mute: false, solo: false, vol: 0.8 }])),
    sounds: plan.genre.sounds,
  };
}

function demoProject() {
  const p = newProject({ title: 'Dark Trap in F# Minor', concept: 'Late-night city, cold streetlights', genre: 'Dark trap', mood: 'Dark', bpm: 140, root: 6, minor: true, energy: 0.6, notes: 'Punchy trap kit, heavy 808, dark bells, an atmospheric flute' }, 7);
  p.id = 'demo';
  p.name = 'Dark Trap in F# Minor';
  return p;
}

function stats(take) {
  const s = {};
  for (const r of ROLES) s[r] = take.parts[r].length;
  const lead = take.parts.lead.map(x => x.p);
  s.range = lead.length ? `${noteName(Math.min(...lead))}–${noteName(Math.max(...lead))}` : '–';
  s.total = ROLES.reduce((a, r) => a + s[r], 0);
  return s;
}
function noteName(p) { return NOTE_NAMES[p % 12] + (Math.floor(p / 12) - 1); }
