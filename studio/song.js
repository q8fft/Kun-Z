/* song.js - the music maker: notes put on a grid with the mouse, played by the game's own sound driver (POST /hear).
 *
 * A song is parts of two bars (32 steps) and the order they come in. Its four voices are the console's: two melodies, a bass,
 * drums. A note is { s: step, n: steps long, p: pitch }, as on a piano; a drum is { s, n: 1, p: its row }. */
'use strict';
const STEPS = 32, W = 1024, H = 336, LONGEST = 32;
const SCALES = { bright: ['مرح', [0, 2, 4, 7, 9]], dark: ['حماسي', [0, 3, 5, 7, 10]], odd: ['غامض', [0, 1, 5, 6, 10]], all: ['كل النغمات', [0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11]] };
const VOICES = [['اللحن', 60, 0x27], ['المرافق', 48, 0x21], ['الباص', 36, 0x24], ['الطبول', 0, 0x20]];
const DRUMS = [['k', 'E', 15, '-20x8'], ['t', '9', 13, '-12x10'], ['s', '6', 12, '-10x9'], ['h', '2', 7, '-16x4']], DRUM_NAMES = ['كبير', 'أوسط', 'صغير', 'صنج'];
const SOUNDS = [['لامع', '25', '-2x8 -1x16'], ['ناعم', '50', '-1x20'], ['رفيع', '12', '-2x8 -1x16'], ['ناقر', '25', '-7x16']];
let voice = 0, held = null, long = 2, playing = null, sound, latest = 0;

const part = () => it.parts[it.order[at]], notes = v => part()[v], scale = () => SCALES[it.scale][1];
const rows = v => v === 3 ? DRUMS.length : it.scale === 'all' ? 25 : 2 * scale().length + 1;
const pitch = (v, r) => v === 3 ? r : VOICES[v][1] + 12 * Math.floor(r / scale().length) + scale()[r % scale().length];
const rowOf = (v, p) => { let best = 0; for (let r = 0; r < rows(v); r++) if (Math.abs(pitch(v, r) - p) < Math.abs(pitch(v, best) - p)) best = r; return best; };

/* ---- a tune of its own, to start from ---- */

const CHORDS = { bright: [[0, 9, 2, 7], [0, 7, 9, 7], [9, 0, 2, 7]], dark: [[0, 10, 3, 7], [0, 3, 10, 5], [0, 5, 3, 10]], odd: [[0, 1, 0, 10], [0, 5, 1, 0]] };
const BEATS = [[2, 2, 4], [3, 3, 2], [4, 2, 2], [2, 1, 1, 4], [4, 4], [6, 2], [2, 2, 2, 2]];
function compose(mood) {                                                       /* two bars, four chords; the second bar answers the first in the same rhythm */
  const any = l => l[Math.floor(Math.random() * l.length)], S = SCALES[mood][1], chords = any(CHORDS[mood]), beat = [any(BEATS), any(BEATS)], out = [[], [], [], []];
  let r = S.length + Math.floor(Math.random() * 3);
  chords.forEach((c, i) => {
    let s = 8 * i;
    beat[i & 1].forEach((n, k) => {
      r = Math.max(1, Math.min(2 * S.length, r + any(k ? [-1, 1, 1, -1, 2, -2] : [-2, -1, 0, 1, 2])));
      if (!k) while (![0, 7].includes((S[r % S.length] - c + 24) % 12) && r < 2 * S.length && Math.random() < .8) r++;
      out[0].push({ s, n, p: 60 + 12 * Math.floor(r / S.length) + S[r % S.length] });
      s += n;
    });
    const low = 36 + c, near = k => S.map(x => 48 + x).reduce((b, p) => Math.abs(p - 48 - c - k) < Math.abs(b - 48 - c - k) ? p : b);
    for (let k = 0; k < 4; k++) out[2].push({ s: 8 * i + 2 * k, n: 2, p: k === 3 ? Math.min(60, low + 12) : low });
    [[2, 0], [4, 4], [6, 7]].forEach(([d, k]) => out[1].push({ s: 8 * i + d, n: 2, p: near(k) }));
    ['k', 'h', 's', 'h'].forEach((d, k) => out[3].push({ s: 8 * i + 2 * k, n: 1, p: DRUMS.findIndex(x => x[0] === d) }));
  });
  return out;
}
function newSong(title, mood, bpm) {
  const a = compose(mood), b = compose(mood);
  return { key: '', title, bpm, scale: mood, shift: 0, sounds: [0, 1], loud: [13, 9, 12, 12], parts: [a, b], order: [0, 0, 1, 1, 0] };
}
const READY = [['حماس المباراة', 'dark', 150], ['يوم مشمس', 'bright', 132], ['خصم غامض', 'odd', 116]];
const empty = () => ({ key: '', title: 'لحني', bpm: 140, scale: 'bright', shift: 0, sounds: [0, 1], loud: [13, 9, 12, 12], parts: [[[], [], [], []]], order: [0] });

