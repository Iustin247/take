'use strict';
// TAKE web edition: the sound. Every instrument is synthesised with Web Audio, so nothing loads from the network.
// The same voices render live playback and the offline WAV bounce.

function makeNoise(ctx) {
  const b = ctx.createBuffer(1, ctx.sampleRate, ctx.sampleRate);
  const d = b.getChannelData(0);
  let s = 12345;
  for (let i = 0; i < d.length; i++) { s = (s * 1103515245 + 12345) & 0x7fffffff; d[i] = s / 0x3fffffff - 1; }
  return b;
}
function makeImpulse(ctx, seconds) {
  const len = Math.floor(ctx.sampleRate * seconds);
  const b = ctx.createBuffer(2, len, ctx.sampleRate);
  for (let c = 0; c < 2; c++) {
    const d = b.getChannelData(c);
    let s = 777 + c;
    for (let i = 0; i < len; i++) { s = (s * 1103515245 + 12345) & 0x7fffffff; d[i] = (s / 0x3fffffff - 1) * Math.pow(1 - i / len, 3); }
  }
  return b;
}
function makeCurve(amount) {
  const c = new Float32Array(1024);
  for (let i = 0; i < 1024; i++) { const x = i / 512 - 1; c[i] = Math.tanh(x * amount) / Math.tanh(amount); }
  return c;
}
const MASTER = 0.42;
const hz = p => 440 * Math.pow(2, (p - 69) / 12);

// The graph: one bus per instrument, a reverb send, a master with a gentle limiter.
function buildGraph(ctx) {
  const g = { ctx, noise: makeNoise(ctx), bus: {} };
  g.master = ctx.createGain(); g.master.gain.value = MASTER;
  const comp = ctx.createDynamicsCompressor();
  comp.threshold.value = -10; comp.ratio.value = 6; comp.attack.value = 0.003; comp.release.value = 0.15;
  g.master.connect(comp); comp.connect(ctx.destination);
  g.verb = ctx.createConvolver(); g.verb.buffer = makeImpulse(ctx, 2.4);
  const vret = ctx.createGain(); vret.gain.value = 0.32;
  g.verb.connect(vret); vret.connect(g.master);
  for (const r of ['drums', 'bass', 'keys', 'lead', 'vocals', 'play']) {
    const b = ctx.createGain(); b.connect(g.master); g.bus[r] = b;
  }
  const send = (r, amt) => { const s = ctx.createGain(); s.gain.value = amt; g.bus[r].connect(s); s.connect(g.verb); };
  send('keys', 0.5); send('lead', 0.45); send('play', 0.35); send('drums', 0.06);
  g.bus.drums.gain.value = 0.9; g.bus.bass.gain.value = 0.8; g.bus.keys.gain.value = 0.5; g.bus.lead.gain.value = 0.5;
  return g;
}

function env(param, t, peak, attack, decay, floor = 0.0001) {
  param.setValueAtTime(0.0001, t);
  param.exponentialRampToValueAtTime(peak, t + attack);
  param.exponentialRampToValueAtTime(floor, t + attack + decay);
}

