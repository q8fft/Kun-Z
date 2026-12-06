/* tune.js - the workshop: any of the game's own tunes and sounds opened, seen while it plays, and changed (engine/tune.h).
 *
 * The engine reads the original from the player's cartridge into items - every event of every track, the voices, envelopes
 * and drum kit - and tells what playing it does (POST /score): every event each track reads, frame by frame, and what each
 * channel of the chip sounds. Nothing here imitates the sound: what is drawn and heard is the game's own driver.
 * A copy is { key, title, kind: 'song' | 'sound', base: 'game-XX', ops: [[verb, item, text, tag?]] }: the original's name and
 * the changes, kept as a .tune beside the songs or sounds. The game's data stays in the cartridge. */
'use strict';
const FPS = 60.0988, W = 1024, TOP = 22, CH = ['#f2a33a', '#4aa8f0', '#6fd16a', '#e46aa8'];
const LANE_NAMES = ['النغمة الأولى', 'النغمة الثانية', 'الباص', 'الطبول'];
const NOTE_LETTERS = ['C', 'C#', 'D', 'D#', 'E', 'F', 'F#', 'G', 'G#', 'A', 'A#', 'B'];                  /* in English */
const NOTE_NAMES = ['دو', 'دو#', 'ري', 'ري#', 'مي', 'فا', 'فا#', 'صول', 'صول#', 'لا', 'لا#', 'سي'];
let it = null, score = null, baseText = {}, past = [], last = '', sel = null, view = { from: 0, frames: 900 }, files = [];
let ears = null, playing = null, latest = 0, asked = 0, soon = 0, repanel = false;
let chosen = [], mode = 'one', clip = null, drag = null, stale = false, later = [], made = new Map(), aliasFrom = {}, rekey = [];

/* ---- a copy's file ---- */

const tuneText = t => [`key = ${t.key}`, `title = ${plain(t.title, 60)}`, `kind = ${t.kind}`, `base = ${t.base}`, '[changes]',
  ...t.ops.filter(o => o[0] === 'new'), ...t.ops.filter(o => o[0] !== 'new')].map(o => typeof o === 'string' ? o : o.slice(0, 3).join(' ')).join('\n') + '\n';
function readTune(text) {
  const t = { key: '', title: '', kind: 'song', base: '', ops: [] };
  let changes = false;
  for (const line of text.split(/\r?\n/)) {
    if (changes) {
      const m = line.match(/^(\S+) (\S+) ?(.*)$/), tag = m && /^(before|after)$/.test(m[1]) && { len: 'len', volume: 'vol' }[m[3].split(' ')[0]];
      if (m) t.ops.push(tag ? [m[1], m[2], m[3], tag] : [m[1], m[2], m[3]]);
      continue;
    }
    if (line.trim() === '[changes]') { changes = true; continue; }
    const m = line.match(/^\s*(\w+)\s*=\s*(.*?)\s*$/);
    if (m && m[1] in t) t[m[1]] = m[2];
  }
  return t;
}

/* ---- what the engine says ---- */

async function scoreOf(body) {
  try { return await (await fetch('/score', { method: 'POST', body })).json(); } catch { return { error: 'gone' }; }
}
const edited = () => it.ops.length > 0;
async function refresh() {
  const mine = ++asked, s = await scoreOf(edited() ? tuneText({ ...it, key: it.key || 'workshop' }) : it.base);
  if (mine !== asked) return;
  if (s.error) {                                                                /* the change the engine refuses is taken back */
    say(s.error === 'gone' ? 'المحرك لا يجيب' : 'لا يقبل المحرك هذا التغيير', true);
    if (past.length) { it.ops = JSON.parse(past.pop()); last = JSON.stringify(it.ops); }
    stale = false; later = [];
    if (s.error !== 'gone') { repanel = true; refresh(); }
    return;
  }
  take(s);
  if (playing) again();
}
function take(s) {
  score = s;
  s.byId = {}; s.at = {}; s.lanes = []; s.tracks = [[], [], [], [], [], [], [], []]; s.notes = [[], [], [], [], [], [], [], []]; s.seen = {};
  s.items.forEach((i, k) => { s.byId[i.id] = i; s.at[i.id] = k; });
  s.events = s.events.map(([f, x, id, n, l, v], i) => ({ f, x, id, n, l, v, i }));
  for (const e of s.events) { s.tracks[e.x].push(e); (s.seen[e.id] ??= []).push(e); }
  for (const list of s.tracks) { let n = 0; for (const e of list) if (!CONTROL.test(s.byId[e.id]?.t ?? '')) e.R = ++n; }     /* as the engine counts plays (own X R) */
  const end = s.frames;
  for (let x = 0; x < 8; x++) {
    const list = s.tracks[x];
    if (!list.length) continue;
    s.lanes.push(x);
    let pitch = null;
    for (let k = 0; k < list.length; k++) {                                      /* what sounds from one read to the next */
      const e = list[k], word = text(e.id).split(' ')[0];
      if (x >= 4 && word === 'pitch') pitch = e;
      if (x < 4 ? word !== 'note' && word !== 'rest' : word !== 'wait') continue;
      const next = list.slice(k + 1).find(o => o.f > e.f && (x < 4 ? /^(note|rest)/.test(text(o.id)) : /^wait/.test(text(o.id))));
      s.notes[x].push({ e, from: e.f, to: next ? next.f : end, rest: word === 'rest', n: e.n, id: x < 4 ? e.id : pitch?.id ?? e.id, wait: x < 4 ? null : e.id, pe: x < 4 ? null : pitch });
    }
  }
  s.chipAt = [0, 1, 2, 3].map(() => new Int16Array(2 * (end + 1)));
  const now = [[0, 0], [0, 0], [0, 0], [0, 0]];
  let k = 0;
  for (let f = 0; f <= end; f++) {
    for (; k < s.chip.length && s.chip[k][0] <= f; k++) now[s.chip[k][1]] = [s.chip[k][2], s.chip[k][3]];
    for (let c = 0; c < 4; c++) { s.chipAt[c][2 * f] = now[c][0]; s.chipAt[c][2 * f + 1] = now[c][1]; }
  }
  made = new Map(); stale = false;
  const key = c => { const r = rekey.find(([x, k, f]) => x === c.x && k === c.key && f === c.f); return r ? { ...c, key: r[3] } : c; };
  chosen = chosen.map(key);
  if (sel) { const k = key({ x: sel.x, key: sel.e.id, f: sel.e.f }); sel.e = { ...sel.e, id: k.key }; }
  rekey = [];
  chosen = chosen.map(c => { const n = refind(c); return n && { x: c.x, key: n.e.id, f: n.from }; }).filter(Boolean);
  if (sel) {                                                                    /* the same play, where it is now */
    const n = refind({ x: sel.x, key: sel.e.id, f: sel.e.f });
    sel = n ? selOf(sel.x, n) : null;
  }
  if (!edited()) baseText = Object.fromEntries(s.items.map(i => [i.id, i.t]));
  draw();
  if (repanel) { repanel = false; drawPanel(); }
  const next = later.shift();
  if (next) next();
}
/* A play chosen before the engine answered: the span of the same event (by the item that times it), nearest in time. */
function refind(c) {
  const by = k => score.notes[c.x]?.filter(n => n.e.id === k).reduce((b, n) => !b || Math.abs(n.from - c.f) < Math.abs(b.from - c.f) ? n : b, null);
  for (let k = c.key, i = 0; k && i < 64; k = aliasFrom[k], i++) { const n = by(k); if (n) return n; }     /* a play of its own taken back: its item */
  return score.notes[c.x]?.find(n => n.from === c.f) ?? null;                                             /* or what plays then */
}
const selOf = (x, n) => ({ id: n.id, e: n.e, x, wait: n.wait, pe: n.pe });
const text = id => pending(id) ?? score?.byId[id]?.t ?? score?.byId[aliasFrom[id]]?.t ?? '';                     /* a change not yet heard back counts already */
const CONTROL = /^(loop|loop2|jump|call|return|repeat)\b/;
function pending(id) {
  if (!it) return undefined;
  if (/^i\d+$/.test(id)) return inserts()[+id.slice(1) - 1]?.[2];
  if (/^n\d+$/.test(id)) return it.ops.find(o => o[0] === 'new' && o[1] === id)?.[2];
  return it.ops.find(o => o[0] === 'set' && o[1] === id)?.[2];
}
const words = id => text(id).split(' ');
const channel = x => x & 3;

