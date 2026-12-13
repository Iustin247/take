'use strict';
// TAKE web edition: the interface. Home, brief, and a project with Compare, Take folder and Studio.

const S = {
  view: 'home', projects: [], p: null, tab: 'compare', compRole: 'all', track: 'lead',
  sel: null, undo: [], redo: [], oct: 0, capture: false, held: {}, midi: null, form: null,
};
const app = document.getElementById('app');
const COL = { drums: '#c6a9c9', bass: '#d8be7c', keys: '#a9cdae', lead: '#98bcd0', vocals: '#e6a7a0' };
const TCOL = ['#a9cdae', '#c6a9c9'];
const L = () => songSteps();
const SEC = BARS_PER_SECTION * STEPS_PER_BAR;
const esc = s => String(s).replace(/[&<>"]/g, c => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;' }[c]));

// ---- storage -------------------------------------------------------------------------------------------------
function load() {
  try { S.projects = JSON.parse(localStorage.getItem('take.projects') || '[]'); } catch (e) { S.projects = []; }
  // the demo always opens fresh, as written, so every visitor hears the same two takes
  S.projects = [demoProject(), ...S.projects.filter(p => p.id !== 'demo')];
}
function save() {
  try { localStorage.setItem('take.projects', JSON.stringify(S.projects)); } catch (e) { toast('Could not save in this browser.'); }
}
function toast(msg) {
  document.querySelectorAll('.toast').forEach(t => t.remove());
  const t = document.createElement('div'); t.className = 'toast'; t.textContent = msg; document.body.appendChild(t);
  setTimeout(() => t.remove(), 2600);
}

// ---- undo ----------------------------------------------------------------------------------------------------
function snap() { return JSON.stringify({ takes: S.p.takes, comp: S.p.comp, kept: S.p.kept }); }
function pushUndo() { S.undo.push(snap()); if (S.undo.length > 100) S.undo.shift(); S.redo = []; }
function restore(json) { const o = JSON.parse(json); S.p.takes = o.takes; S.p.comp = o.comp; S.p.kept = o.kept; S.sel = null; save(); render(); }
function undo() { if (!S.undo.length) return toast('Nothing to undo.'); S.redo.push(snap()); restore(S.undo.pop()); toast('Undone.'); }
function redo() { if (!S.redo.length) return; S.undo.push(snap()); restore(S.redo.pop()); }

// ---- canvas helpers ------------------------------------------------------------------------------------------
function fit(c) {
  const r = c.getBoundingClientRect(), d = window.devicePixelRatio || 1;
  c.width = Math.max(1, Math.round(r.width * d)); c.height = Math.max(1, Math.round(r.height * d));
  const g = c.getContext('2d'); g.setTransform(d, 0, 0, d, 0, 0);
  return { g, w: r.width, h: r.height };
}
function rowOf(role, p) {
  if (role === 'drums') { const i = DRUM_ROWS.findIndex(r => r.p === p); return { i: i < 0 ? DRUM_ROWS.length - 1 : i, n: DRUM_ROWS.length }; }
  const [lo, hi] = RANGE[role];
  return { i: hi - Math.max(lo, Math.min(hi, p)), n: hi - lo + 1 };
}
// Notes of one role inside a box. alpha lets a turned-down take look turned down.
function drawNotes(g, notes, role, x, y, w, h, from, to, color, alpha = 1) {
  g.globalAlpha = alpha; g.fillStyle = color;
  const sx = w / (to - from);
  for (const n of notes) {
    if (n.t + n.d < from || n.t >= to) continue;
    const { i, n: rows } = rowOf(role, n.p);
    const rh = h / rows;
    const nh = Math.max(2, Math.min(rh * (role === 'drums' ? 0.7 : 1.6), 7));
    g.fillRect(x + (n.t - from) * sx, y + i * rh + (rh - nh) / 2, Math.max(2, n.d * sx - 1), nh);
  }
  g.globalAlpha = 1;
}
function sectionLines(g, x, y, w, h, color = '#3a3831') {
  g.fillStyle = color;
  for (let s = 1; s < SECTIONS; s++) g.fillRect(x + (s * w) / SECTIONS, y, 1, h);
}

// ---- views ---------------------------------------------------------------------------------------------------
function render() {
  if (S.view === 'home') renderHome();
  else if (S.view === 'brief') renderBrief();
  else renderProject();
}

function renderHome() {
  app.innerHTML = `
  <div class="home">
    <section class="hero">
      <div class="word">TAKE</div>
      <h1>Every idea deserves another take.</h1>
      <p>Describe a song. TAKE writes it twice, differently. Play both, keep one, or keep the best bars of each, then edit every note.</p>
      <div class="row"><button id="new">New project</button><button class="ghost" id="demo">Open the demo</button></div>
      <canvas id="herocv"></canvas>
    </section>
    <section class="list">
      <h2>Your projects</h2>
      ${S.projects.map(p => `
        <div class="proj" data-open="${p.id}">
          <div><div class="pname">${esc(p.name)}</div>
          <div class="pmeta">${esc(p.brief.genre)} · ${p.brief.bpm} BPM · ${NOTE_NAMES[p.brief.root]} ${p.minor ? 'minor' : 'major'} · ${p.kept != null ? 'kept ' + p.takes[p.kept].name : 'two takes, none kept yet'}</div></div>
          <canvas data-mini="${p.id}"></canvas>
          ${p.id === 'demo' ? '<span></span>' : `<button class="del" data-del="${p.id}" aria-label="Delete ${esc(p.name)}">Delete</button>`}
        </div>`).join('')}
    </section>
  </div>`;
  const hero = document.getElementById('herocv');
  const d = S.projects[0];
  if (hero && d) {
    const { g, w, h } = fit(hero);
    const half = h / 2 - 8;
    ['lead', 'keys'].forEach((r, k) => {});
    drawNotes(g, d.takes[0].parts.lead, 'lead', 0, 0, w, half, 0, L() / 2, '#2b1709', 0.9);
    drawNotes(g, d.takes[1].parts.lead, 'lead', 0, half + 16, w, half, 0, L() / 2, '#2b1709', 0.3);
  }
  document.querySelectorAll('[data-mini]').forEach(c => {
    const p = S.projects.find(x => x.id === c.dataset.mini);
    const { g, w, h } = fit(c);
    const arr = arrangement(p, 'comp');
    ROLES.forEach((r, i) => drawNotes(g, arr[r].map(x => x.n), r, 0, (i * h) / 4, w, h / 4, 0, L(), COL[r]));
  });
  document.getElementById('new').onclick = () => { S.form = null; S.view = 'brief'; render(); };
  document.getElementById('demo').onclick = () => open('demo');
  app.querySelectorAll('[data-open]').forEach(el => el.onclick = e => { if (e.target.dataset.del) return; open(el.dataset.open); });
  app.querySelectorAll('[data-del]').forEach(b => b.onclick = () => {
    const p = S.projects.find(x => x.id === b.dataset.del);
    if (!confirm(`Delete “${p.name}”? This can't be undone.`)) return;
    S.projects = S.projects.filter(x => x.id !== p.id); save(); render();
  });
}

function open(id) {
  Engine.stop();
  S.p = S.projects.find(p => p.id === id);
  S.view = 'project'; S.tab = S.p.kept != null ? 'studio' : 'compare'; S.undo = []; S.redo = []; S.sel = null;
  Engine.project = S.p; Engine.anchorStep = 0; Engine.source = S.p.kept != null ? 'comp' : 0; Engine.vocalBuffer = null;
  render();
}

// ---- brief ---------------------------------------------------------------------------------------------------
function defaultForm() {
  return { title: '', concept: '', genre: 'Dark trap', mood: 'Dark', bpm: 140, root: 6, minor: true, energy: 0.6, notes: '', instruments: [...ROLES] };
}
function renderBrief() {
  const f = S.form || (S.form = defaultForm());
  app.innerHTML = `
  <div class="brief">
    <div class="form">
      <button class="back" id="back">← Projects</button>
      <h1>Describe the song you hear in your head.</h1>
      <div class="presets">${PRESETS.map((p, i) => `<button data-preset="${i}">${esc(p.name)}</button>`).join('')}</div>
      <div class="grid2">
        <div><label for="f-title">Song name</label><input id="f-title" value="${esc(f.title)}" placeholder="Untitled"></div>
        <div><label for="f-genre">Genre</label><select id="f-genre">${Object.keys(GENRES).map(g => `<option ${g === f.genre ? 'selected' : ''}>${g}</option>`).join('')}</select></div>
      </div>
      <div class="field"><label for="f-concept">What is it about?</label><input id="f-concept" value="${esc(f.concept)}" placeholder="Late-night city, cold streetlights"></div>
      <div class="grid3">
        <div><label for="f-mood">Mood</label><input id="f-mood" value="${esc(f.mood)}" placeholder="Dark"></div>
        <div><label for="f-bpm">Tempo (BPM)</label><input id="f-bpm" type="number" min="60" max="180" value="${f.bpm}"></div>
        <div><label for="f-key">Key</label><select id="f-key">${NOTE_NAMES.map((n, i) => [0, 1].map(m => `<option value="${i}:${m}" ${i === f.root && (m === 1) === f.minor ? 'selected' : ''}>${n} ${m ? 'minor' : 'major'}</option>`).join('')).join('')}</select></div>
      </div>
      <div class="field"><label>Instruments</label><div class="chips">${ROLES.map(r => `<button style="--c:${COL[r]}" data-inst="${r}" aria-pressed="${f.instruments.includes(r)}">${ROLE_NAME[r]}</button>`).join('')}</div></div>
      <div class="field"><label for="f-energy">Energy: <span id="ev">${Math.round(f.energy * 100)}</span></label><input id="f-energy" type="range" min="0" max="1" step="0.05" value="${f.energy}"></div>
      <div class="field"><label for="f-notes">Anything else</label><textarea id="f-notes" placeholder="Heavy 808, a flute that floats over it">${esc(f.notes)}</textarea></div>
      <button class="go" id="write" style="font-size:18px;padding:14px 24px">Write two takes</button>
    </div>
    <aside class="side" id="side"></aside>
  </div>`;
  const side = () => {
    const plan = interpret(f);
    document.getElementById('side').innerHTML = `
      <div class="mono" style="font-size:13px">HOW TAKE READS IT</div>
      <h2>${esc(f.title || f.concept || 'Your song')}</h2>
      <ul>${plan.read.map(x => `<li>${esc(x)}</li>`).join('')}<li>Instruments: ${f.instruments.map(r => ROLE_NAME[r]).join(', ') || 'none'}</li></ul>
      <p style="margin-top:22px"><b>Take 01</b> will be spacious, melodic and atmospheric: room between the parts, long notes, an intro that breathes.</p>
      <p><b>Take 02</b> will be aggressive and rhythmic: busier hats and rolls, a bouncing bass, a shorter, higher melody, and it starts on the hook.</p>
      <p>Both use the same key and chords, so any section of one fits next to the other.</p>
      <p class="mono" style="font-size:12px;margin-top:28px">Written by TAKE's built-in composer: rules, not a model. It runs in this browser and sends nothing anywhere.</p>`;
  };
  const read = () => {
    f.title = val('f-title'); f.concept = val('f-concept'); f.genre = val('f-genre'); f.mood = val('f-mood');
    f.bpm = Math.max(60, Math.min(180, Number(val('f-bpm')) || 120));
    const [k, m] = val('f-key').split(':'); f.root = Number(k); f.minor = m === '1';
    f.energy = Number(val('f-energy')); f.notes = val('f-notes');
    document.getElementById('ev').textContent = Math.round(f.energy * 100);
    side();
  };
  app.querySelectorAll('input,select,textarea').forEach(el => el.oninput = read);
  document.getElementById('f-genre').onchange = () => { const g = GENRES[val('f-genre')]; f.genre = val('f-genre'); f.bpm = g.bpm; S.form = f; renderBrief(); };
  app.querySelectorAll('[data-inst]').forEach(b => b.onclick = () => {
    const r = b.dataset.inst; f.instruments = f.instruments.includes(r) ? f.instruments.filter(x => x !== r) : [...f.instruments, r];
    b.setAttribute('aria-pressed', f.instruments.includes(r)); side();
  });
  app.querySelectorAll('[data-preset]').forEach(b => b.onclick = () => {
    const p = PRESETS[b.dataset.preset]; S.form = Object.assign(defaultForm(), p.brief, { title: p.name.replace(/^./, c => c.toUpperCase()) }); renderBrief();
  });
  document.getElementById('back').onclick = () => { S.view = 'home'; render(); };
  document.getElementById('write').onclick = () => {
    read();
    if (!f.instruments.length) return toast('Choose at least one instrument.');
    const p = newProject(Object.assign({}, f), Math.floor(Math.random() * 100000));
    p.name = f.title || f.concept || 'Untitled';
    for (const t of p.takes) for (const r of ROLES) if (!f.instruments.includes(r)) t.parts[r] = [];
    S.projects.unshift(p); save(); open(p.id);
    toast('Two takes written. Press space to play Take 01.');
  };
  side();
}
const val = id => document.getElementById(id).value;

// ---- project shell -------------------------------------------------------------------------------------------
function renderProject() {
  const p = S.p;
  const src = Engine.source;
  app.innerHTML = `
  <div class="top">
    <span class="word" id="home" title="All projects">TAKE</span>
    <span class="name">${esc(p.name)}</span>
    <button class="playbtn" id="play" aria-label="Play or pause (space)">${Engine.playing ? '❚❚' : '▶'}</button>
    <span class="pos" id="pos">1.1.1</span>
    <span class="dim mono" style="font-size:13px">${p.brief.bpm} BPM · ${NOTE_NAMES[p.brief.root]}${p.minor ? 'm' : ''}</span>
    <div class="seg" role="group" aria-label="What plays">
      <button class="t0" data-src="0" aria-pressed="${src === 0}" title="Key 1">Take 01</button>
      <button class="t1" data-src="1" aria-pressed="${src === 1}" title="Key 2">Take 02</button>
      <button class="cp" data-src="comp" aria-pressed="${src === 'comp'}" title="Key 3">Comp</button>
    </div>
    <button id="loop" aria-pressed="${Engine.loop}" title="Loop the song">Loop</button>
    <span class="spacer"></span>
    <div class="tabs" role="tablist">
      ${[['compare', 'Compare'], ['folder', 'Take folder'], ['studio', 'Studio']].map(([k, n]) => `<button data-tab="${k}" aria-pressed="${S.tab === k}">${n}</button>`).join('')}
    </div>
    <span class="spacer"></span>
    <button id="undo" title="Undo (Ctrl+Z)">Undo</button>
    <button id="more" title="Replace both takes with two new ones (undoable)">Two more</button>
    <div class="menu" id="exp"><button class="go" id="expb">Export</button>
      <div class="drop">
        <button data-x="wav">WAV audio<small>The comp, 44.1 kHz, 16-bit stereo</small></button>
        <button data-x="mid">MIDI file<small>One track per instrument</small></button>
        <button data-x="json">Project file<small>Everything, as JSON</small></button>
        <button data-x="md">Summary<small>Brief, takes and what you kept</small></button>
      </div></div>
  </div>
  <div class="wrap" id="body"></div>
  ${S.tab === 'studio' ? keyboardHtml() : ''}`;
  document.getElementById('home').onclick = () => { Engine.stop(); S.view = 'home'; render(); };
  document.getElementById('play').onclick = togglePlay;
  app.querySelectorAll('[data-src]').forEach(b => b.onclick = () => setSource(b.dataset.src === 'comp' ? 'comp' : Number(b.dataset.src)));
  document.getElementById('loop').onclick = () => { Engine.loop = !Engine.loop; render(); };
  app.querySelectorAll('[data-tab]').forEach(b => b.onclick = () => { S.tab = b.dataset.tab; render(); });
  document.getElementById('undo').onclick = undo;
  document.getElementById('more').onclick = twoMore;
  const exp = document.getElementById('exp');
  document.getElementById('expb').onclick = e => { e.stopPropagation(); exp.classList.toggle('open'); };
  app.querySelectorAll('[data-x]').forEach(b => b.onclick = () => { exp.classList.remove('open'); doExport(b.dataset.x); });
  const body = document.getElementById('body');
  if (S.tab === 'compare') renderCompare(body);
  else if (S.tab === 'folder') renderFolder(body);
  else renderStudio(body);
  if (S.tab === 'studio') bindKeyboard();
}

function togglePlay() {
  if (Engine.playing) Engine.stop(); else Engine.play();
  const b = document.getElementById('play'); if (b) b.textContent = Engine.playing ? '❚❚' : '▶';
  document.querySelectorAll('[data-playtake]').forEach(x => x.textContent = Engine.playing && Engine.source === Number(x.dataset.playtake) ? '❚❚' : '▶');
}
function setSource(src) {
  Engine.setSource(src);
  app.querySelectorAll('[data-src]').forEach(b => b.setAttribute('aria-pressed', String(b.dataset.src) === String(src)));
  app.querySelectorAll('.take').forEach(t => t.classList.toggle('on', Number(t.dataset.take) === src));
  document.querySelectorAll('[data-playtake]').forEach(x => x.textContent = Engine.playing && src === Number(x.dataset.playtake) ? '❚❚' : '▶');
}
function twoMore() {
  pushUndo();
  const fresh = generate(S.p.brief, Math.floor(Math.random() * 100000));
  for (const t of fresh.takes) for (const r of ROLES) if (S.p.brief.instruments && !S.p.brief.instruments.includes(r)) t.parts[r] = [];
  S.p.takes = fresh.takes; S.p.kept = null;
  for (const r of ROLES) S.p.comp[r] = [0, 0, 0, 0];
  save(); S.tab = 'compare'; render(); toast('Two new takes. Undo brings the old ones back.');
}
function keep(i) {
  pushUndo();
  for (const r of ROLES) S.p.comp[r] = [i, i, i, i];
  S.p.kept = i; save();
  setSource('comp'); S.tab = 'studio'; render();
  toast(`${S.p.takes[i].name} kept. Undo turns it back.`);
}

// ---- compare -------------------------------------------------------------------------------------------------
function renderCompare(body) {
  const p = S.p;
  const st = p.takes.map(stats);
  body.innerHTML = `
    <div class="cmphead">
      <h1>Two takes of ${esc(p.name)}.</h1>
      <div class="ab"><span class="dim">Switch while it plays</span>
        <div class="seg"><button class="big t0" data-ab="0" aria-pressed="${Engine.source === 0}">A</button><button class="big t1" data-ab="1" aria-pressed="${Engine.source === 1}">B</button></div></div>
    </div>
    <div class="cmpgrid">
    ${p.takes.map((t, i) => `
      <div class="take ${Engine.source === i ? 'on' : ''}" data-take="${i}">
        <div class="head">
          <button class="playbtn" data-playtake="${i}" aria-label="Play ${t.name}" style="background:${Engine.source === i ? 'var(--go)' : 'var(--raise)'};color:${Engine.source === i ? 'var(--on-go)' : 'var(--text)'}">${Engine.playing && Engine.source === i ? '❚❚' : '▶'}</button>
          <h2>${t.name}</h2><span class="num">${st[i].total} notes</span><span class="words">${t.words}</span>
          <span class="spacer" style="flex:1"></span>
          <button class="go" data-keep="${i}">Keep</button>
        </div>
        <div style="position:relative" data-ph><canvas data-cv="${i}"></canvas><div class="ph"></div></div>
      </div>`).join('')}
    </div>
    <table class="facts">
      <tr><th></th><th>Take 01</th><th>Take 02</th></tr>
      <tr><th>Sections</th><td>${p.takes[0].structure.join(' · ')}</td><td>${p.takes[1].structure.join(' · ')}</td></tr>
      ${ROLES.map(r => `<tr><th>${ROLE_NAME[r]} <span class="dim">(${esc(p.sounds[r])})</span></th><td>${st[0][r]} notes</td><td>${st[1][r]} notes</td></tr>`).join('')}
      <tr><th>Melody range</th><td>${st[0].range}</td><td>${st[1].range}</td></tr>
      <tr><th>Length</th><td colspan="2">${SECTIONS * BARS_PER_SECTION} bars, ${(L() * 60 / p.brief.bpm / 4).toFixed(1)} s at ${p.brief.bpm} BPM · ${p.chords.join(' – ')}</td></tr>
    </table>`;
  body.querySelectorAll('[data-cv]').forEach(c => {
    const i = Number(c.dataset.cv), t = p.takes[i];
    const { g, w, h } = fit(c);
    const rh = h / 4;
    ROLES.forEach((r, k) => {
      g.fillStyle = k % 2 ? '#191813' : '#15140f'; g.fillRect(0, k * rh, w, rh);
      drawNotes(g, t.parts[r], r, 0, k * rh + 6, w, rh - 12, 0, L(), COL[r]);
      g.fillStyle = '#7d786c'; g.font = '11px PlexMono, monospace'; g.fillText(ROLE_NAME[r].toUpperCase(), 8, k * rh + 14);
    });
    sectionLines(g, 0, 0, w, h);
    g.fillStyle = '#b9b3a3'; g.font = '12px Plex, sans-serif';
    t.structure.forEach((s, k) => g.fillText(s, (k * w) / SECTIONS + 8, h - 8));
  });
  body.querySelectorAll('[data-playtake]').forEach(b => b.onclick = () => {
    const i = Number(b.dataset.playtake);
    if (Engine.playing && Engine.source === i) { togglePlay(); return; }
    setSource(i); if (!Engine.playing) togglePlay(); else setSource(i);
  });
  body.querySelectorAll('[data-ab]').forEach(b => b.onclick = () => setSource(Number(b.dataset.ab)));
  body.querySelectorAll('[data-keep]').forEach(b => b.onclick = () => keep(Number(b.dataset.keep)));
  body.querySelectorAll('[data-ph]').forEach(el => el.onclick = e => {
    const r = el.getBoundingClientRect(); const i = Number(el.closest('.take').dataset.take);
    setSource(i); Engine.seek(((e.clientX - r.left) / r.width) * L());
  });
}

// ---- take folder ---------------------------------------------------------------------------------------------
function compRoles() { return S.compRole === 'all' ? ROLES : [S.compRole]; }
function renderFolder(body) {
  const p = S.p;
  body.innerHTML = `
    <div class="folder">
      <div class="bar1">
        <span style="font-size:17px">Take folder</span>
        <div class="seg">${['all', ...ROLES].map(r => `<button data-cr="${r}" aria-pressed="${S.compRole === r}">${r === 'all' ? 'All instruments' : ROLE_NAME[r]}</button>`).join('')}</div>
        <span class="spacer" style="flex:1"></span>
        <button data-one="0">Use Take 01 everywhere</button><button data-one="1">Use Take 02 everywhere</button>
      </div>
      <div class="help" style="margin-bottom:12px">${esc(p.name)} · 2 takes · drag across a take to use that part, click a take's name to use all of it</div>
      <div class="lanes">
        <span></span><div class="sechead">${[0, 1, 2, 3].map(s => `<span>Bars ${s * 4 + 1}–${s * 4 + 4}</span>`).join('')}</div>
        <span class="lab comp">Comp</span><div style="position:relative" data-ph><canvas class="compc" data-lane="comp"></canvas><div class="ph"></div></div>
        <span class="lab" data-whole="0">Take 01</span><div style="position:relative" data-ph><canvas data-lane="0"></canvas><div class="ph"></div></div>
        <span class="lab" data-whole="1">Take 02</span><div style="position:relative" data-ph><canvas data-lane="1"></canvas><div class="ph"></div></div>
      </div>
    </div>
    <p class="dim" style="margin-top:14px">Both takes share the key and chords, so a section from one sits next to a section from the other. The comp is what plays when “Comp” is on, and what you export. Undo with Ctrl+Z.</p>`;
  drawFolder();
  body.querySelectorAll('[data-cr]').forEach(b => b.onclick = () => { S.compRole = b.dataset.cr; renderFolder(body); });
  body.querySelectorAll('[data-one],[data-whole]').forEach(b => b.onclick = () => {
    const i = Number(b.dataset.one ?? b.dataset.whole);
    pushUndo(); for (const r of compRoles()) S.p.comp[r] = [i, i, i, i]; save(); drawFolder(); setSource('comp');
  });
  body.querySelectorAll('canvas[data-lane="0"],canvas[data-lane="1"]').forEach(c => {
    const ti = Number(c.dataset.lane);
    c.onmousedown = e => {
      const secAt = ev => { const r = c.getBoundingClientRect(); return Math.max(0, Math.min(SECTIONS - 1, Math.floor(((ev.clientX - r.left) / r.width) * SECTIONS))); };
      const a = secAt(e);
      pushUndo();
      const apply = b => {
        const lo = Math.min(a, b), hi = Math.max(a, b);
        const base = JSON.parse(S.undo[S.undo.length - 1]).comp;
        for (const r of compRoles()) for (let s = 0; s < SECTIONS; s++) S.p.comp[r][s] = s >= lo && s <= hi ? ti : base[r][s];
        drawFolder();
      };
      apply(a);
      const mv = ev => apply(secAt(ev));
      const up = () => { window.removeEventListener('mousemove', mv); window.removeEventListener('mouseup', up); S.p.kept = null; save(); setSource('comp'); };
      window.addEventListener('mousemove', mv); window.addEventListener('mouseup', up);
    };
  });
}
function drawFolder() {
  const p = S.p, roles = compRoles();
  document.querySelectorAll('canvas[data-lane]').forEach(c => {
    const lane = c.dataset.lane;
    const { g, w, h } = fit(c);
    g.fillStyle = '#1a1914'; g.fillRect(0, 0, w, h);
    const sw = w / SECTIONS;
    for (let s = 0; s < SECTIONS; s++) {
      if (lane === 'comp') {
        // each instrument's source, as a stripe; whole-section colour when they agree
        roles.forEach((r, k) => { g.fillStyle = TCOL[p.comp[r][s]]; g.fillRect(s * sw + 1, (k * h) / roles.length, sw - 2, h / roles.length + 0.5); });
      } else {
        const used = roles.filter(r => p.comp[r][s] === Number(lane)).length / roles.length;
        if (used > 0) { g.fillStyle = TCOL[Number(lane)]; g.globalAlpha = used === 1 ? 1 : 0.45; g.fillRect(s * sw + 1, 0, sw - 2, h); g.globalAlpha = 1; }
      }
    }
    const rh = h / roles.length;
    roles.forEach((r, k) => {
      let notes;
      if (lane === 'comp') notes = arrangement(p, 'comp')[r].map(x => x.n);
      else notes = p.takes[Number(lane)].parts[r];
      for (let s = 0; s < SECTIONS; s++) {
        const lit = lane === 'comp' || p.comp[r][s] === Number(lane);
        drawNotes(g, notes, r, s * sw, k * rh + 4, sw, rh - 8, s * SEC, (s + 1) * SEC, lit ? '#1e1c16' : '#77725f', lit ? 0.85 : 0.8);
      }
    });
    if (lane !== 'comp') {
      g.fillStyle = '#1e1c16'; g.font = '12px Plex, sans-serif';
      for (let s = 0; s < SECTIONS; s++) {
        const lit = roles.some(r => p.comp[r][s] === Number(lane));
        g.fillStyle = lit ? '#1e1c16' : '#9a9483';
        g.fillText(p.takes[Number(lane)].structure[s], s * sw + 8, h - 7);
      }
    }
    sectionLines(g, 0, 0, w, h, '#15140f');
  });
}

// ---- studio --------------------------------------------------------------------------------------------------
const CELL = 12;
function renderStudio(body) {
  const p = S.p;
  const tracks = [...ROLES, 'vocals'];
  body.innerHTML = `
    <div class="studio">
      <div><div class="rhead"></div>
      ${tracks.map(r => `
        <div class="th ${S.track === r ? 'sel' : ''}" data-tr="${r}" style="--c:${COL[r]}">
          <span class="tn">${ROLE_NAME[r]}</span>
          <button class="ms" data-mute="${r}" aria-pressed="${p.mix[r].mute}" aria-label="Mute ${ROLE_NAME[r]}">M</button>
          <button class="ms" data-solo="${r}" aria-pressed="${p.mix[r].solo}" aria-label="Solo ${ROLE_NAME[r]}">S</button>
          <span class="snd">${r === 'vocals' ? (Engine.vocalBuffer ? 'Your recording' : '<button id="recb" style="padding:2px 8px;font-size:13px">Record</button>') : esc(p.sounds[r])}</span>
          <input type="range" min="0" max="1" step="0.01" value="${p.mix[r].vol}" data-vol="${r}" aria-label="${ROLE_NAME[r]} volume">
        </div>`).join('')}
      </div>
      <div class="tl" data-ph style="position:relative">
        <div class="ruler" id="ruler">${[...Array(SECTIONS * BARS_PER_SECTION)].map((_, b) => `<span style="left:calc(${(b / (SECTIONS * BARS_PER_SECTION)) * 100}% + 4px)">${b + 1}</span>`).join('')}</div>
        ${tracks.map(r => `<canvas data-row="${r}"></canvas>`).join('')}
        <div class="ph"></div>
      </div>
    </div>
    ${S.track === 'vocals' ? '' : `
    <div class="editor">
      <div class="eh"><b style="color:${COL[S.track]}">${ROLE_NAME[S.track]}</b><span class="dim">Piano roll · click to add a note · drag to move · drag its end to stretch · Delete removes · notes go into the take that plays there</span>
        <span style="flex:1"></span><span class="dim mono" id="selinfo"></span></div>
      <div class="prwrap" id="prwrap"><canvas id="prkeys" class="prkeys"></canvas><div class="prscroll" id="prs" data-pr style="position:relative"><canvas id="pr"></canvas><div class="ph" style="width:2px"></div></div></div>
    </div>`}`;
  drawStudio();
  if (S.track !== 'vocals') {
    drawRoll();
    // show where the notes are
    const notes = arrangement(p, 'comp')[S.track].map(x => x.n.p).sort((a, b) => a - b);
    const rows = rollRows(S.track), wrap = document.getElementById('prwrap');
    if (notes.length && S.track !== 'drums') {
      const mid = notes[Math.floor(notes.length / 2)];
      const y = rows.findIndex(r => r.p === mid) * rows[0].h;
      wrap.scrollTop = Math.max(0, y - wrap.clientHeight / 2);
    }
  }
  body.querySelectorAll('[data-tr]').forEach(el => el.onclick = e => {
    if (e.target.closest('button,input')) return;
    S.track = el.dataset.tr; S.sel = null; renderStudio(body); bindKeyboard();
  });
  body.querySelectorAll('[data-mute]').forEach(b => b.onclick = () => { const m = p.mix[b.dataset.mute]; m.mute = !m.mute; b.setAttribute('aria-pressed', m.mute); Engine.applyMix(); save(); });
  body.querySelectorAll('[data-solo]').forEach(b => b.onclick = () => { const m = p.mix[b.dataset.solo]; m.solo = !m.solo; b.setAttribute('aria-pressed', m.solo); Engine.applyMix(); save(); });
  body.querySelectorAll('[data-vol]').forEach(s => s.oninput = () => { p.mix[s.dataset.vol].vol = Number(s.value); Engine.applyMix(); save(); });
  const rec = document.getElementById('recb'); if (rec) rec.onclick = recordVocal;
  body.querySelectorAll('canvas[data-row]').forEach(c => c.onclick = e => {
    const r = c.getBoundingClientRect();
    S.track = c.dataset.row; S.sel = null;
    const step = ((e.clientX - r.left) / r.width) * L();
    Engine.seek(step); renderStudio(body); bindKeyboard();
    const prs = document.getElementById('prs'); if (prs) prs.scrollLeft = Math.max(0, sectionOf(step) * SEC * CELL - 20);
  });
  document.getElementById('ruler').onclick = e => { const r = e.currentTarget.getBoundingClientRect(); Engine.seek(((e.clientX - r.left) / r.width) * L()); };
}
function drawStudio() {
  const p = S.p, arr = arrangement(p, 'comp');
  document.querySelectorAll('canvas[data-row]').forEach(c => {
    const r = c.dataset.row; const { g, w, h } = fit(c);
    const sw = w / SECTIONS;
    if (r === 'vocals') {
      if (Engine.vocalBuffer) {
        const d = Engine.vocalBuffer.getChannelData(0), secs = L() * 60 / p.brief.bpm / 4;
        g.fillStyle = COL.vocals; g.globalAlpha = 0.18; g.fillRect(2, 6, Math.min(w, (Engine.vocalBuffer.duration / secs) * w) - 4, h - 12); g.globalAlpha = 1;
        const px = Math.min(w, (Engine.vocalBuffer.duration / secs) * w);
        for (let x = 0; x < px; x++) {
          const i0 = Math.floor((x / px) * d.length), i1 = Math.floor(((x + 1) / px) * d.length);
          let m = 0; for (let i = i0; i < i1; i += 8) m = Math.max(m, Math.abs(d[i]));
          g.fillRect(x, h / 2 - m * h * 0.42, 1, Math.max(1, m * h * 0.84));
        }
      } else { g.fillStyle = '#7d786c'; g.font = '13px Plex, sans-serif'; g.fillText('Record a vocal over the comp: it plays from bar 1 with the music.', 12, h / 2 + 4); }
      return;
    }
    for (let s = 0; s < SECTIONS; s++) {
      const ti = p.comp[r][s];
      g.fillStyle = COL[r]; g.globalAlpha = 0.16; roundRect(g, s * sw + 3, 5, sw - 6, h - 10, 6); g.fill(); g.globalAlpha = 1;
      if (p.kept == null) { g.setLineDash([4, 3]); g.strokeStyle = '#f2985b'; g.lineWidth = 1; roundRect(g, s * sw + 3.5, 5.5, sw - 7, h - 11, 6); g.stroke(); g.setLineDash([]); }
      g.fillStyle = p.kept == null ? '#f2985b' : '#b9b3a3'; g.font = '12px Plex, sans-serif';
      g.fillText(`${p.takes[ti].name} · ${p.takes[ti].structure[s]}${p.kept == null ? ', not kept yet' : ''}`, s * sw + 10, 19);
    }
    drawNotes(g, arr[r].map(x => x.n), r, 0, 24, w, h - 30, 0, L(), COL[r]);
    if (S.track === r) { g.strokeStyle = COL[r]; g.lineWidth = 2; g.strokeRect(1, 1, w - 2, h - 2); }
  });
}
function roundRect(g, x, y, w, h, r) { g.beginPath(); g.moveTo(x + r, y); g.arcTo(x + w, y, x + w, y + h, r); g.arcTo(x + w, y + h, x, y + h, r); g.arcTo(x, y + h, x, y, r); g.arcTo(x, y, x + w, y, r); g.closePath(); }

// ---- piano roll ----------------------------------------------------------------------------------------------
function rollRows(role) {
  if (role === 'drums') return DRUM_ROWS.map(r => ({ p: r.p, name: r.name, h: 24 }));
  const [lo, hi] = RANGE[role]; const out = [];
  for (let p = hi; p >= lo; p--) out.push({ p, name: noteName(p), h: 14 });
  return out;
}
function drawRoll() {
  const role = S.track, rows = rollRows(role), p = S.p;
  const total = rows.reduce((a, r) => a + r.h, 0);
  const cv = document.getElementById('pr'), kc = document.getElementById('prkeys');
  cv.style.width = L() * CELL + 'px'; cv.style.height = total + 'px'; kc.style.width = '70px'; kc.style.height = total + 'px';
  const { g } = fit(cv);
  const scalePcs = new Set((p.minor ? [0, 2, 3, 5, 7, 8, 10] : [0, 2, 4, 5, 7, 9, 11]).map(x => (x + p.brief.root) % 12));
  let y = 0; const ys = {};
  for (const r of rows) {
    ys[r.p] = y;
    const inScale = role === 'drums' || scalePcs.has(r.p % 12);
    g.fillStyle = inScale ? '#1f1e1a' : '#181712'; g.fillRect(0, y, L() * CELL, r.h);
    g.fillStyle = '#26251f'; g.fillRect(0, y + r.h - 1, L() * CELL, 1);
    y += r.h;
  }
  for (let s = 0; s <= L(); s++) { g.fillStyle = s % SEC === 0 ? '#5a5649' : s % 16 === 0 ? '#3a3831' : s % 4 === 0 ? '#2b2a25' : '#22211c'; g.fillRect(s * CELL, 0, 1, total); }
  const arr = arrangement(p, 'comp')[role];
  for (const { n } of arr) {
    if (ys[n.p] == null) continue;
    const r = rows.find(x => x.p === n.p);
    const sel = S.sel && S.sel.n === n;
    g.fillStyle = sel ? '#f2985b' : COL[role];
    g.globalAlpha = 0.45 + (n.v / 127) * 0.55;
    roundRect(g, n.t * CELL + 1, ys[n.p] + 2, Math.max(4, n.d * CELL - 2), r.h - 4, 3); g.fill();
    g.globalAlpha = 1;
  }
  const k = fit(kc).g; y = 0;
  for (const r of rows) {
    const black = role !== 'drums' && [1, 3, 6, 8, 10].includes(r.p % 12);
    k.fillStyle = black ? '#22211c' : '#2f2e28'; k.fillRect(0, y, 70, r.h - 1);
    k.fillStyle = scalePcs.has(r.p % 12) || role === 'drums' ? '#f3efe4' : '#7d786c'; k.font = '10px PlexMono, monospace';
    if (role === 'drums' || r.p % 12 === 0 || scalePcs.has(r.p % 12)) k.fillText(r.name, 6, y + r.h / 2 + 3);
    y += r.h;
  }
  cv.onmousedown = e => rollDown(e, rows, ys);
  document.getElementById('selinfo').textContent = S.sel ? `${role === 'drums' ? DRUM_ROWS.find(d => d.p === S.sel.n.p)?.name : noteName(S.sel.n.p)} · bar ${Math.floor(S.sel.n.t / 16) + 1} · velocity ${S.sel.n.v}` : '';
}
function rollDown(e, rows, ys) {
  const role = S.track, p = S.p;
  const r = e.currentTarget.getBoundingClientRect();
  const x = e.clientX - r.left, y = e.clientY - r.top;
  const step = x / CELL;
  const rowAt = yy => { let acc = 0; for (const row of rows) { if (yy < acc + row.h) return row; acc += row.h; } return rows[rows.length - 1]; };
  const row = rowAt(y);
  const arr = arrangement(p, 'comp')[role];
  const hit = arr.find(({ n }) => n.p === row.p && step >= n.t && step < n.t + Math.max(n.d, 0.5));
  pushUndo();
  let target, mode;
  if (hit) {
    target = hit; mode = (n => x > (n.t + n.d) * CELL - 7 && n.d * CELL > 12)(hit.n) ? 'len' : 'move';
  } else {
    const t = Math.floor(step);
    const s = sectionOf(t), ti = p.comp[role][s];
    const n = { p: row.p, t, d: role === 'drums' ? 1 : 2, v: 100 };
    p.takes[ti].parts[role].push(n); target = { n, take: ti }; mode = 'len';
  }
  S.sel = target;
  Engine.audition(role, target.n.p, target.n.v, 0.3);
  const startX = e.clientX, startY = e.clientY, orig = { t: target.n.t, d: target.n.d, p: target.n.p };
  let changed = !hit;
  const mv = ev => {
    const dx = Math.round((ev.clientX - startX) / CELL);
    if (mode === 'len') target.n.d = Math.max(role === 'drums' ? 0.33 : 1, orig.d + dx);
    else {
      target.n.t = Math.max(0, Math.min(L() - 1, orig.t + dx));
      const nr = rowAt(y + (ev.clientY - startY));
      if (nr.p !== target.n.p) { target.n.p = nr.p; Engine.audition(role, nr.p, target.n.v, 0.2); }
    }
    changed = true; drawRoll(); drawStudio();
  };
  const up = () => {
    window.removeEventListener('mousemove', mv); window.removeEventListener('mouseup', up);
    if (!changed) { S.undo.pop(); return; }
    // a note moved into a section another take plays goes into that take
    const ti = p.comp[role][sectionOf(target.n.t)];
    if (ti !== target.take) {
      const a = p.takes[target.take].parts[role]; a.splice(a.indexOf(target.n), 1);
      p.takes[ti].parts[role].push(target.n); target.take = ti;
    }
    p.takes[ti].parts[role].sort((a, b) => a.t - b.t);
    p.kept = p.kept; save(); drawRoll(); drawStudio();
  };
  window.addEventListener('mousemove', mv); window.addEventListener('mouseup', up);
  drawRoll();
}
function deleteSelected() {
  if (!S.sel) return;
  pushUndo();
  const a = S.p.takes[S.sel.take].parts[S.track]; const i = a.indexOf(S.sel.n);
  if (i >= 0) a.splice(i, 1);
  S.sel = null; save(); drawRoll(); drawStudio();
}

// ---- keyboard ------------------------------------------------------------------------------------------------
const KEYS = ['a', 's', 'd', 'f', 'g', 'h', 'j', 'k'];
function kbPitches() {
  const p = S.p, scale = p.minor ? [0, 2, 3, 5, 7, 8, 10] : [0, 2, 4, 5, 7, 9, 11];
  const role = S.track === 'vocals' ? 'lead' : S.track;
  if (role === 'drums') return [36, 38, 39, 42, 46, 37, 49, 36];
  const base = { bass: 36, keys: 60, lead: 72 }[role] + p.brief.root - (p.brief.root > 6 ? 12 : 0) + S.oct * 12;
  return [...scale, 12].map(x => base + x);
}
function keyboardHtml() {
  const ps = kbPitches(), role = S.track === 'vocals' ? 'lead' : S.track;
  return `<div class="kbd">
    <div class="keys">${ps.map((pp, i) => `<div class="k" data-k="${i}">${role === 'drums' ? DRUM_ROWS.find(d => d.p === pp).name : NOTE_NAMES[pp % 12]}<small>${KEYS[i].toUpperCase()}</small></div>`).join('')}</div>
    <div class="info">${NOTE_NAMES[S.p.brief.root]} ${S.p.minor ? 'minor' : 'major'}, the song's key, on A to K: every key fits. Z and X change octave. Plays ${ROLE_NAME[role]}.</div>
    <button id="cap" aria-pressed="${S.capture}" title="While playing, what you play is written into the comp">Write while playing</button>
    <button id="midib">${S.midi ? 'USB keyboard on' : 'Use my USB keyboard'}</button>
  </div>`;
}
function bindKeyboard() {
  const kb = document.querySelector('.kbd');
  if (!kb) return;
  kb.outerHTML = keyboardHtml();
  document.querySelectorAll('.kbd [data-k]').forEach(el => {
    el.onmousedown = () => noteOn(Number(el.dataset.k));
    el.onmouseup = el.onmouseleave = () => noteOff(Number(el.dataset.k));
  });
  document.getElementById('cap').onclick = e => { S.capture = !S.capture; e.currentTarget.setAttribute('aria-pressed', S.capture); };
  document.getElementById('midib').onclick = useMidi;
}
function noteOn(i, pitch, vel = 100) {
  const role = S.track === 'vocals' ? 'lead' : S.track;
  const p = pitch ?? kbPitches()[i];
  if (S.held[p]) return;
  S.held[p] = { t: Engine.playing ? Engine.position() : null, v: vel };
  Engine.audition(role, p, vel, role === 'drums' ? 0.3 : 0.6);
  const el = document.querySelector(`.kbd [data-k="${i}"]`); if (el) el.classList.add('down');
}
function noteOff(i, pitch) {
  const role = S.track === 'vocals' ? 'lead' : S.track;
  const p = pitch ?? kbPitches()[i];
  const h = S.held[p]; if (!h) return;
  delete S.held[p];
  const el = document.querySelector(`.kbd [data-k="${i}"]`); if (el) el.classList.remove('down');
  if (S.capture && h.t != null && Engine.playing) {
    const t = Math.round(h.t * 2) / 2;
    let d = Engine.position() - h.t; if (d < 0) d += L();
    const ti = S.p.comp[role][sectionOf(t)];
    pushUndo(); S.p.takes[ti].parts[role].push({ p, t, d: Math.max(0.5, Math.round(d * 2) / 2), v: h.v });
    S.p.takes[ti].parts[role].sort((a, b) => a.t - b.t); save();
    if (document.getElementById('pr')) drawRoll(); drawStudio();
  }
}
async function useMidi() {
  if (!navigator.requestMIDIAccess) return toast('This browser has no Web MIDI. Chrome and Edge do.');
  try {
    S.midi = await navigator.requestMIDIAccess();
    const hook = () => S.midi.inputs.forEach(inp => inp.onmidimessage = m => {
      const [st, d1, d2] = m.data, type = st & 0xf0;
      if (type === 0x90 && d2 > 0) noteOn(-1, d1, d2); else if (type === 0x80 || (type === 0x90 && d2 === 0)) noteOff(-1, d1);
    });
    hook(); S.midi.onstatechange = hook;
    const names = [...S.midi.inputs.values()].map(i => i.name);
    toast(names.length ? `Listening to ${names.join(', ')}.` : 'No MIDI keyboard found. Plug one in: TAKE will notice.');
    bindKeyboard();
  } catch (e) { toast('MIDI access was refused.'); }
}

// ---- vocals --------------------------------------------------------------------------------------------------
let recorder = null;
async function recordVocal() {
  const b = document.getElementById('recb');
  if (recorder) { recorder.stop(); return; }
  try {
    const stream = await navigator.mediaDevices.getUserMedia({ audio: true });
    const chunks = [];
    recorder = new MediaRecorder(stream);
    recorder.ondataavailable = e => chunks.push(e.data);
    recorder.onstop = async () => {
      stream.getTracks().forEach(t => t.stop());
      recorder = null; Engine.stop();
      const buf = await new Blob(chunks).arrayBuffer();
      Engine.ensure(); Engine.vocalBuffer = await Engine.ctx.decodeAudioData(buf);
      toast('Vocal recorded. It plays with the comp and goes into the WAV.'); render();
    };
    Engine.source = 'comp'; Engine.play(0); recorder.start();
    if (b) { b.textContent = 'Stop'; b.classList.add('rec'); }
    toast('Recording with the comp playing. Press Stop when you are done.');
  } catch (e) { toast('No microphone, or it was refused.'); }
}

// ---- export --------------------------------------------------------------------------------------------------
function download(blob, name) {
  const a = document.createElement('a'); a.href = URL.createObjectURL(blob); a.download = name; document.body.appendChild(a); a.click();
  setTimeout(() => { URL.revokeObjectURL(a.href); a.remove(); }, 1000);
}
const fname = () => S.p.name.replace(/[^\w\- ]+/g, '').trim().replace(/\s+/g, '_') || 'take';
async function doExport(kind) {
  const p = S.p;
  if (kind === 'wav') { toast('Bouncing the comp…'); download(await renderWav(p, 'comp'), fname() + '.wav'); toast('WAV saved.'); }
  if (kind === 'mid') { download(exportMidi(p, 'comp'), fname() + '.mid'); toast('MIDI saved.'); }
  if (kind === 'json') { const o = Object.assign({ format: 'take-web/1' }, p); download(new Blob([JSON.stringify(o, null, 1)], { type: 'application/json' }), fname() + '.take.json'); }
  if (kind === 'md') download(new Blob([summary(p)], { type: 'text/markdown' }), fname() + '_summary.md');
}
function summary(p) {
  const st = p.takes.map(stats);
  const src = ROLES.map(r => `| ${ROLE_NAME[r]} | ${p.comp[r].map(i => p.takes[i].name.replace('Take ', '')).join(' | ')} |`).join('\n');
  return `# ${p.name}

${p.brief.genre}, ${p.brief.bpm} BPM, ${NOTE_NAMES[p.brief.root]} ${p.minor ? 'minor' : 'major'}. Chords: ${p.chords.join(' – ')}.
Brief: ${p.brief.concept || '–'}. Mood: ${p.brief.mood || '–'}. ${p.brief.notes || ''}

## How TAKE read the brief
${p.read.map(x => '- ' + x).join('\n')}

## The two takes
- **Take 01** (${p.takes[0].words}): ${p.takes[0].structure.join(', ')}; ${st[0].total} notes.
- **Take 02** (${p.takes[1].words}): ${p.takes[1].structure.join(', ')}; ${st[1].total} notes.

## The comp (which take plays each section)
| Instrument | Bars 1–4 | Bars 5–8 | Bars 9–12 | Bars 13–16 |
|---|---|---|---|---|
${src}

${p.kept != null ? `Kept: ${p.takes[p.kept].name}.` : 'No single take kept: the comp mixes both.'}

Written with TAKE (web edition). The notes come from TAKE's built-in composer (rules, not a model) and your edits.
`;
}

// ---- global keys and the playhead ----------------------------------------------------------------------------
window.addEventListener('keydown', e => {
  if (e.target.matches('input,textarea,select')) return;
  if (S.view !== 'project') return;
  const k = e.key.toLowerCase();
  if ((e.ctrlKey || e.metaKey) && k === 'z') { e.preventDefault(); e.shiftKey ? redo() : undo(); return; }
  if (e.ctrlKey || e.metaKey || e.altKey) return;
  if (k === ' ') { e.preventDefault(); togglePlay(); return; }
  if ((k === 'delete' || k === 'backspace') && S.sel) { e.preventDefault(); deleteSelected(); return; }
  if (S.tab === 'studio' && KEYS.includes(k)) { if (!e.repeat) noteOn(KEYS.indexOf(k)); return; }
  if (S.tab === 'studio' && (k === 'z' || k === 'x')) { S.oct = Math.max(-2, Math.min(2, S.oct + (k === 'x' ? 1 : -1))); bindKeyboard(); return; }
  if (k === '1') setSource(0); else if (k === '2') setSource(1); else if (k === '3') setSource('comp');
});
window.addEventListener('keyup', e => {
  const k = e.key.toLowerCase();
  if (S.view === 'project' && S.tab === 'studio' && KEYS.includes(k)) noteOff(KEYS.indexOf(k));
});
window.addEventListener('click', e => { const m = document.getElementById('exp'); if (m && !m.contains(e.target)) m.classList.remove('open'); });
window.addEventListener('resize', () => { if (S.view !== 'brief') render(); });

(function frame() {
  if (S.view === 'project' && Engine.project) {
    const pos = Engine.position();
    const el = document.getElementById('pos');
    if (el) { const bar = Math.floor(pos / 16), beat = Math.floor((pos % 16) / 4), six = Math.floor(pos % 4); el.textContent = `${bar + 1}.${beat + 1}.${six + 1}`; }
    document.querySelectorAll('[data-ph] > .ph').forEach(ph => {
      const box = ph.parentElement;
      ph.style.cssText = `position:absolute;top:0;bottom:0;width:2px;background:#f2985b;pointer-events:none;left:${(pos / L()) * box.clientWidth}px`;
      if (box.classList.contains('tl')) ph.style.top = '0';
    });
    const prph = document.querySelector('[data-pr] > .ph');
    if (prph) prph.style.cssText = `position:absolute;top:0;bottom:0;width:2px;background:#f2985b;pointer-events:none;left:${pos * CELL}px`;
    const pb = document.getElementById('play'); if (pb) pb.textContent = Engine.playing ? '❚❚' : '▶';
  }
  requestAnimationFrame(frame);
})();
Engine.onStop = () => render();

load();
render();