/* ---- its file ---- */

const NAMES12 = ['c', 'c+', 'd', 'd+', 'e', 'f', 'f+', 'g', 'g+', 'a', 'a+', 'b'];
const length = n => [16, 8, 4, 2, 1].filter(k => n & k).map(k => 16 / k).concat(n === 32 ? ['1', '1'] : []).join('^');
function track(list, v, shift) {
  let out = '', s = 0;
  for (const n of [...list].sort((a, b) => a.s - b.s)) {
    if (n.s > s) out += ' r' + length(n.s - s);
    const p = n.p + shift;
    out += v === 3 ? ` ${DRUMS[n.p][0]}${length(n.n)}` : ` o${Math.floor(p / 12) - 1}${NAMES12[p % 12]}${length(n.n)}`;
    s = n.s + n.n;
  }
  return out + (s < STEPS ? ' r' + length(STEPS - s) : '');
}
function writeSong(t, order = t.order) {
  const voices = ['a', 'b'].map((name, i) => { const [, duty, shape] = SOUNDS[t.sounds[i]]; return `[instrument ${name}]\nduty = ${duty}\nlevel = 14\nshape = ${shape}\nrelease = 6\n`; });
  const drums = DRUMS.map(([d, noise, level, shape]) => `[drum ${d}]\nnoise = ${noise}\nlevel = ${level}\nshape = ${shape}\n`);
  return [`key = ${t.key}`, `title = ${plain(t.title, 60)}`, `tempo = ${t.bpm}`, '', ...voices, '[instrument c]\nlevel = 15\n', ...drums,
    ...['pulse1', 'pulse2', 'triangle', 'noise'].map((name, v) => `[${name}]\n${v < 3 ? '@' + 'abc'[v] + ' ' : ''}v${t.loud[v]} q7 l16\nL\n` + order.map(i => track(t.loud[v] ? t.parts[i][v] : [], v, v < 3 ? t.shift : 0)).join('\n') + '\n')].join('\n');
}
const seconds = parts => {                                                      /* as the driver counts them: engine/music.c */
  const quarter = it.bpm * 24 / 60 <= 60.0988 * 255 / 256 ? 24 : 12;
  return parts * 8 * quarter * 256 / Math.floor(it.bpm * quarter / 60 / 60.0988 * 256 + .5) / 60.0988;
};

/* ---- hearing it: part after part, each as the engine played it ---- */