/* ---- names a person can read ---- */

const music = () => score?.music;
function noteName(x, n) {
  if (channel(x) === 3) return x < 4 ? 'طبل ' + (n + 1) : 'ضجيج ' + (n & 15);
  const i = (x < 4 ? n : n & 0x3F) + 9 - (channel(x) === 2 ? 12 : 0);
  return (ENGLISH ? NOTE_LETTERS : NOTE_NAMES)[((i % 12) + 12) % 12] + (ENGLISH ? '' : ' ') + Math.floor(i / 12 + 1);
}
const DESCRIBE = {
  len: a => `طول النغمات بعده: ${a[0]}`, wait: a => `يبقى ${a[0]} إطارًا`, rest: () => 'صمت', note: (a, x) => 'نغمة ' + noteName(x, +a[0]) + (a[1] & 128 ? ' موصولة' : a[1] & 64 ? ' قصيرة' : '') + (a[1] & 32 ? ' منبورة' : ''),
  pitch: (a, x) => 'طبقة ' + noteName(x, +a[0] + 64), volume: a => `العلو ${a[0]}`, addvolume: a => `العلو يتغير ${a[0]}`, setnote: a => `الطبقة ${a[0]}`, addnote: a => `الطبقة تتغير ${a[0]}`,
  fine: a => `ضبط دقيق ${a[0]}`, slide: a => `انزلاق ${a[0]}`, accent: a => `قوة النبر ${a[0]}`, gate: a => `مدة الصوت في النغمة ${Math.round(a[0] / 2.56)}٪`, gatecap: a => `حد النغمة القصيرة ${a[0]}`,
  keyon: () => 'يبدأ الصوت', keyoff: () => 'يسكت الصوت', tempo: a => `السرعة ${a[0]}`, instrument: () => 'الآلة', loop: a => `يكرر ما قبله ${a[0]} مرات`, loop2: a => `يكرر ما قبله ${a[0]} مرات`,
  jump: () => 'يقفز (يعود من هنا)', call: () => 'يعزف جزءًا مشتركًا', return: () => 'يرجع من الجزء المشترك', end: () => 'النهاية', sweep: a => `انزلاق الآلة ${a[0]}`, pause: () => 'إيقاف',
  tie: () => 'يصل النغمات', untie: () => 'يفصل النغمات', transpose: a => `ينقل الطبقة ${a[0]}`, request: a => `يطلب ${a[0]}`, repeat: a => `يكرر الحدث التالي ${a[0]} مرات`,
  vibrato: a => `اهتزاز: بعد ${a[0]}، سرعته ${a[1]}، عمقه ${a[2]}`, vibratoon: () => 'الاهتزاز يعمل', vibratooff: () => 'الاهتزاز يتوقف', stop: () => 'نهاية',
  voice: () => 'آلة', envelope: () => 'غلاف الصوت', drums: () => 'الطبول', header: () => 'البداية',
};
function describe(id, x) {
  const [w, ...a] = words(id);
  return (DESCRIBE[w] ?? (() => w))(a.map(v => (/^-?\d+$/.test(v) ? +v : v)), x ?? 0);
}
/* What can be changed in an event, by the number's place among its words. */
const FIELDS = {
  len: [['الطول (نبضات)', 1, 63]], wait: [['الإطارات', 1, 63]], note: [['الطبقة', 0, 63]], pitch: [['الطبقة', 0, 127]], volume: [['العلو', 0, 255]], addvolume: [['التغيير', -128, 127]],
  setnote: [['الطبقة', 0, 63]], addnote: [['التغيير', -128, 127]], fine: [['الضبط', 0, 255]], slide: [['الخطوة', -128, 127]], accent: [['القوة', 0, 255]], gate: [['المدة من 256', 0, 255]],
  gatecap: [['الحد', 0, 63]], tempo: [['السرعة', 1, 255]], loop: [['المرات', 1, 64]], loop2: [['المرات', 1, 64]], sweep: [['القيمة', 0, 255]], transpose: [['النقل', -48, 48]],
  repeat: [['المرات', 1, 64]], vibrato: [['يبدأ بعد', 0, 255], ['السرعة', 0, 127], ['العمق', 0, 255]],
};
const setWord = (id, k, v) => { const w = words(id); w[k] = String(v); return w.join(' '); };

/* ---- changes ---- */

const inserts = () => it.ops.filter(o => o[0] === 'before' || o[0] === 'after');
const setText = (id, t) => { id = target(id); if (id) putText(id, t); };
function putText(id, t) {
  if (/^i\d+$/.test(id)) inserts()[+id.slice(1) - 1][2] = t;
  else if (/^n\d+$/.test(id)) it.ops.find(o => o[0] === 'new' && o[1] === id)[2] = t;
  else {
    const k = it.ops.findIndex(o => o[0] === 'set' && o[1] === id);
    if (t === baseText[id]) { if (k >= 0) it.ops.splice(k, 1); }
    else if (k >= 0) it.ops[k][2] = t; else it.ops.push(['set', id, t]);
  }
}
const takeAway = id => { id = target(id); if (id) drop(id); };
function drop(id) {                                                             /* events put in are never taken off the list: what follows names them by number */
  it.ops = it.ops.filter(o => !(o[0] === 'set' && o[1] === id)); it.ops.push(['del', id]);
}
function changed(redraw) {
  const now = JSON.stringify(it.ops);
  if (now === last) { if (redraw !== false) draw(); return; }
  stale = true;
  past.push(last); if (past.length > 300) past.shift();
  last = now; dirty = true;
  if (redraw !== false) repanel = true;
  if (!it.key && !it.title.startsWith(T('نسختي من'))) { it.title = T('نسختي من ') + it.title; $('name').value = it.title; }
  clearTimeout(soon); soon = setTimeout(refresh, redraw === false ? 140 : 0);
}
const drawAll = () => { repanel = true; if (JSON.stringify(it.ops) === last && score) { clearTimeout(soon); refresh(); } };     /* a slider let go */
function undo() { const t = past.pop(); if (t === undefined) return; it.ops = t ? JSON.parse(t) : []; last = t; repanel = true; stale = true; later = []; refresh(); }

/* A note's own length or volume: the setting before it, and back to what it was after it. */
function own(id, word, tag, value, was) { id = target(id); if (id) pair(id, word, tag, value, was); }
function pair(id, word, tag, value, was) {
  const b = it.ops.find(o => o[0] === 'before' && o[1] === id && o[3] === tag), a = it.ops.find(o => o[0] === 'after' && o[1] === id && o[3] === tag);
  if (b && a) { b[2] = `${word} ${value}`; a[2] = `${word} ${was}`; }
  else if (value !== was) it.ops.push(['before', id, `${word} ${value}`, tag], ['after', id, `${word} ${was}`, tag]);
}

/* ---- one play or all of them ----
 * A note in a part that repeats, or that several places call, is one item played many times. 'one': what is changed is
 * the play chosen: the engine first makes it an item of its own (own X R pN: it unrolls the loop, call or repeat around
 * it, the rest playing as before); 'all': the item itself, in every place it plays. */
const repeated = id => (score?.byId[id]?.r ?? 1) > 1;
function playItem(e) {                                                          /* the item to change for this play */
  if (made.has(e.i)) return made.get(e.i);
  let id = e.id;
  if (mode === 'one' && repeated(id)) {
    if (stale) throw new Error('wait');
    let n = 0;
    for (const o of it.ops) if (o[0] === 'own') n = Math.max(n, +o[2].split(' ')[1].slice(1));
    const a = 'p' + (n + 1);
    it.ops.push(['own', String(e.x), `${e.R} ${a}`]);
    aliasFrom[a] = id; rekey.push([e.x, e.id, e.f, a]); id = a;
  }
  made.set(e.i, id);
  return id;
}
function target(id) {                                                         /* the panel's change goes to the chosen play's own */
  if (!sel) return id;
  const e = sel.x < 4 ? (id === sel.id || id === sel.e.id ? sel.e : null)
    : id === sel.id || id === sel.pe?.id ? sel.pe : id === sel.wait || id === sel.e.id ? sel.e : null;
  if (!e) return id;
  const pitchItem = sel.x < 4 || e === sel.pe;
  try { const n = playItem(e); if (pitchItem) sel.id = n; else sel.wait = n; return n; } catch { say('لحظة: المحرك يعيد الحساب'); return null; }
}
/* A change of several steps, all or nothing; asked again when the engine has answered if it needs the picture as it is. */
function edit(fn, fresh) {
  if (stale && fresh) { if (later.length < 8) later.push(() => edit(fn, fresh)); return; }
  const was = JSON.stringify(it.ops), memo = new Map(made);
  try { fn(); }
  catch (err) {
    it.ops = JSON.parse(was); made = memo;
    if (err.message === 'wait') { if (later.length < 8) later.push(() => edit(fn, fresh)); }
    else say(err.message, true);
    return;
  }
  changed();
}