const Voices = {
  drum(g, out, t, note) {
    const ctx = g.ctx, v = note.v / 127;
    if (note.p === 36) {
      const o = ctx.createOscillator(), a = ctx.createGain();
      o.frequency.setValueAtTime(160, t); o.frequency.exponentialRampToValueAtTime(42, t + 0.12);
      env(a.gain, t, v * 1.2, 0.002, 0.45);
      o.connect(a); a.connect(out); o.start(t); o.stop(t + 0.5);
      return;
    }
    if (note.p === 37) {
      const o = ctx.createOscillator(), a = ctx.createGain();
      o.type = 'triangle'; o.frequency.setValueAtTime(820, t);
      env(a.gain, t, v * 0.5, 0.001, 0.06); o.connect(a); a.connect(out); o.start(t); o.stop(t + 0.1);
      return;
    }
    const src = ctx.createBufferSource(); src.buffer = g.noise;
    const f = ctx.createBiquadFilter(), a = ctx.createGain();
    src.connect(f); f.connect(a); a.connect(out);
    if (note.p === 42 || note.p === 46) {
      f.type = 'highpass'; f.frequency.value = 7500;
      env(a.gain, t, v * 0.45, 0.001, note.p === 46 ? 0.32 : 0.045);
      src.start(t, Math.random() * 0.5); src.stop(t + 0.4);
    } else if (note.p === 49) {
      f.type = 'highpass'; f.frequency.value = 5000;
      env(a.gain, t, v * 0.35, 0.002, 1.4); src.start(t); src.stop(t + 1.5);
    } else if (note.p === 39) {           // clap: three quick bursts and a tail
      f.type = 'bandpass'; f.frequency.value = 1400; f.Q.value = 0.9;
      a.gain.setValueAtTime(0.0001, t);
      for (let k = 0; k < 3; k++) { a.gain.setValueAtTime(v * 0.9, t + k * 0.011); a.gain.exponentialRampToValueAtTime(0.05, t + k * 0.011 + 0.009); }
      a.gain.setValueAtTime(v * 0.8, t + 0.033); a.gain.exponentialRampToValueAtTime(0.0001, t + 0.25);
      src.start(t); src.stop(t + 0.3);
    } else {                               // snare
      f.type = 'bandpass'; f.frequency.value = 2200; f.Q.value = 0.6;
      env(a.gain, t, v * 0.8, 0.001, 0.18); src.start(t); src.stop(t + 0.25);
      const o = ctx.createOscillator(), b = ctx.createGain();
      o.frequency.setValueAtTime(220, t); o.frequency.exponentialRampToValueAtTime(160, t + 0.08);
      env(b.gain, t, v * 0.5, 0.001, 0.1); o.connect(b); b.connect(out); o.start(t); o.stop(t + 0.15);
    }
  },
  bass(g, out, t, note, len) {
    const ctx = g.ctx, v = note.v / 127;
    const o = ctx.createOscillator(), sh = ctx.createWaveShaper(), a = ctx.createGain(), lp = ctx.createBiquadFilter();
    const f = hz(note.p);
    if (note.g) { o.frequency.setValueAtTime(f / 2, t); o.frequency.exponentialRampToValueAtTime(f, t + 0.07); }
    else o.frequency.setValueAtTime(f, t);
    sh.curve = makeCurve(2.2); lp.type = 'lowpass'; lp.frequency.value = 900;
    const end = t + Math.max(0.12, len);
    a.gain.setValueAtTime(0.0001, t); a.gain.exponentialRampToValueAtTime(v, t + 0.004);
    a.gain.setValueAtTime(v, Math.max(t + 0.005, end - 0.06)); a.gain.exponentialRampToValueAtTime(0.0001, end);
    o.connect(sh); sh.connect(lp); lp.connect(a); a.connect(out);
    o.start(t); o.stop(end + 0.02);
  },
  keys(g, out, t, note, len) {          // a dark FM bell
    const ctx = g.ctx, v = note.v / 127 * 0.5;
    const c = ctx.createOscillator(), m = ctx.createOscillator(), mg = ctx.createGain(), a = ctx.createGain();
    const f = hz(note.p);
    c.frequency.value = f; m.frequency.value = f * 3.5;
    mg.gain.setValueAtTime(f * 2.2, t); mg.gain.exponentialRampToValueAtTime(f * 0.05, t + 1.2);
    m.connect(mg); mg.connect(c.frequency);
    const decay = Math.min(2.2, 0.6 + len);
    env(a.gain, t, v, 0.003, decay);
    c.connect(a); a.connect(out);
    c.start(t); m.start(t); c.stop(t + decay + 0.1); m.stop(t + decay + 0.1);
  },
  lead(g, out, t, note, len) {          // a breathy flute
    const ctx = g.ctx, v = note.v / 127 * 0.32;
    const f = hz(note.p);
    const o1 = ctx.createOscillator(), o2 = ctx.createOscillator(), lfo = ctx.createOscillator(), lg = ctx.createGain();
    const lp = ctx.createBiquadFilter(), a = ctx.createGain();
    o1.type = 'triangle'; o1.frequency.value = f; o2.frequency.value = f * 2;
    const o2g = ctx.createGain(); o2g.gain.value = 0.18;
    lfo.frequency.value = 5.2; lg.gain.setValueAtTime(0, t); lg.gain.linearRampToValueAtTime(f * 0.006, t + 0.35);
    lfo.connect(lg); lg.connect(o1.frequency); lg.connect(o2.frequency);
    lp.type = 'lowpass'; lp.frequency.value = 2600;
    const end = t + Math.max(0.1, len);
    a.gain.setValueAtTime(0.0001, t); a.gain.exponentialRampToValueAtTime(v, t + 0.07);
    a.gain.setValueAtTime(v * 0.85, Math.max(t + 0.08, end - 0.05)); a.gain.exponentialRampToValueAtTime(0.0001, end + 0.12);
    o1.connect(lp); o2.connect(o2g); o2g.connect(lp); lp.connect(a); a.connect(out);
    const br = ctx.createBufferSource(), bf = ctx.createBiquadFilter(), ba = ctx.createGain();
    br.buffer = g.noise; bf.type = 'bandpass'; bf.frequency.value = f * 2; bf.Q.value = 2;
    env(ba.gain, t, v * 0.5, 0.03, 0.25); br.connect(bf); bf.connect(ba); ba.connect(out);
    for (const o of [o1, o2, lfo]) { o.start(t); o.stop(end + 0.15); }
    br.start(t, Math.random() * 0.5); br.stop(t + 0.3);
  },
};
function voiceFor(role) { return role === 'drums' ? Voices.drum : Voices[role]; }