const heard = new Map(), pause = ms => new Promise(done => setTimeout(done, ms));
async function sounded(p) {                                                     
  const text = writeSong({ ...it, key: 'studio', title: 'x' }, [p]), round = seconds(1);
  if (heard.has(text)) return heard.get(text);
  const r = await fetch('/hear?seconds=' + round.toFixed(4), { method: 'POST', body: text });
  if (!r.ok) { say('لم يفهم المحرك هذا اللحن', true); return null; }
  const pcm = new Int16Array(await r.arrayBuffer()), b = sound.createBuffer(1, pcm.length, 48000), d = b.getChannelData(0);
  pcm.forEach((v, i) => { d[i] = v / 32768; });
  if (heard.size > 60) heard.clear();
  heard.set(text, b);
  return b;
}
const turns = () => playing.whole ? it.order : [it.order[at]];
function place() {                                                              /* which part of the list sounds now, and how far into it */
  const m = playing.marks.findLast(m => m.from <= sound.currentTime);
  return m ? { i: m.i % turns().length, into: (sound.currentTime - m.from) % seconds(1) } : { i: playing.whole ? at : 0, into: 0 };
}
async function run() {
  const mine = ++latest, start = (b, i, from, into = 0) => {
    const node = sound.createBufferSource();
    node.buffer = b; node.connect(sound.destination); node.start(Math.max(from, sound.currentTime), into);
    playing.marks.push({ i, from: from - into, node });
  };
  let b = await sounded(turns()[place().i]);
  if (mine !== latest || !b) return;
  let { i, into } = place(), t = sound.currentTime + .02;
  b = heard.get(writeSong({ ...it, key: 'studio', title: 'x' }, [turns()[i]])) ?? b;
  for (const m of playing.marks) m.node.stop();
  playing.marks = [];
  start(b, i, t, into);
  for (t -= into;;) {
    t += b.duration; i = (i + 1) % turns().length;
    b = await sounded(turns()[i]);
    if (mine !== latest || !b) return;
    t = Math.max(t, sound.currentTime + .02);
    start(b, i, t);
    if (playing.marks.length > 4) playing.marks.shift();
    await pause((t - sound.currentTime) * 1000 + 50);                           /* the one after it is made while it plays */
    if (mine !== latest) return;
  }
}
function stop() { latest++; for (const m of playing?.marks ?? []) m.node.stop(); playing = null; buttons(); drawMap(); }
function toggle(whole) {
  sound ??= new AudioContext();
  const same = playing && playing.whole === whole;
  if (playing) stop();
  if (!same) { playing = { whole, marks: [] }; run(); }
  buttons();
}
function buttons() {
  $('play').textContent = playing && !playing.whole ? 'أوقف' : 'اعزف هذا الجزء';
  $('all').textContent = playing?.whole ? 'أوقف' : 'اعزف اللحن كله';
}
let soon;
function again() { clearTimeout(soon); if (playing) soon = setTimeout(() => { if (playing) run(); }, 120); }              /* a change is heard at once */
$('play').onclick = () => toggle(false);
$('all').onclick = () => toggle(true);
addEventListener('keydown', e => { if (e.code === 'Space' && !e.target.matches('input, select, button')) { e.preventDefault(); toggle(false); } });

/* ---- the grid ---- */

function drawMap() {
  const ctx = $('map').getContext('2d'), n = rows(voice), h = H / n, w = W / STEPS;
  for (let r = 0; r < n; r++) {
    const home = voice < 3 && r % scale().length === 0;
    ctx.fillStyle = home ? '#2c3a33' : r & 1 ? '#1d2126' : '#22272d';
    ctx.fillRect(0, H - (r + 1) * h, W, h);
  }
  for (let s = 0; s <= STEPS; s++) { ctx.fillStyle = s % 16 === 0 ? '#9aa3ad' : s % 4 === 0 ? '#5a626d' : '#343a43'; ctx.fillRect(s * w - (s % 16 ? 0 : 1), 0, s % 4 ? 1 : 2, H); }
  const draw = (v, faint) => {
    ctx.globalAlpha = faint ? .16 : 1;
    for (const t of notes(v)) {
      const r = v === voice ? rowOf(v, t.p) : v === 3 ? null : rowOf(voice, t.p + VOICES[voice][1] - VOICES[v][1]);
      if (r === null) continue;
      ctx.fillStyle = css(VOICES[v][2]); ctx.strokeStyle = '#000'; ctx.lineWidth = 2;
      ctx.beginPath(); ctx.roundRect(t.s * w + 1, H - (r + 1) * h + 1, t.n * w - 2, h - 2, 4); ctx.fill(); ctx.stroke();
    }
    ctx.globalAlpha = 1;
  };
  if (voice < 3) for (let v = 0; v < 3; v++) if (v !== voice) draw(v, true);
  draw(voice);
  if (voice === 3) { ctx.fillStyle = '#9aa3ad'; ctx.font = '14px Tahoma'; DRUM_NAMES.forEach((t, r) => ctx.fillText(T(t), 6, H - (r + 1) * h + 18)); }
  if (playing?.marks.length) {
    const { i, into } = place();
    if (turns()[i] === it.order[at]) { ctx.fillStyle = '#fff'; ctx.fillRect(into / seconds(1) * W, 0, 3, H); }
    document.querySelectorAll('#thing .part').forEach((b, k) => b.classList.toggle('now', playing.whole && k === i));
  }
}
(function cursor() { if (playing && it && !document.hidden) drawMap(); requestAnimationFrame(cursor); })();