/* ---- time: a track is a row of spans, notes and rests (a sound's: what sounds from one wait to the next) ---- */

const sounding = (x, n) => x >= 4 || !n.rest;
const lengthOf = (x, n) => x < 4 ? n.e.l : +words(n.wait)[1];                   /* ticks of the driver, or frames */
const perUnit = (x, n) => (n.to - n.from) / Math.max(1, lengthOf(x, n));
const MAXLEN = 63;
function head(id) { const k = inserts().findIndex(o => o[0] === 'before' && o[1] === id); return k < 0 ? id : head('i' + (k + 1)); }
const wasLen = (id, n) => +(ownWas(id, 'len') ?? n.e.l);                       /* the length the track had there before */
function setLength(x, n, L) {
  const id = playItem(n.e);
  if (x >= 4) { if (L < 1) throw new Error(T('لا يقصر عن إطار')); putText(id, `wait ${Math.min(MAXLEN, L)}`); return; }
  if (L <= 0) { if (!n.rest) throw new Error(T('لا تقصر النغمة عن نبضة')); drop(id); return; }
  pair(id, 'len', 'len', Math.min(MAXLEN, L), wasLen(id, n));
}
function restAfter(x, n, L) {                                                   /* a rest of L after this span */
  if (x >= 4) throw new Error(T('للأصوات: غيّر انتظارها'));
  const id = playItem(n.e);
  it.ops.push(['after', id, 'rest']);
  pair('i' + inserts().length, 'len', 'len', Math.min(MAXLEN, L), wasLen(id, n));
}
function restBefore(x, n, L) {
  if (x >= 4) throw new Error(T('للأصوات: غيّر انتظارها'));
  const id = playItem(n.e);
  it.ops.push(['before', head(id), 'rest']);
  pair('i' + inserts().length, 'len', 'len', Math.min(MAXLEN, L), wasLen(id, n));
}
/* How far a block of spans [i0, i1] of track x can move: [left, right] in units. */
function room(x, i0, i1) {
  const list = score.notes[x], prev = list[i0 - 1], next = list[i1 + 1];
  const give = n => !n ? 0 : x < 4 && n.rest ? lengthOf(x, n) : lengthOf(x, n) - 1;      /* what a neighbour can lend */
  const take = n => !n ? MAXLEN : x < 4 && !n.rest ? MAXLEN : MAXLEN - lengthOf(x, n);   /* what it can take */
  return [Math.min(give(prev), take(next)), Math.min(next ? give(next) : MAXLEN, prev || x < 4 ? take(prev) : 0)];
}
function moveBlock(x, i0, i1, d) {
  const list = score.notes[x], prev = list[i0 - 1], next = list[i1 + 1];
  for (const n of [prev, list[i0], list[i1], next]) if (n) playItem(n.e);     /* every own before anything is put in */
  if (d > 0) {
    if (!prev) restBefore(x, list[i0], d);
    else if (x < 4 && !prev.rest) restAfter(x, prev, d);
    else setLength(x, prev, lengthOf(x, prev) + d);
    if (next) setLength(x, next, lengthOf(x, next) - d);
  } else if (d < 0) {
    setLength(x, prev, lengthOf(x, prev) + d);
    if (next && (x >= 4 || next.rest)) setLength(x, next, lengthOf(x, next) - d);
    else if (next || x < 4) restAfter(x, list[i1], -d);
  }
}
function resize(x, i, d) {
  const list = score.notes[x], n = list[i], next = list[i + 1];
  const L = lengthOf(x, n);
  d = Math.max(1 - L, Math.min(MAXLEN - L, d));
  if (d > 0) {                                          /* longer: what follows gives way, as under a paste; the end stays */
    const cover = [];
    let left = d;
    for (let j = i + 1; j < list.length && left > 0; j++) { const u = Math.min(lengthOf(x, list[j]), left); cover.push([list[j], u]); left -= u; }
    d -= left;
    if (!d) throw new Error(T('لا مكان لتطول أكثر'));
    for (const m of [n, ...cover.map(c => c[0])]) playItem(m.e);
    setLength(x, n, L + d);
    for (const [m, used] of cover) used >= lengthOf(x, m) ? drop(playItem(m.e)) : setLength(x, m, lengthOf(x, m) - used);
    return;
  }
  for (const m of [n, next]) if (m) playItem(m.e);
  if (d < 0 && next && !(x < 4 && !next.rest)) d = Math.max(d, lengthOf(x, next) - MAXLEN);
  if (!d) return;
  setLength(x, n, L + d);
  if (d < 0 && next && (x >= 4 || next.rest)) setLength(x, next, lengthOf(x, next) - d);
  else if (d < 0 && x < 4) restAfter(x, n, -d);
}

/* ---- the chosen plays ---- */

const keyOf = (x, n) => ({ x, key: n.e.id, f: n.from });
const isChosen = (x, n) => chosen.some(c => c.x === x && c.key === n.e.id && c.f === n.from);
function chosenSpans() { return chosen.map(c => ({ x: c.x, n: refind(c) })).filter(c => c.n); }
function blocks() {                                                             /* per track: the first and last chosen span */
  const out = {};
  for (const { x, n } of chosenSpans()) {
    const i = score.notes[x].indexOf(n);
    out[x] = out[x] ? [Math.min(out[x][0], i), Math.max(out[x][1], i)] : [i, i];
  }
  return Object.entries(out).map(([x, [a, b]]) => [+x, a, b]);
}
function choose(list, primary) {
  chosen = list.map(([x, n]) => keyOf(x, n));
  const p = primary ?? list[0];
  sel = p ? selOf(p[0], p[1]) : null;
  drawPanel(); draw();
}
function maxPitch(x, n) { return x >= 4 ? 127 : channel(x) === 3 && music() ? kitSize(x, n.e) - 1 : 63; }
function shiftPitch(d) {
  edit(() => {
    /* a sound's pitch holds from its command on (and slides move it): a step chosen without the others under that
       command is raised just before its wait and lowered back just after, by the driver's own addnote (exact whatever
       the register holds) */
    const alone = ({ x, n }) => x >= 4 && (!n.pe || score.notes[x].some(m => m.pe === n.pe && !isChosen(x, m)));
    const list = chosenSpans().filter(c => sounding(c.x, c.n)).map(c => ({ ...c, alone: alone(c) }));
    const ids = list.map(c => [c, playItem(c.x < 4 || c.alone ? c.n.e : c.n.pe)]), done = new Set();
    for (const [{ x, n, alone: own1 }, id] of ids) {
      if (done.has(id)) continue;
      if (own1) {
        done.add(id);
        const by = +(ownValue(id, 'pitch') ?? 0), base = n.n - by, to = Math.max(0x40, Math.min(0xBF, base + by + d)) - base;
        pair(id, 'addnote', 'pitch', to, -to);
        continue;
      }
      done.add(id);
      const w = words(id);
      if (w[0] !== 'note' && w[0] !== 'pitch') continue;
      w[1] = String(Math.max(0, Math.min(maxPitch(x, n), +w[1] + d)));
      putText(id, w.join(' '));
    }
  });
}
function shiftTime(d) {
  if (!d) return;
  edit(() => {
    const bs = blocks();
    for (const [x, a, b] of bs) { const [l, r] = room(x, a, b); d = Math.max(-l, Math.min(r, d)); }
    if (!d) throw new Error(T('لا مكان لتتحرك أكثر'));
    for (const [x, a, b] of bs) moveBlock(x, a, b, d);
  }, true);
}
function stretch(d) {
  if (!d || !sel) return;
  const n = refind({ x: sel.x, key: sel.e.id, f: sel.e.f });
  if (n) edit(() => resize(sel.x, score.notes[sel.x].indexOf(n), d), true);
}
function silence() {
  edit(() => {
    const list = chosenSpans().filter(c => c.x < 4 && !c.n.rest), ids = list.map(c => playItem(c.n.e));
    if (!list.length) throw new Error(T('اختر نغمات لتصير صمتًا'));
    for (const id of ids) putText(id, 'rest');
  });
}
function copy() {
  const out = {};
  for (const [x, a, b] of blocks()) {
    if (x >= 4) continue;
    out[x] = score.notes[x].slice(a, b + 1).map(n => ({ t: !n.rest && isChosen(x, n) ? text(n.id) : 'rest', L: lengthOf(x, n) }));
  }
  if (!Object.keys(out).length) { say('اختر نغمات لتنسخها'); return false; }
  clip = out;
  const n = Object.values(out).reduce((a, l) => a + l.filter(i => i.t !== 'rest').length, 0);
  say(T(n === 1 ? 'نُسخت نغمة' : n === 2 ? 'نُسخت نغمتان' : n <= 10 ? `نُسخت ${n} نغمات` : `نُسخت ${n} نغمة`));
  return true;
}
/* Paste over what is there: the copied notes from the chosen play on, and what they cover gives way. */
function paste() {
  if (!clip) { say('انسخ نغمات أولًا'); return; }
  if (!sel) { say('اختر أين تلصق'); return; }
  edit(() => {
    const tracks = Object.keys(clip).map(Number), one = tracks.length === 1, at = sel.e.f, jobs = [];
    for (const cx of tracks) {
      const x = one ? sel.x : cx;
      if (x >= 4 || !score.notes[x]) continue;
      const list = score.notes[x], i = list.findIndex(n => n.to > at);
      if (i < 0) continue;
      const S = clip[cx].reduce((a, c) => a + c.L, 0), cover = [];
      for (let j = i, acc = 0; j < list.length && acc < S; j++) { cover.push([list[j], Math.min(lengthOf(x, list[j]), S - acc)]); acc += lengthOf(x, list[j]); }
      for (const [n] of cover) playItem(n.e);
      jobs.push([x, list[i], cover, clip[cx]]);
    }
    for (const [x, first, cover, notes] of jobs) {
      const h = head(playItem(first.e)), was = wasLen(playItem(first.e), first);
      for (const c of notes) { it.ops.push(['before', h, c.t]); pair('i' + inserts().length, 'len', 'len', c.L, was); }
      for (const [n, used] of cover) used >= lengthOf(x, n) ? drop(playItem(n.e)) : setLength(x, n, lengthOf(x, n) - used);
    }
    if (!jobs.length) throw new Error(T('لا يُلصق هنا'));
  }, true);
}
const ownValue = (id, tag) => it.ops.find(o => o[0] === 'before' && o[1] === id && o[3] === tag)?.[2].split(' ')[1];
const ownWas = (id, tag) => it.ops.find(o => o[0] === 'after' && o[1] === id && o[3] === tag)?.[2].split(' ')[1];