// ---- Live transport ------------------------------------------------------------------------------------------
const Engine = {
  ctx: null, g: null, playing: false, loop: true,
  source: 'comp',               // 0, 1 or 'comp'
  project: null,
  anchorTime: 0, anchorStep: 0, scheduledTo: 0, timer: null,
  vocalSrc: null, vocalBuffer: null,
  onStop: null,

  ensure() {
    if (!this.ctx) { this.ctx = new (window.AudioContext || window.webkitAudioContext)(); this.g = buildGraph(this.ctx); }
    if (this.ctx.state === 'suspended') this.ctx.resume();
    return this.ctx;
  },
  spb() { return 60 / this.project.brief.bpm / 4; },
  position() {
    if (!this.playing) return this.anchorStep;
    const s = this.anchorStep + (this.ctx.currentTime - this.anchorTime) / this.spb();
    const L = songSteps();
    return this.loop ? ((s % L) + L) % L : Math.min(s, L);
  },
  applyMix() {
    if (!this.g || !this.project) return;
    const m = this.project.mix;
    const anySolo = Object.values(m).some(x => x.solo);
    const base = { drums: 0.9, bass: 0.8, keys: 0.5, lead: 0.5, vocals: 1 };
    for (const r of Object.keys(base)) {
      const on = !m[r].mute && (!anySolo || m[r].solo);
      this.g.bus[r].gain.setTargetAtTime(on ? base[r] * m[r].vol / 0.8 : 0, this.ctx.currentTime, 0.015);
    }
  },
  play(from) {
    this.ensure();
    if (this.playing) this.stop(true);
    this.applyMix();
    const mg = this.g.master.gain, now = this.ctx.currentTime;
    mg.cancelScheduledValues(now); mg.setValueAtTime(0, now); mg.linearRampToValueAtTime(MASTER, now + 0.06);
    this.muteUntil = 0;
    this.anchorStep = from != null ? from : this.anchorStep;
    if (this.anchorStep >= songSteps()) this.anchorStep = 0;
    this.anchorTime = this.ctx.currentTime + 0.06;
    this.scheduledTo = this.anchorStep;
    this.playing = true;
    this.startVocal();
    this.timer = setInterval(() => this.tick(), 25);
    this.tick();
  },
  stop(keep) {
    if (!this.playing) return;
    const pos = this.position();
    this.playing = false;
    clearInterval(this.timer);
    this.anchorStep = keep ? pos : pos;
    if (this.vocalSrc) { try { this.vocalSrc.stop(); } catch (e) { } this.vocalSrc = null; }
    // let scheduled notes ring out briefly, then cut the buses' tails by muting the master quickly
    const m = this.g.master.gain, now = this.ctx.currentTime;
    m.cancelScheduledValues(now); m.setValueAtTime(m.value, now); m.linearRampToValueAtTime(0, now + 0.08); m.setValueAtTime(MASTER, now + 0.2);
    this.muteUntil = now + 0.2;
  },
  seek(step) {
    const was = this.playing;
    if (was) this.stop(true);
    this.anchorStep = Math.max(0, Math.min(songSteps() - 0.01, step));
    if (was) this.play();
  },
  setSource(src) {
    // A/B: the next notes come from the other take at the same position; nothing restarts.
    this.source = src;
    if (this.playing) {
      const pos = this.position();
      this.anchorStep = pos; this.anchorTime = this.ctx.currentTime; this.scheduledTo = pos + 0.05 / this.spb();
    }
  },
  tick() {
    const ahead = 0.12;
    const spb = this.spb();
    const L = songSteps();
    const nowStep = this.anchorStep + (this.ctx.currentTime - this.anchorTime) / spb;
    const until = nowStep + ahead / spb;
    if (!this.loop && this.scheduledTo >= L) { if (nowStep >= L + 8) { this.stop(); this.anchorStep = 0; if (this.onStop) this.onStop(); } return; }
    if (this.ctx.currentTime < (this.muteUntil || 0)) { this.scheduledTo = Math.max(this.scheduledTo, until); return; }
    const arr = arrangement(this.project, this.source);
    let from = this.scheduledTo;
    while (from < until) {
      const lap = Math.floor(from / L);
      const a = from - lap * L;
      const b = Math.min(L, a + (until - from));
      for (const role of ROLES) {
        const voice = voiceFor(role);
        for (const { n } of arr[role]) {
          if (n.t >= a && n.t < b) {
            const when = this.anchorTime + (lap * L + n.t - this.anchorStep) * spb;
            if (when >= this.ctx.currentTime - 0.01) voice(this.g, this.g.bus[role], Math.max(when, this.ctx.currentTime), n, n.d * spb);
          }
        }
      }
      if (this.loop && b >= L && lap * L + L <= until) this.loopVocal(this.anchorTime + (lap * L + L - this.anchorStep) * spb);
      from = lap * L + b;
      if (!this.loop && b >= L) break;
    }
    this.scheduledTo = until;
  },
  startVocal() {
    if (!this.vocalBuffer) return;
    const off = this.anchorStep * this.spb();
    if (off >= this.vocalBuffer.duration) return;
    const s = this.ctx.createBufferSource(); s.buffer = this.vocalBuffer; s.connect(this.g.bus.vocals);
    s.start(this.anchorTime, off); this.vocalSrc = s;
  },
  loopVocal(when) {
    if (!this.vocalBuffer) return;
    const s = this.ctx.createBufferSource(); s.buffer = this.vocalBuffer; s.connect(this.g.bus.vocals);
    s.start(when); this.vocalSrc = s;
  },
  audition(role, p, v = 100, len = 0.4) {
    this.ensure();
    voiceFor(role)(this.g, role === 'lead' || role === 'keys' ? this.g.bus.play : this.g.bus[role], this.ctx.currentTime + 0.005, { p, v, d: 4 }, len);
  },
};