function blip(v, p) {                                                           /* a note is heard the moment it is put */
  sound ??= new AudioContext();
  const o = sound.createOscillator(), g = sound.createGain(), t = sound.currentTime;
  o.type = v === 2 ? 'triangle' : 'square'; o.frequency.value = v === 3 ? 60 + 120 * p : 440 * 2 ** ((p + it.shift - 69) / 12);
  g.gain.setValueAtTime(v === 2 ? .2 : .06, t); g.gain.exponentialRampToValueAtTime(.001, t + .18);
  o.connect(g).connect(sound.destination); o.start(); o.stop(t + .2);
}
const under = e => { const r = $('map').getBoundingClientRect(); return [Math.max(0, Math.min(STEPS - 1, Math.floor((e.clientX - r.x) / r.width * STEPS))), Math.max(0, Math.min(rows(voice) - 1, rows(voice) - 1 - Math.floor((e.clientY - r.y) / r.height * rows(voice))))]; };
function fit(list, note) {                                                      /* a voice sounds one note at a time: the new one takes the room */
  for (let i = list.length - 1; i >= 0; i--) {
    const o = list[i];
    if (o === note || o.s + o.n <= note.s || o.s >= note.s + note.n) continue;
    if (o.s < note.s) o.n = note.s - o.s; else list.splice(i, 1);
  }
}
$('map').onpointerdown = e => {
  const [s, r] = under(e), list = notes(voice), hit = list.find(n => s >= n.s && s < n.s + n.n && rowOf(voice, n.p) === r);
  $('map').setPointerCapture(e.pointerId);
  if (hit) held = { note: hit, from: s - hit.s, moved: false };
  else {
    const note = { s, n: voice === 3 ? 1 : Math.min(long, STEPS - s), p: pitch(voice, r) };
    list.push(note);
    held = { note, fresh: true };
    fit(list, note);
    blip(voice, note.p);
  }
  drawMap();
};
$('map').onpointermove = e => {
  if (!held) return;
  const [s, r] = under(e), list = notes(voice), n = held.note;
  if (held.fresh && voice === 3) {                                              /* drums are painted */
    if (!list.some(o => o.s === s && o.p === pitch(3, r))) { const note = { s, n: 1, p: pitch(3, r) }; list.push(note); fit(list, note); }
  } else if (held.fresh) { if (s >= n.s) { n.n = s - n.s + 1 > 1 || held.drawn ? s - n.s + 1 : n.n; held.drawn ||= s > n.s; } }
  else {
    const to = Math.max(0, Math.min(STEPS - n.n, s - held.from));
    if (to === n.s && pitch(voice, r) === n.p) return;
    if (pitch(voice, r) !== n.p) blip(voice, pitch(voice, r));
    Object.assign(n, { s: to, p: pitch(voice, r) }); held.moved = true;
  }
  drawMap();
};
$('map').onpointerup = () => {
  if (!held) return;
  const list = notes(voice), n = held.note;
  if (!held.fresh && !held.moved) list.splice(list.indexOf(n), 1); else fit(list, n);      /* a click on a note takes it away */
  if (held.fresh && voice < 3) long = n.n;
  held = null;
  changed(false); drawMap(); again();
};

/* ---- what is beside it ---- */