/* ---- the picture ---- */

const pitchOf = (x, n) => channel(x) === 3 ? (x < 4 ? n : 15 - (n & 15)) : (x < 4 ? n : n & 0x3F) + (channel(x) === 2 ? -12 : 0);
const chipPitch = (c, p) => c === 3 ? 15 - (p & 15) : 12 * Math.log2(1789773 / (c === 2 ? 32 : 16) / (p + 1) / 440) + 69 - 33;
function range(x) {
  const ps = score.notes[x].filter(n => !n.rest).map(n => pitchOf(x, n.n));
  if (!ps.length) return [0, 12];
  let lo = Math.min(...ps) - 2, hi = Math.max(...ps) + 3;
  if (x === focus() && hi - lo < 14) { const m = (lo + hi) / 2; lo = Math.floor(m - 7); hi = lo + 14; }
  return [lo, hi];
}
const scale = () => W / view.frames, X = f => (f - view.from) * scale();
const focus = () => sel?.x ?? score?.lanes[0];
const BIG = 300, SMALL = 62;
function lanes() {                                                              /* the chosen track tall, with its notes' names */
  let y = TOP;
  return score.lanes.map(x => {
    const h = score.lanes.length === 1 || x === focus() ? BIG : SMALL, [lo, hi] = range(x), y0 = y;
    y += h;
    return { x, y0, h, lo, hi, py: p => y0 + h - 8 - (p - lo) / (hi - lo) * (h - 16), at: py => lo + (y0 + h - 8 - py) / (h - 16) * (hi - lo), step: (h - 16) / (hi - lo) };
  });
}
const noteH = L => Math.max(4, Math.min(12, L.step - 1));
/* Where a span is drawn, moved as the hand moves it now. */
function box(L, n) {
  const x = L.x;
  let from = n.from, to = n.to, p = sounding(x, n) ? pitchOf(x, n.n) : null;
  if (drag && drag.on && isChosen(x, n)) {
    const u = perUnit(x, n) * drag.units;
    if (drag.kind === 'pitch' && p !== null) p += drag.units;
    if (drag.kind === 'move') from += u, to += u;
    if (drag.kind === 'size' && sel && n.e === sel.e) to += u;
  }
  return { x0: X(from) + 1, x1: X(to) - 1, y: p === null ? null : L.py(p), from, to };
}
function draw() {
  if (!score) return;
  const cv = $('map'), ls = lanes(), H = TOP + ls.reduce((a, l) => a + l.h, 0);
  if (cv.height !== H) cv.height = H;
  const g = cv.getContext('2d');
  g.fillStyle = '#16191d'; g.fillRect(0, 0, W, H);
  /* the whole of it above, and the part shown */
  g.fillStyle = '#262b33'; g.fillRect(0, 0, W, TOP - 4);
  const all = W / score.frames;
  for (const x of score.lanes) for (const n of score.notes[x]) if (!n.rest) { g.fillStyle = CH[channel(x)]; g.fillRect(n.from * all, 2 + 4 * score.lanes.indexOf(x), Math.max(1, (n.to - n.from) * all - 1), 3); }
  g.strokeStyle = '#fff'; g.lineWidth = 1; g.strokeRect(view.from * all + .5, .5, view.frames * all, TOP - 5);
  const back = loopFrom();
  if (back !== null) { g.fillStyle = '#ffd54a'; g.fillRect(back * all, 0, 2, TOP - 4); }
  for (const L of ls) {
    const { x, y0, h, lo, hi } = L, c = channel(x), big = h === BIG;
    g.fillStyle = big ? '#1d2228' : '#1a1e23'; g.fillRect(0, y0, W, h);
    g.fillStyle = '#0d0f12'; g.fillRect(0, y0, W, 1);
    if (big && !(c === 3 && x >= 4)) for (let p = Math.ceil(lo); p <= hi; p++) {         /* a line for every note, the C's brighter */
      const y = Math.round(L.py(p)), name = noteName(x, x < 4 ? p : p), cnote = /^(C|دو)\s?\d/.test(name) && !/#/.test(name);
      g.fillStyle = cnote ? '#39414b' : '#242a31'; g.fillRect(0, y, W, 1);
      if ((cnote || L.step >= 13) && (c !== 3)) { g.fillStyle = '#7d8793'; g.font = '10px Tahoma'; g.fillText(name, 3, y - 2); }
    }
    for (let s2 = Math.ceil(view.from / FPS); s2 * FPS < view.from + view.frames; s2++) { g.fillStyle = '#2e343c'; g.fillRect(X(s2 * FPS), y0, 1, h); }
    if (back !== null) { g.fillStyle = '#ffd54a55'; g.fillRect(X(back), y0, 2, h); }
    /* the notes as the tracks read them; one repeated elsewhere has a dotted edge */
    const nh = big ? noteH(L) : 4;
    for (const n of score.notes[x]) {
      if (n.to < view.from || n.from > view.from + view.frames || !sounding(x, n)) continue;
      const b = box(L, n), now = playing && n.from <= playing.at && playing.at < n.to, mine = isChosen(x, n);
      g.fillStyle = CH[c]; g.globalAlpha = now || mine ? 1 : .6;
      g.fillRect(b.x0, b.y - nh / 2, Math.max(2, b.x1 - b.x0), nh);
      g.globalAlpha = 1;
      if (big && repeated(x < 4 ? n.id : n.wait)) { g.setLineDash([2, 2]); g.strokeStyle = '#ffffff70'; g.lineWidth = 1; g.strokeRect(b.x0 + .5, b.y - nh / 2 + .5, Math.max(2, b.x1 - b.x0) - 1, nh - 1); g.setLineDash([]); }
      if (mine) { g.strokeStyle = '#fff'; g.lineWidth = 2; g.strokeRect(b.x0, b.y - nh / 2 - 1, Math.max(2, b.x1 - b.x0), nh + 2); }
      else if (sel && n.id === sel.id && x === sel.x) { g.strokeStyle = '#ffffff66'; g.lineWidth = 1; g.strokeRect(b.x0, b.y - nh / 2 - 1, Math.max(2, b.x1 - b.x0), nh + 2); }
      if (big && mine && sel && n.e === sel.e) { g.fillStyle = '#fff'; g.fillRect(b.x1 - 3, b.y - nh / 2, 3, nh); }
    }
    if (sel && sel.x === x && x < 4) {                                         /* a chosen rest */
      const n = refind({ x, key: sel.e.id, f: sel.e.f });
      if (n && n.rest) { g.strokeStyle = '#ffffffaa'; g.setLineDash([4, 3]); g.strokeRect(X(n.from) + 1, y0 + 4, Math.max(2, (n.to - n.from) * scale() - 2), h - 8); g.setLineDash([]); }
    }
    /* what the chip sounds: its pitch, thick where it is loud (envelopes, vibrato, slides) */
    const a = score.chipAt[c];
    g.strokeStyle = '#ffffffaa';
    for (let f = Math.max(0, Math.floor(view.from)); f < Math.min(score.frames, view.from + view.frames); f++) {
      const vol = a[2 * f];
      if (!vol) continue;
      g.lineWidth = .5 + vol / 8;
      const y = c === 3 ? L.py(lo + (hi - lo) * (15 - (a[2 * f + 1] & 15)) / 15) : L.py(chipPitch(c, a[2 * f + 1]));
      g.beginPath(); g.moveTo(X(f), y); g.lineTo(X(f + 1), y); g.stroke();
      g.fillStyle = CH[c] + '55'; g.fillRect(X(f), y0 + h - vol * (big ? 2 : 1), Math.max(1, scale()), vol * (big ? 2 : 1));
    }
    g.fillStyle = '#c9d1d9'; g.font = '13px Tahoma'; g.fillText(T(LANE_NAMES[c]) + (x >= 4 ? ' ·' : ''), W - 140, y0 + 15);
    if (playing) { const vol = a[2 * Math.min(score.frames, Math.floor(playing.at))]; g.fillStyle = CH[c]; g.fillRect(W - 10, y0 + h - vol * 4, 8, vol * 4); }
  }
  if (drag?.kind === 'band') { g.strokeStyle = '#ffd54a'; g.lineWidth = 1; g.setLineDash([4, 3]); g.strokeRect(Math.min(drag.x0, drag.x1), Math.min(drag.y0, drag.y1), Math.abs(drag.x1 - drag.x0), Math.abs(drag.y1 - drag.y0)); g.setLineDash([]); }
  if (playing) { g.fillStyle = '#fff'; g.fillRect(X(playing.at), TOP, 2, H - TOP); g.fillRect(playing.at * all, 0, 2, TOP - 4); }
  $('clock').textContent = (playing ? (playing.at / FPS).toFixed(1) + ' / ' : '') + (score.frames / FPS).toFixed(1) + T(' ثانية');
  $('mode').textContent = T(mode === 'one' ? 'يتغير الموضع المختار وحده' : 'يتغير في كل مواضعه');
}
const spread = s => { const l = s.lanes.filter(x => x < 4 && s.loop[x]).map(x => s.loop[x][1] - s.loop[x][0]); return l.length ? Math.max(...l) - Math.min(...l) : 0; };
let baseSpread = 0;
const loopFrom = () => { const l = score.loop.filter(Boolean); return l.length && music() ? Math.max(...l.map(p => p[0])) : null; };