// ---- Offline bounce to WAV ----------------------------------------------------------------------------------
async function renderWav(project, source) {
  const sr = 44100;
  const spb = 60 / project.brief.bpm / 4;
  const seconds = songSteps() * spb + 2.5;
  const ctx = new OfflineAudioContext(2, Math.ceil(seconds * sr), sr);
  const g = buildGraph(ctx);
  const m = project.mix, anySolo = Object.values(m).some(x => x.solo);
  const base = { drums: 0.9, bass: 0.8, keys: 0.5, lead: 0.5, vocals: 1 };
  for (const r of Object.keys(base)) g.bus[r].gain.value = (!m[r].mute && (!anySolo || m[r].solo)) ? base[r] * m[r].vol / 0.8 : 0;
  const arr = arrangement(project, source);
  for (const role of ROLES) for (const { n } of arr[role]) voiceFor(role)(g, g.bus[role], 0.05 + n.t * spb, n, n.d * spb);
  if (Engine.vocalBuffer) { const s = ctx.createBufferSource(); s.buffer = Engine.vocalBuffer; s.connect(g.bus.vocals); s.start(0.05); }
  const buf = await ctx.startRendering();
  return encodeWav(buf);
}

function encodeWav(buf) {
  const ch = buf.numberOfChannels, len = buf.length, sr = buf.sampleRate;
  const data = new DataView(new ArrayBuffer(44 + len * ch * 2));
  const w = (o, s) => { for (let i = 0; i < s.length; i++) data.setUint8(o + i, s.charCodeAt(i)); };
  w(0, 'RIFF'); data.setUint32(4, 36 + len * ch * 2, true); w(8, 'WAVE'); w(12, 'fmt ');
  data.setUint32(16, 16, true); data.setUint16(20, 1, true); data.setUint16(22, ch, true); data.setUint32(24, sr, true);
  data.setUint32(28, sr * ch * 2, true); data.setUint16(32, ch * 2, true); data.setUint16(34, 16, true);
  w(36, 'data'); data.setUint32(40, len * ch * 2, true);
  const chans = [...Array(ch)].map((_, c) => buf.getChannelData(c));
  let o = 44;
  for (let i = 0; i < len; i++) for (let c = 0; c < ch; c++) { const s = Math.max(-1, Math.min(1, chans[c][i])); data.setInt16(o, s < 0 ? s * 0x8000 : s * 0x7fff, true); o += 2; }
  return new Blob([data], { type: 'audio/wav' });
}