function drawParts() {
  const put = (text, title, get) => button(text, title, () => { const i = get(); if (i >= 0) { it.order.splice(at + 1, 0, i); at++; } changed(); again(); }), room = it.order.length < LONGEST;
  const add = p => { it.parts.push(p); return it.parts.length - 1; };
  $('thing').replaceChildren(...it.order.map((p, i) => button('جزء ' + (p + 1), '', () => { at = i; drawAll(); if (playing && !playing.whole) again(); }, 'part' + (i === at ? ' on' : ''))),
    ...(room ? [put('كرّره', 'الجزء نفسه مرة أخرى', () => it.order[at]), put('انسخه وغيّر فيه', '', () => add(structuredClone(part()))), put('+ جزء جديد', 'لحن جديد تغيّر فيه ما تشاء', () => add(compose(it.scale === 'all' ? 'bright' : it.scale)))] : []),
    ...(it.order.length > 1 ? [button('احذفه', '', () => {
      const [p] = it.order.splice(at, 1);
      if (!it.order.includes(p)) { it.parts.splice(p, 1); it.order = it.order.map(o => o > p ? o - 1 : o); }
      at = Math.max(0, at - 1); changed(); again();
    })] : []));
}
function drawWhere() {
  $('where').replaceChildren(...VOICES.map(([name, , c], v) => { const b = button(name, '', () => { voice = v; drawWhere(); drawMap(); }, v === voice ? 'on' : ''); b.style.borderColor = css(c); return b; }),
    make('small', { textContent: 'انقر لتضع نغمة، واسحب لتطيلها. وانقر عليها لتحذفها.' }));
}
function mood(to) {                                                             /* the same tune in another mood: every note keeps its step of the scale */
  const a = scale(), b = SCALES[to][1];
  for (const p of it.parts) for (let v = 0; v < 3; v++) for (const n of p[v]) {
    const up = n.p - VOICES[v][1], i = a.indexOf((up % 12 + 12) % 12);
    if (a.length === b.length && i >= 0) n.p = VOICES[v][1] + 12 * Math.floor(up / 12) + b[i];
    else if (to !== 'all') { it.scale = to; n.p = pitch(v, rowOf(v, n.p)); }
  }
  it.scale = to;
}
let shown;
function draw() {
  at = Math.min(at, it.order.length - 1);
  if (shown !== it) { shown = it; again(); }
  $('name').value = it.title; $('remove').hidden = !it.key;
  $('tune').replaceChildren(make('h2', { textContent: 'اللحن كله' }),
    slider('السرعة', 80, 220, 2, it.bpm, v => { it.bpm = v; again(); }), choice('المزاج', Object.entries(SCALES).map(([k, [t]]) => [k, t]), it.scale, v => { mood(v); again(); }),
    slider('الطبقة', -7, 7, 1, it.shift, v => { it.shift = v; again(); }, v => v ? (v > 0 ? 'أعلى ' : 'أخفض ') + Math.abs(v) : 'كما هي'),
    make('h2', { textContent: 'الأصوات' }), ...[0, 1].map(i => choice(VOICES[i][0], SOUNDS.map((s, k) => [k, s[0]]), it.sounds[i], v => { it.sounds[i] = +v; again(); })),
    ...VOICES.map(([name], v) => slider('علو ' + name, 0, 15, 1, it.loud[v], x => { it.loud[v] = x; again(); })),
    make('h2', { textContent: 'أين يُعزف؟' }), make('small', { textContent: 'اختره لملعبك في صفحة الملاعب: الموسيقى أثناء اللعب.' }));
  drawWhere(); drawParts(); drawMap(); buttons();
}
$('match').onclick = async () => {
  if (await save() && await file('stadium', 'studio', '', `key = studio\ntitle = Studio\nbase = 0\nmusic = ${it.key}\n`)) { if (playing) stop(); tryMatch({ rival: $('rival').value, stadium: 'studio' }); }
};
page = { kind: 'song', draw, light: drawMap, write: () => file('song', it.key, '', writeSong(it)), own: () => [], fresh: () => newSong(...READY[0]), freshPath: 'r0' };
$('originals').append(...READY.map((r, i) => starter(r[0], 'r' + i, () => newSong(...r))), starter('+ من الصفر', 'r9', empty));
gameLibrary(true);
open();