/* ---- the hand: click to choose, drag a note up or down (pitch) or along (time), its right end (length), drag on the
   empty field to choose many; Shift or Ctrl adds or takes away; a double click on a rest puts a note there ---- */

function under(e) {
  const r = $('map').getBoundingClientRect(), px = (e.clientX - r.x) / r.width * W, py = (e.clientY - r.y) / r.height * $('map').height;
  return { px, py, f: view.from + px / scale() };
}
function hitAt(px, py) {
  const L = lanes().find(l => py >= l.y0 && py < l.y0 + l.h);
  if (!L) return null;
  const f = view.from + px / scale(), nh = L.h === BIG ? noteH(L) : 4, list = score.notes[L.x];
  const note = list.filter(n => sounding(L.x, n) && f >= n.from && f < n.to + 2 / scale()).find(n => Math.abs(L.py(pitchOf(L.x, n.n)) - py) <= Math.max(6, nh / 2 + 3) || L.h !== BIG);
  if (note) return { L, n: note, edge: X(note.to) - px < 7 && X(note.to) - X(note.from) > 10 };
  const rest = list.find(n => f >= n.from && f < n.to);
  return { L, n: null, rest };
}
const map = $('map');
map.onpointerdown = e => {
  if (!score || e.button) return;
  e.preventDefault();                                                          /* no text is chosen while dragging */
  const { px, py } = under(e);
  if (py < TOP) { view.from = Math.max(0, Math.min(score.frames - view.frames, px / W * score.frames - view.frames / 2)); draw(); return; }
  const hit = hitAt(px, py);
  if (!hit) return;
  map.setPointerCapture(e.pointerId);
  const { L, n } = hit;
  if (n) {
    if (e.shiftKey || e.ctrlKey) {
      if (isChosen(L.x, n)) chosen = chosen.filter(c => !(c.x === L.x && c.key === n.e.id && c.f === n.from));
      else chosen.push(keyOf(L.x, n));
      if (!sel || !chosen.some(c => c.x === sel.x && c.key === sel.e.id)) sel = chosen.length ? selOf(L.x, n) : null;
      drawPanel(); draw();
      return;
    }
    if (!isChosen(L.x, n)) chosen = [keyOf(L.x, n)];
    const was = sel?.x;
    sel = selOf(L.x, n);
    drag = { kind: hit.edge ? 'size' : 'grab', x0: px, y0: py, L, n, units: 0, on: false };
    if (was !== L.x) drag.L = lanes().find(l => l.x === L.x);
    drawPanel(); draw();
  } else drag = { kind: 'band', x0: px, y0: py, x1: px, y1: py, add: e.shiftKey || e.ctrlKey, keep: chosen.slice(), rest: hit.rest, L };
};
map.onpointermove = e => {
  if (!score) return;
  const { px, py } = under(e);
  if (!drag) { const h = py >= TOP && hitAt(px, py); map.style.cursor = h?.n ? (h.edge ? 'ew-resize' : 'grab') : 'crosshair'; return; }
  if (drag.kind === 'band') {
    drag.x1 = px; drag.y1 = py;
    const [fa, fb] = [Math.min(drag.x0, px), Math.max(drag.x0, px)].map(v => view.from + v / scale()), [ya, yb] = [Math.min(drag.y0, py), Math.max(drag.y0, py)];
    const inside = [];
    for (const L of lanes()) if (L.y0 + L.h > ya && L.y0 < yb)
      for (const n of score.notes[L.x]) if (sounding(L.x, n) && n.to > fa && n.from < fb) { const y = L.h === BIG ? L.py(pitchOf(L.x, n.n)) : L.y0 + L.h / 2; if (L.h !== BIG || (y >= ya - 4 && y <= yb + 4)) inside.push(keyOf(L.x, n)); }
    chosen = drag.add ? drag.keep.concat(inside.filter(k => !drag.keep.some(c => c.x === k.x && c.key === k.key && c.f === k.f))) : inside;
    draw();
    return;
  }
  const dx = px - drag.x0, dy = py - drag.y0;
  if (drag.kind === 'grab' && Math.hypot(dx, dy) > 5) drag.kind = Math.abs(dy) > Math.abs(dx) ? 'pitch' : 'move';
  if (drag.kind === 'pitch') drag.units = Math.round(-dy / Math.max(2, drag.L.step));
  if (drag.kind === 'move' || drag.kind === 'size') drag.units = Math.round(dx / scale() / Math.max(.1, perUnit(drag.L.x, drag.n)));
  drag.on = drag.units !== 0;
  draw();
};
map.onpointercancel = () => { if (drag?.kind === 'band') map.onpointerup(); else { drag = null; draw(); } };
map.onpointerup = () => {
  const d = drag;
  drag = null;
  if (!d) return;
  if (d.kind === 'band') {
    if (Math.hypot(d.x1 - d.x0, d.y1 - d.y0) < 4) {                          /* a click on the empty field: the rest there */
      chosen = d.add ? d.keep : [];
      if (d.rest && !d.add) sel = selOf(d.L.x, d.rest);
    } else { const f = chosen[0] && refind(chosen[0]); sel = f ? selOf(chosen[0].x, f) : null; }
    drawPanel(); draw();
    return;
  }
  if (!d.units) { draw(); return; }
  if (d.kind === 'pitch') shiftPitch(d.units);
  if (d.kind === 'move') shiftTime(d.units);
  if (d.kind === 'size') stretch(d.units);
  draw();
};
map.ondblclick = e => {
  const { px, py } = under(e), hit = hitAt(px, py);
  if (!hit || hit.n || !hit.rest || hit.L.x >= 4 || !hit.rest.rest) return;
  const p = Math.round(hit.L.at(py)), x = hit.L.x, n = hit.rest, N = channel(x) === 3 ? Math.max(0, Math.min(kitSize(x, n.e) - 1, p)) : Math.max(0, Math.min(63, p + (channel(x) === 2 ? 12 : 0)));
  edit(() => { const id = playItem(n.e); putText(id, `note ${N}`); });
  chosen = [keyOf(x, n)]; sel = selOf(x, n);
};
map.onwheel = e => {
  e.preventDefault();
  if (e.ctrlKey) { const f = under(e).f; view.frames = Math.max(60, Math.min(score.frames, view.frames * (e.deltaY > 0 ? 1.25 : .8))); view.from = Math.max(0, f - (f - view.from) * (e.deltaY > 0 ? 1.25 : .8)); }
  else view.from += (e.deltaY + e.deltaX) / 600 * view.frames;
  view.from = Math.max(0, Math.min(Math.max(0, score.frames - view.frames), view.from));
  draw();
};