// ---- Standard MIDI file (type 1, 96 ticks a beat: one 16th = 24 ticks) ----------------------------------------
function exportMidi(project, source) {
  const arr = arrangement(project, source);
  const vlq = x => { const b = [x & 0x7f]; while ((x >>= 7)) b.unshift((x & 0x7f) | 0x80); return b; };
  const str = s => [...s].map(c => c.charCodeAt(0) & 0x7f);
  const chunk = (id, bytes) => [...str(id), (bytes.length >>> 24) & 255, (bytes.length >>> 16) & 255, (bytes.length >>> 8) & 255, bytes.length & 255, ...bytes];
  const tracks = [];
  const us = Math.round(60000000 / project.brief.bpm);
  tracks.push(chunk('MTrk', [0, 0xff, 0x51, 3, (us >> 16) & 255, (us >> 8) & 255, us & 255, 0, 0xff, 0x58, 4, 4, 2, 24, 8,
    ...vlq(0), 0xff, 0x03, ...vlq(project.name.length), ...str(project.name), 0, 0xff, 0x2f, 0]));
  const programs = { bass: 38, keys: 14, lead: 73 };
  ROLES.forEach((role, i) => {
    const chn = role === 'drums' ? 9 : i;
    const ev = [];
    for (const { n } of arr[role]) {
      const on = Math.round(n.t * 24), off = Math.max(on + 1, Math.round((n.t + n.d) * 24));
      ev.push([on, 1, [0x90 | chn, n.p, n.v]]); ev.push([off, 0, [0x80 | chn, n.p, 0]]);
    }
    ev.sort((a, b) => a[0] - b[0] || a[1] - b[1]);
    const name = ROLE_NAME[role];
    const bytes = [0, 0xff, 0x03, ...vlq(name.length), ...str(name)];
    if (programs[role] != null) bytes.push(0, 0xc0 | chn, programs[role]);
    let last = 0;
    for (const [t, , e] of ev) { bytes.push(...vlq(t - last), ...e); last = t; }
    bytes.push(0, 0xff, 0x2f, 0);
    tracks.push(chunk('MTrk', bytes));
  });
  const head = chunk('MThd', [0, 1, 0, tracks.length, 0, 96]);
  return new Blob([new Uint8Array([...head, ...tracks.flat()])], { type: 'audio/midi' });
}