/* ---- hearing it: the engine plays it piece by piece, the picture follows ---- */

const PIECE = 240, pause = ms => new Promise(done => setTimeout(done, ms));             /* frames: four seconds */
async function piece(body, query, from) {
  try {
    const r = await fetch(`/hear?seconds=1&from=${Math.round(from)}&frames=${PIECE}${query}`, { method: 'POST', body });
    if (!r.ok) return null;
    const pcm = new Int16Array(await r.arrayBuffer());
    if (!pcm.length) return null;
    const b = ears.createBuffer(1, pcm.length, 48000), d = b.getChannelData(0);
    pcm.forEach((v, i) => { d[i] = v / 32768; });
    return b;
  } catch { return null; }
}
async function play(from = 0, original = false) {
  ears ??= new AudioContext();
  const mine = ++latest;
  stopSound();
  const body = !original && edited() ? tuneText({ ...it, key: it.key || 'workshop' }) : it.base;
  const query = !original && edited() ? '&tune=1' : it.kind === 'sound' ? '&sound=1' : '';
  from = Math.max(0, Math.round(from));
  playing = { nodes: [], t0: null, from, at: from, original };
  buttons();
  for (let f = from, t = 0; ; f += PIECE) {
    const b = await piece(body, query, f);
    if (mine !== latest) return;
    if (!b) { if (f === from) say('لم يعزفه المحرك', true); break; }
    const node = ears.createBufferSource();
    node.buffer = b; node.connect(ears.destination);
    if (playing.t0 === null) t = playing.t0 = ears.currentTime + .03;
    node.start(Math.max(t, ears.currentTime));
    playing.nodes.push(node);
    t += b.duration;
    if (!music() && f + PIECE > score.frames + 30) { node.onended = () => { if (latest === mine) { playing = null; buttons(); draw(); } }; return; }
    while (t - ears.currentTime > 2) { await pause(200); if (mine !== latest) return; }
  }
}
function stopSound() { for (const n of playing?.nodes ?? []) n.stop(); playing = null; buttons(); }
function again() { if (playing && !playing.original) play(playing.at); }
function buttons() { $('play').textContent = T(playing && !playing.original ? 'أوقف' : 'اعزف'); $('first').textContent = T(playing?.original ? 'أوقف' : 'اسمع الأصل'); }
(function follow() {
  if (playing?.t0 != null && score) {
    let at = playing.from + Math.max(0, ears.currentTime - playing.t0) * FPS;
    const back = loopFrom();
    if (at >= score.frames && back !== null) at = back + (at - score.frames) % (score.frames - back);       /* it goes on from where it begins again */
    playing.at = at;
    if (at > view.from + view.frames * .9 || at < view.from) view.from = Math.max(0, Math.min(score.frames - view.frames, at - view.frames * .1));
    if (!document.hidden) draw();
  }
  requestAnimationFrame(follow);
})();
$('play').onclick = () => { if (playing && !playing.original) { latest++; stopSound(); draw(); } else play(view.from > 1 ? view.from : 0); };
$('here').onclick = () => { if (sel) play(sel.e.f); };
$('first').onclick = () => { if (playing?.original) { latest++; stopSound(); draw(); } else play(0, true); };
addEventListener('keydown', e => {
  if (e.target.matches('input, select, textarea') || !score) return;
  const k = e.code || (e.key === ' ' ? 'Space' : /^[a-z]$/i.test(e.key) ? 'Key' + e.key.toUpperCase() : e.key), ctrl = e.ctrlKey || e.metaKey, act = f => { e.preventDefault(); f(); };
  if (k === 'Space') act(() => $('play').click());
  else if (ctrl && k === 'KeyZ') act(undo);
  else if (ctrl && k === 'KeyC') act(copy);
  else if (ctrl && k === 'KeyX') act(() => { if (copy()) silence(); });
  else if (ctrl && k === 'KeyV') act(paste);
  else if (ctrl && k === 'KeyA') act(() => { const x = focus(); choose(score.notes[x].filter(n => sounding(x, n) && n.to > view.from && n.from < view.from + view.frames).map(n => [x, n])); });
  else if (k === 'Delete' || k === 'Backspace') act(silence);
  else if (k === 'Escape') act(() => { chosen = []; drawPanel(); draw(); });
  else if (!chosen.length) return;
  else if (k === 'ArrowUp' || k === 'ArrowDown') act(() => shiftPitch((k === 'ArrowUp' ? 1 : -1) * (e.shiftKey ? 12 : 1)));
  else if (k === 'ArrowLeft' || k === 'ArrowRight') act(() => shiftTime(k === 'ArrowRight' ? 1 : -1));
});
$('mode').onclick = () => { mode = mode === 'one' ? 'all' : 'one'; draw(); drawPanel(); };
$('cut').onclick = () => { if (copy()) silence(); };
$('copy-notes').onclick = copy;
$('paste').onclick = paste;
$('quiet').onclick = silence;

/* ---- the panel: what is chosen, and what shapes it ---- */

function kitSize(x, e) {                                                         /* drums in the kit the track read before this note */
  const inst = before(x, e.i + 1, /^instrument/), kit = inst && words(inst.id)[1].slice(1);
  return score.byId[kit]?.k === 'd' ? (words(kit).length - 1) / 3 : 64;
}
function step(d) {
  if (!score.notes[sel.x].some(n => n.e === sel.e)) {                             /* a command chosen in the list (a sound's pitch): itself */
    edit(() => {
      const id = playItem(sel.e), w = words(id);
      if (w[0] !== 'note' && w[0] !== 'pitch') return;
      w[1] = String(Math.max(0, Math.min(maxPitch(sel.x, { e: sel.e }), +w[1] + d)));
      putText(id, w.join(' '));
    });
    return;
  }
  if (!chosen.some(c => c.x === sel.x && c.key === sel.e.id)) chosen = [{ x: sel.x, key: sel.e.id, f: sel.e.f }];
  shiftPitch(d);
}
/* The last event of a kind a track read before the chosen one. */
const before = (x, i, re) => score.tracks[x].filter(e => e.i < i && re.test(text(e.id))).at(-1);
function fieldsOf(id, title, only) {                                            /* only: [label, highest] in place of the usual first field */
  const w = words(id), spec = only ? [[only[0], 0, only[1]]] : FIELDS[w[0]];
  if (!spec) return [];
  const nums = w.map((v, k) => [v, k]).filter(([v]) => /^-?\d+$/.test(v)).slice(0, spec.length);
  return [make('h3', { textContent: title ?? describe(id) }), ...spec.map(([name, lo, hi], k) => slider(name, lo, hi, 1, +nums[k][0], v => { setText(id, setWord(id, nums[k][1], v)); }, v => String(v)))];
}
function envelopeView(id, loud = 255) {                                         /* level over the frames of a note held 40 frames, as the driver steps it */
  const v = words(id).slice(1).map(Number), c = make('canvas', { width: 260, height: 70, className: 'curve' }), g = c.getContext('2d');
  let level = v[0], p = 3, left = v[4], hold = false, stepping = left === 0 ? v[3] : 0;
  g.fillStyle = '#1b1f24'; g.fillRect(0, 0, 260, 70);
  for (let f = 0; f < 64; f++) {
    if (f === 40) { level = Math.min(level, v[1]); stepping = v[2]; hold = false; }
    else if (f) {
      if (stepping) level = Math.max(0, Math.min(255, level + stepping));
      else if (!hold && p + 1 < v.length) { level = Math.max(0, Math.min(255, level + v[p])); if (--left <= 0) { p += 2; left = v[p + 1]; if (!left) { if (v[p]) stepping = v[p]; else hold = true; } } }
    }
    const h = ((level * (loud + 1)) >> 11) * 4;
    g.fillStyle = f < 40 ? '#6fd16a' : '#4a7a48'; g.fillRect(f * 4, 66 - h, 3, h);
  }
  return c;
}
function envelopeFields(id) {
  const v = words(id).slice(1).map(Number), put = () => { setText(id, 'envelope ' + v.join(' ')); };
  const out = [make('h3', { textContent: 'غلاف الصوت: كيف يعلو ويخفت' }), envelopeView(id), slider('يبدأ من', 0, 255, 1, v[0], x => { v[0] = x; putText(); }, String)];
  for (let p = 3; p + 1 < v.length; p += 2) {
    const k = p;
    if (v[k + 1]) out.push(slider('يتغير كل إطار', -128, 127, 1, v[k], x => { v[k] = x; putText(); }, String), slider('لمدة (إطارات)', 1, 255, 1, v[k + 1], x => { v[k + 1] = x; putText(); }, String));
    else out.push(slider('ثم يتغير كل إطار حتى حده', -128, 127, 1, v[k], x => { v[k] = x; putText(); }, x => x ? String(x) : 'يثبت'));
  }
  out.push(make('div', { className: 'row' }, button('+ مرحلة', 'مرحلة أخرى قبل الأخيرة', () => { v.splice(v.length - 2, 0, -1, 8); putText(); changed(); }),
    ...(v.length > 5 ? [button('− مرحلة', '', () => { v.splice(v.length - 4, 2); putText(); changed(); })] : [])));
  out.push(slider('عند تركه: لا يزيد عن', 0, 255, 1, v[1], x => { v[1] = x; putText(); }, String), slider('ثم يخفت كل إطار', -128, 127, 1, v[2], x => { v[2] = x; putText(); }, String));
  return out;
}
const DUTY = [['0', 'رفيع 12٪'], ['1', 'لامع 25٪'], ['2', 'ناعم 50٪'], ['3', 'لامع 75٪']];
function voiceFields(id, x) {
  const w = words(id), r0 = +w[2], env = w[1].startsWith('@') ? w[1].slice(1) : null;
  const out = [make('h3', { textContent: 'الآلة' + (shared(id) > 1 ? ` (تعزف بها ${shared(id)} مواضع)` : '') }),
    choice('لون الصوت', DUTY, String(r0 >> 6 & 3), v => { setText(id, setWord(id, 2, (r0 & 0x3F) | v << 6)); })];
  if (env && x < 4 && score.byId[env]) out.push(...envelopeFields(env));
  out.push(button('انسخ الآلة لهذا المسار وحده', 'تغيير النسخة لا يغيّر المواضع الأخرى', () => copyVoice(id)));
  return out;
}
const shared = id => score.items.filter(i => i.t.split(' ').includes('@' + id)).length;
function copyVoice(id) {                                                          /* a voice of its own (and its envelope) for the chosen track's instrument command */
  const inst = before(sel.x, sel.e.i + 1, /^instrument/);
  if (!inst) return;
  const n = k => 'n' + (it.ops.filter(o => o[0] === 'new').length + k), w = words(id);
  if (w[1].startsWith('@') && score.byId[w[1].slice(1)]?.k === 'n') { const e = n(1); it.ops.push(['new', e, text(w[1].slice(1))]); w[1] = '@' + e; }
  const v = n(1);
  it.ops.push(['new', v, w.join(' ')]);
  setText(inst.id, `instrument @${v}`);
  changed();
}
function drumFields(kit, d) {
  const w = words(kit), k = 1 + 3 * d;
  if (k + 2 >= w.length) return [];
  const noise = +w[k + 1], env = w[k].startsWith('@') ? w[k].slice(1) : null;
  return [make('h3', { textContent: `صوت الطبل ${d + 1}` }), slider('حدّته', 0, 15, 1, 15 - (noise & 15), v => { setText(kit, setWord(kit, k + 1, (noise & 0x80) | (15 - v))); }, String),
    tick('ضجيج قصير معدني', !!(noise & 0x80), v => { setText(kit, setWord(kit, k + 1, (noise & 0x0F) | (v ? 0x80 : 0))); }), ...(env && score.byId[env] ? envelopeFields(env) : [])];
}
function drawPanel() {
  const out = [make('h2', { textContent: 'اللحن كله' }), make('small', { textContent: T('مأخوذ من: ') + T(gameName(it.base)) })];
  const tempo = score.items.find(i => i.t.startsWith('tempo '));
  if (tempo) out.push(slider('السرعة', 1, 255, 1, +words(tempo.id)[1], v => { setText(tempo.id, `tempo ${v}`); }, v => Math.round(v / +baseText[tempo.id]?.split(' ')[1] * 100 || 100) + '٪'));
  const back = loopFrom();
  if (back !== null) out.push(make('small', { textContent: T('يعود إلى الثانية ') + (back / FPS).toFixed(1) + T(' ويعيد من هناك بلا نهاية') }));
  if (Math.abs(spread(score) - baseSpread) > 2) out.push(make('small', { className: 'bad', textContent: 'تنبيه: صارت المسارات تعود بعد أزمنة مختلفة، فتفترق مع التكرار.' }));
  if (!sel) { out.push(make('p', { textContent: 'انقر نغمة في الرسم لتراها وتغيّرها. الأسهم ترفعها وتخفضها.' })); $('tune').replaceChildren(...out); drawThing(); return; }
  const { id, x, e } = sel, w = words(id), times = score.byId[id]?.r ?? (score.seen[id] ?? []).length;
  out.push(make('h2', { textContent: describe(id, x) }));
  if (repeated(id)) out.push(make('small', { textContent: T(mode === 'one' ? `تُعزف هذه ${times} مرات (جزء يتكرر أو مشترك). يتغير هذا الموضع وحده: يفصله المحرك عن غيره ويبقى الباقي كما هو.` : `تُعزف هذه ${times} مرات (جزء يتكرر أو مشترك): تغييرها يغيّرها في كل مواضعها.`) }),
    button(mode === 'one' ? 'غيّرها في كل مواضعها' : 'غيّر هذا الموضع وحده', '', () => { mode = mode === 'one' ? 'all' : 'one'; draw(); drawPanel(); }));
  const drum = w[0] === 'note' && channel(x) === 3 && music();                     /* a drum note's number picks the drum from the kit */
  if (w[0] === 'note' || w[0] === 'pitch') {
    out.push(make('div', { className: 'row' }, button(drum ? '▲ الطبل التالي' : '▲ أعلى', drum ? 'سهم أعلى' : 'نصف درجة (سهم أعلى)', () => step(1)), button(drum ? '▼ الطبل السابق' : '▼ أخفض', drum ? 'سهم أسفل' : 'نصف درجة (سهم أسفل)', () => step(-1)),
      ...(w[0] === 'note' && channel(x) !== 3 ? [button('+ ديوان', '', () => step(12)), button('− ديوان', '', () => step(-12))] : [])));
  }
  if (x < 4 && (w[0] === 'note' || w[0] === 'rest')) {
    const occ = score.seen[id] ?? [], lens2 = [...new Set(occ.map(o => o.l))], vols = [...new Set(occ.map(o => o.v))], was = ownWas(id, 'len') ?? lens2[0], vwas = ownWas(id, 'vol') ?? vols[0];
    if (lens2.length === 1 || ownWas(id, 'len') !== undefined) out.push(slider('طول هذه النغمة (نبضات)', 1, 63, 1, +(ownValue(id, 'len') ?? e.l), v => { own(id, 'len', 'len', v, +was); }, String));
    else out.push(make('small', { textContent: 'طولها يختلف بين مواضعها؛ غيّر «طول النغمات» قبلها.' }));
    if (w[0] === 'note' && (vols.length === 1 || ownWas(id, 'vol') !== undefined)) out.push(slider('علو هذه النغمة', 0, 255, 1, +(ownValue(id, 'vol') ?? e.v), v => { own(id, 'volume', 'vol', v, +vwas); }, String));
    out.push(make('div', { className: 'row' }, w[0] === 'note' ? button('اجعلها صمتًا', 'يبقى الزمن كما هو', () => { setText(id, 'rest'); changed(); })
      : button('اجعله نغمة', '', () => { const prev = before(x, e.i, /^note/); setText(id, `note ${prev ? words(prev.id)[1] : 24}`); changed(); }),
      button('+ نغمة بعدها', 'تطيل المسار بطول نغمة', () => { const t = target(id); if (t) { it.ops.push(['after', t, `note ${w[0] === 'note' ? w[1] : 24}`]); changed(); } }),
      button('احذفها', 'يقصر المسار بطولها', () => { takeAway(id); sel = null; changed(); })));
  } else if (x >= 4 && sel.wait) out.push(...fieldsOf(sel.wait, 'كم يبقى'));
  out.push(...fieldsOf(id, 'قيمتها', drum ? ['رقم الطبل', kitSize(x, e) - 1] : undefined));
  if (/^i\d+$/.test(id)) out.push(button('احذف ما أضفته', '', () => { takeAway(id); sel = null; changed(); }));
  /* what shapes it: the settings the track read before it */
  out.push(make('h2', { textContent: 'ما يشكّل صوتها' }));
  const inst = before(x, e.i + 1, /^instrument/), target = inst && words(inst.id)[1].slice(1);
  if (inst && score.byId[target]?.k === 'v') out.push(...voiceFields(target, x));
  if (inst && score.byId[target]?.k === 'd' && w[0] === 'note') out.push(...drumFields(target, e.n));
  for (const re of [/^volume/, /^vibrato/, /^gate /, /^len/, /^transpose/]) {
    const ev = before(x, e.i, re);
    if (ev && (re.source !== '^len' || x < 4) && !(re.source === '^len' && ownValue(id, 'len'))) out.push(...fieldsOf(ev.id, describe(ev.id, x) + (score.seen[ev.id].length > 1 ? T(' (له مواضع أخرى)') : '')));
  }
  const loop = score.tracks[x].find(o => o.i > e.i && /^loop/.test(text(o.id)) && score.at[words(o.id)[2]?.slice(1)] <= score.at[id] && score.at[o.id] > score.at[id]);
  if (loop) out.push(...fieldsOf(loop.id, 'هذه النغمة داخل جزء يتكرر'));
  $('tune').replaceChildren(...out);
  drawThing();
}

/* ---- the structure: what the chosen track reads, in its order ---- */

function drawThing() {
  const x = sel?.x ?? score.lanes[0], list = score.items.filter(i => i.k === 'e' && i.x & 1 << x);
  $('where').replaceChildren(...score.lanes.map(l => { const b = button(T(LANE_NAMES[channel(l)]), '', () => { const n = score.notes[l][0]; sel = n ? { id: n.id, e: n.e, x: l } : null; drawPanel(); draw(); }, l === x ? 'on' : ''); b.style.borderColor = CH[channel(l)]; return b; }),
    make('small', { textContent: 'كل مسار بترتيبه كما في اللعبة. انقر حدثًا لتختاره.' }));
  $('thing').replaceChildren(make('div', { className: 'steps tune-steps' }, ...list.map(i => {
    const n = (score.seen[i.id] ?? []).length, b = button(T(describe(i.id, x)) + (n > 1 ? ' ×' + n : ''), i.id, () => {
      const first = (score.seen[i.id] ?? []).find(e => e.x === x);
      if (!first) { say('لا يُقرأ هذا الحدث في هذا المسار'); return; }
      sel = { id: i.id, e: first, x }; view.from = Math.max(0, Math.min(score.frames - view.frames, first.f - view.frames / 3)); drawPanel(); draw();
    }, (sel?.id === i.id ? 'on ' : '') + (i.o || /^i/.test(i.id) ? 'mine' : '') + (n ? '' : ' unheard'));
    return b;
  })));
}

/* ---- lists, keeping, taking away ---- */

const gameName = key => gameTunes(true).concat(gameTunes(false)).find(([k]) => k === key)?.[1] ?? key;
async function list() {
  files = (await readFiles()).filter(f => f.path.startsWith(HOME) && f.path.endsWith('.tune'));
  $('own').replaceChildren(...files.map(f => { const t = readTune(f.text), b = button(t.title || t.key, t.base, () => open(t)); b.dataset.key = t.key; b.classList.toggle('on', it?.key === t.key); return b; }));
}
async function open(t) {
  if (dirty && !confirm(T('لم تحفظ تغييراتك. تتركها؟'))) return;
  latest++; stopSound();
  it = structuredClone(t); past = []; last = JSON.stringify(it.ops); sel = null; dirty = false;
  $('name').value = T(it.title); $('remove').hidden = $('copy').hidden = !it.key;
  for (const b of document.querySelectorAll('#start button')) b.classList.toggle('on', b.dataset.key === (it.key || it.base));
  const b = await scoreOf(it.base);                                             /* the original first: what is changed is told from it */
  if (b.error) { say(b.error === 'gone' ? 'المحرك لا يجيب' : 'لم يُقرأ هذا من الخرطوشة', true); return; }
  baseText = Object.fromEntries(b.items.map(i => [i.id, i.t]));
  b.lanes = [0, 1, 2, 3].filter(x => b.loop[x]);
  baseSpread = spread(b);
  view = { from: 0, frames: Math.min(b.frames, b.music ? 900 : Math.max(60, b.frames)) };
  if (edited()) { await refresh(); if (!score || score.key !== (it.key || 'workshop')) take(b); } else take(b);
  location.hash = it.key || it.base;
  drawPanel();
}
const original = (key, kind) => ({ key: '', title: T(gameName(key)), kind, base: key, ops: [] });
async function save() {
  it.title = $('name').value.trim();
  if (!it.title) { say('اكتب الاسم أولًا', true); $('name').focus(); return; }
  if (!it.key) it.key = 'tune_' + Date.now().toString(36);
  const ok = await post(`/save?kind=${it.kind}&key=${it.key}&ext=tune`, tuneText(it)) === 'ok';
  say(ok ? 'تم الحفظ: تجده حيث تختار ' + (it.kind === 'song' ? 'لحنًا' : 'صوتًا') : 'لم يُحفظ: تعذرت الكتابة على القرص', !ok);
  if (ok) { dirty = false; $('remove').hidden = $('copy').hidden = false; location.hash = it.key; await list(); }
}
$('save').onclick = save;
$('undo').onclick = undo;
$('copy').onclick = () => { it.key = ''; it.title = it.title + ' 2'; $('name').value = it.title; $('remove').hidden = $('copy').hidden = true; dirty = true; say('نسخة جديدة: احفظها باسمها'); };
$('remove').onclick = async () => {
  if (!it.key || !confirm(T('تحذف «' + it.title + '»؟'))) return;
  const ok = await post(`/remove?kind=${it.kind}&key=${it.key}`) === 'ok';
  say(ok ? 'تم الحذف' : 'لم يُحذف', !ok);
  dirty = false;
  if (ok) { await list(); open(original(it.base, it.kind)); }
};
$('name').oninput = () => { it.title = $('name').value; dirty = true; };

(async () => {
  $('songs').replaceChildren(...gameTunes(true).map(([key, title]) => { const b = button(title, key, () => open(original(key, 'song'))); b.dataset.key = key; return b; }));
  $('sounds').replaceChildren(...gameTunes(false).map(([key, title]) => { const b = button(title, key, () => open(original(key, 'sound'))); b.dataset.key = key; return b; }));
  await list();
  const want = location.hash.slice(1), mine = files.map(f => readTune(f.text)).find(t => t.key === want);
  open(mine ?? (/^game-[0-9A-F]{2}$/.test(want) ? original(want, gameTunes(true).some(([k]) => k === want) ? 'song' : 'sound') : original('game-16', 'song')));
})();
fetch('/stay');
