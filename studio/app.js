/* app.js - the shot laboratory: what the page shows, and what a hand on it does to the shot. */
'use strict';
const TICKS = 20;                                           /* steps of the game a second */
let shot, at = 0, heard = { speed: 56, sprite: 0 }, files = [], sounds = [], past = [], last = '';

/* ---- moves: ready ones, and what a move is called -------------------------------- */

const op = (m, k, f) => m.ops.find(o => o.k === k && (!f || o.f === f));
const drop = (m, k, f) => { m.ops = m.ops.filter(o => o.k !== k || (f && o.f !== f)); };
const timed = (m, n) => { m.until = 'count'; m.value = n; m.count = 1; m.start.count = 0; };

const READY = {
  'تنطلق': m => {},
  'تشحن': m => { m.move = false; timed(m, 16); m.then.sound = 0x2C; },
  'تتعرج': m => { setWave(m, 'y', 8); timed(m, 20); },
  'تصعد': m => { setRise(m, 2); timed(m, 16); },
  'تهبط': m => { setRise(m, -2); },
  'تقفز': m => { setJump(m, 6); },
  'تنحني': m => { timed(m, 16); setBend(m, 4); m.then.aim = 'goal'; },
};
function titleOf(m) {
  if (op(m, 'fly')) return 'تنحني';
  if (op(m, 'fall')) return 'تقفز';
  if (op(m, 'add', 'z')) return op(m, 'add', 'z').v > 0 ? 'تصعد' : 'تهبط';
  if (op(m, 'wave', 'y')) return 'تتعرج';
  if (op(m, 'wave', 'z')) return 'تتموج';
  return m.move ? 'تنطلق' : 'تشحن';
}

function setWave(m, f, v) {
  const o = op(m, 'wave', f);
  if (!v) drop(m, 'wave', f);
  else if (o) o.v = v;
  else m.ops.push({ k: 'wave', f, shift: 2, v });
  if (v && !m.count) m.count = 1;
}
function setRise(m, px) {
  drop(m, 'add', 'z');
  if (px) m.ops.push({ k: 'add', f: 'z', v: px * 256 });
  if (px < 0 && m.until !== 'count') m.until = 'z_ground';                  /* it never sinks into the pitch */
  if (px >= 0 && m.until === 'z_ground' && !op(m, 'fall')) timed(m, 16);
}
function setJump(m, px) {
  drop(m, 'fall');
  delete m.start.vz; delete m.start.g;
  if (px) { m.ops.push({ k: 'fall' }); m.start.vz = px * 256; m.start.g = 0xC0; m.until = 'z_ground'; }
  else if (m.until === 'z_ground') timed(m, 16);
}
function setBend(m, c) {                                                     /* its own course: out to the side and back */
  drop(m, 'fly'); drop(m, 'bend');
  delete m.start.vx; delete m.start.vy; delete m.start.vy_in;
  m.move = !c;
  if (!c) return;
  const n = m.until === 'count' ? Math.max(m.value, 2) : 24;
  m.start.vx = (shot && shot.speed !== null ? shot.speed : heard.speed) * 32;
  m.start.vy = c * 256;
  m.ops.push({ k: 'fly' }, { k: 'bend', f: 'y', v: Math.round(-c * 512 / n) });
}

/* Moves follow each other, except where one goes back to an earlier one. After the last the ball flies on. */
function link() {
  const end = shot.moves[shot.moves.length - 1];
  if (end.until !== 'never' && !shot.moves.includes(end.then.phase)) {
    if (shot.moves.length < 8) shot.moves.push(newMove()); else end.until = 'never';
  }
  shot.moves.forEach((m, i) => {
    const next = shot.moves[i + 1], back = shot.moves.indexOf(m.then.phase);
    if (next && m.until === 'never') timed(m, 16);
    if (m.until === 'never') { m.then = {}; return; }
    if (back >= 0 && back <= i) return;
    if (next) m.then.phase = next; else delete m.then.phase;
  });
}

/* ---- the engine ------------------------------------------------------------------ */

let sending = false, waiting = false;
async function fly() {
  if (sending) { waiting = true; return; }
  sending = true;
  do {
    waiting = false;
    const answer = await post('/shot', writeShot(shot, 'studio_now'));
    const w = answer.split(' ');
    if (w[0] === 'ok') {
      const was = heard;
      heard = { speed: parseInt(w[1], 16), sprite: parseInt(w[2], 16) };
      if (was.speed !== heard.speed || was.sprite !== heard.sprite) drawBall();
    } else say('لم يفهم المحرك هذه التسديدة', true);
  } while (waiting);
  sending = false;
}
const again = () => post('/play?speed=' + ($('slow').checked ? 30 : 100) + '&smooth=' + +$('smooth').checked);

let flyLater;
function changed(draw) {
  link();
  const text = writeShot(shot, 'x');
  if (text === last) return;
  past.push(last); if (past.length > 200) past.shift();
  last = text;
  if (draw !== false) drawAll(); else drawFlight();
  keep(JSON.stringify([shot.key, text]));
  clearTimeout(flyLater);
  flyLater = setTimeout(fly, 120);
}
function undo() {
  const text = past.pop();
  if (!text) return;
  const key = shot.key;
  shot = readShot(text); shot.key = key; last = text;
  at = Math.min(at, shot.moves.length - 1);
  drawAll(); fly();
}

/* ---- controls -------------------------------------------------------------------- */

/* The ball's looks, as the game itself draws them. */
const TWIN = { 5: 4, 7: 4, 8: 4, 9: 2, 20: 4, 22: 6 };                        /* looks the game has twice */
let looks = [], balls = [];                                                   /* balls: one for each row of the game's table */
async function readLooks() {
  const px = new Uint8ClampedArray(await (await fetch('/looks')).arrayBuffer()), size = 24 * 24 * 4;
  looks = []; balls = [];
  for (let n = 0; n * size < px.length; n++) {
    const c = make('canvas', { width: 24, height: 24 });
    c.getContext('2d').putImageData(new ImageData(px.slice(n * size, (n + 1) * size), 24, 24), 0, 0);
    balls.push(c.toDataURL());
    if (!(n in TWIN)) looks.push([n, balls[n]]);
  }
  showBalls();
}
function showBalls() { for (const i of document.querySelectorAll('#start img')) if (balls[i.dataset.row]) i.src = balls[i.dataset.row]; }
function lookPicker(label, value, set, none) {
  value = TWIN[value] ?? value;
  const all = looks.map(([n, src]) => {
    const b = make('button', { className: n === value ? 'on' : '', title: 'كرة «' + NAMES['game_' + (0x80 + n).toString(16)] + '»' }, make('img', { src, alt: '' }));
    b.onclick = () => { set(n); changed(); };
    return b;
  });
  if (none) { const b = make('button', { className: value === null ? 'on' : '', textContent: none }); b.onclick = () => { set(null); changed(); }; all.unshift(b); }
  return make('div', { className: 'looks' }, make('span', { textContent: label }), make('div', {}, ...all));
}

function drawBall() {
  $('ball').replaceChildren(
    slider('السرعة', 8, 160, 2, shot.speed ?? heard.speed, v => { shot.speed = v; }, v => v),
    lookPicker('شكل الكرة', shot.sprite ?? heard.sprite, v => { shot.sprite = v; }),
    choice('صوت الانطلاق', [['', 'صوت اللعبة'], ...sounds, ...gameTunes(false)], shot.sound, v => { shot.sound = v; }));
}

const ENDS = [['count', 'بعد مدة'], ['z_ground', 'عندما تلمس الأرض'], ['z_above', 'عندما ترتفع'], ['end_zone', 'قرب المرمى'], ['never', 'لا تنتهي']];
function drawMove() {
  const m = shot.moves[at], more = [], wave = f => op(m, 'wave', f), bend = !!op(m, 'fly');
  $('which').textContent = `الحركة ${at + 1}: ${titleOf(m)}`;
  const ends = at < shot.moves.length - 1 ? ENDS.slice(0, 4) : ENDS;
  if (!bend) more.push(tick('تتقدم نحو المرمى', m.move, v => { m.move = v; }));
  more.push(
    choice('متى تنتهي؟', ends, m.until, v => { m.until = v; if (v === 'count') timed(m, 16); if (v === 'z_above') m.value = 48; }));
  if (m.until === 'count') more.push(slider('المدة', 2, 60, 1, m.count < 0 ? 4 : m.value, v => { timed(m, v); if (bend) setBend(m, m.start.vy / 256); }, v => (v / TICKS).toFixed(1) + ' ثانية'));
  if (m.until === 'z_above') more.push(slider('الارتفاع', 16, 120, 4, m.value, v => { m.value = v; }, v => v));
  more.push(
    slider('صعود وهبوط', -5, 5, .25, (op(m, 'add', 'z')?.v ?? 0) / 256, v => setRise(m, v)),
    slider('قفزة', 0, 12, 1, op(m, 'fall') ? (m.start.vz ?? 0) / 256 : 0, v => setJump(m, v)),
    slider('تعرّج يمينًا ويسارًا', 0, 24, 1, wave('y')?.v ?? 0, v => setWave(m, 'y', v)));
  if (wave('y')) more.push(slider('سرعة التعرّج', 0, 4, 1, 4 - wave('y').shift, v => { wave('y').shift = 4 - v; }, v => v + 1));
  more.push(
    slider('تموّج للأعلى والأسفل', 0, 16, 1, wave('z')?.v ?? 0, v => setWave(m, 'z', v)),
    slider('انحناء', -8, 8, 1, Math.round((m.start.vy ?? m.start.vy_in ?? 0) / 256), v => setBend(m, v)),
    lookPicker('شكل الكرة في هذه الحركة', m.sprite, v => { m.sprite = v; }, 'كما هو'));
  if (m.until !== 'never') {
    const back = shot.moves.indexOf(m.then.phase);
    more.push(make('h3', { textContent: 'وعندما تنتهي' }),
      choice('تستدير نحو', [['', 'لا تستدير'], ['goal', 'المرمى'], ['mate', 'أقرب زميل'], ['foe', 'أقرب خصم'], ['keeper', 'حارس الخصم']],
        m.then.aim ?? '', v => { if (v) m.then.aim = v; else delete m.then.aim; }),
      tick('صوت انطلاق', !!m.then.sound, v => { if (v) m.then.sound = 0x2C; else delete m.then.sound; }),
      slider('تزيد سرعتها', -24, 64, 4, m.then.speed ?? 0, v => { if (v) m.then.speed = v; else delete m.then.speed; }, v => v > 0 ? '+' + v : v || 'بدون'),
      choice('ثم', [['', at < shot.moves.length - 1 ? 'الحركة التالية' : 'تكمل طريقها'], ...shot.moves.slice(0, at + 1).map((x, i) => [i, `تعيد من الحركة ${i + 1}`])],
        back >= 0 && back <= at ? back : '', v => { m.then.phase = v === '' ? null : shot.moves[+v]; }));
  }
  $('move').replaceChildren(...more);
}

function drawHit() {
  const h = shot.hit, k = shot.keeper;
  $('hit').replaceChildren(
    choice('اللاعب', [['knock', 'يسقط'], ['through', 'تمر من خلاله']], h.player ?? 'knock', v => { h.player = v; }),
    choice('والكرة', [['continue', 'تكمل طريقها'], ['stop', 'تتوقف عنده']], h.ball ?? 'continue', v => { h.ball = v; }),
    slider('يطير للأعلى', 0, 8, 1, parseInt(h.launch ?? 4, 16), v => { h.launch = hex(v); }),
    slider('يُدفع للخلف', 0, 8, 1, parseInt(h.push ?? 1, 16), v => { h.push = hex(v); }),
    choice('الحارس', [['roll', 'يحاول كعادته'], ['always', 'يستطيع الإمساك بها'], ['never', 'لا يستطيع صدها']], k.save ?? 'roll', v => { k.save = v; }));
}

function drawFlight() {
  const cards = shot.moves.map((m, i) => {
    const card = make('button', { className: 'card' + (i === at ? ' on' : '') }, make('b', { textContent: titleOf(m) }),
      make('small', { textContent: m.until === 'count' && m.count > 0 ? (m.value / TICKS).toFixed(1) + ' ث' : '' }));
    card.onclick = () => { at = i; drawFlight(); drawMove(); };
    if (i !== at || shot.moves.length < 2) return card;
    const tool = (t, title, fn) => { const b = make('button', { textContent: t, title }); b.onclick = fn; return b; };
    const swap = d => () => { const l = shot.moves; [l[at], l[at + d]] = [l[at + d], l[at]]; at += d; changed(); };
    return make('div', { className: 'held' }, card, make('div', {},
      ...(at ? [tool('◀', 'قبل', swap(-1))] : []),
      tool('✕', 'احذف', () => { shot.moves.splice(at, 1); at = Math.max(0, at - 1); for (const x of shot.moves) if (x.then.phase === m) delete x.then.phase; changed(); }),
      ...(at < shot.moves.length - 1 ? [tool('▶', 'بعد', swap(1))] : [])));
  });
  if (shot.moves.length < 8) {
    const add = make('select', { className: 'add', title: 'أضف حركة' }, make('option', { textContent: '+ حركة', value: '' }),
      ...Object.keys(READY).map(t => make('option', { textContent: t, value: t })));
    add.onchange = () => { const m = newMove(); READY[add.value](m); shot.moves.splice(++at, 0, m); changed(); };
    cards.push(add);
  }
  $('flight').replaceChildren(...cards);
}
function drawAll() { $('name').value = shot.title; $('remove').hidden = !shot.key; drawBall(); drawFlight(); drawMove(); drawHit(); }

/* ---- shots to start from, and keeping them ---------------------------------------- */

function take(f) {
  shot = readShot(f.text);
  shot.key = isOwn(f) ? shot.key : '';
  shot.title = isOwn(f) ? shot.title : T('تسديدتي');
  at = 0; past = []; last = writeShot(shot, 'x');
  for (const b of document.querySelectorAll('#start button')) b.classList.toggle('on', b.dataset.path === f.path);
  drawAll(); fly();
}
async function list() {
  const all = await readFiles();
  sounds = all.filter(f => f.path.endsWith('.sound')).map(f => [valueOf(f, 'key'), valueOf(f, 'title')]);
  files = all.filter(f => f.path.endsWith('.shot'));
  const start = f => {
    const s = readShot(f.text), ball = make('img', { alt: '' });
    ball.dataset.row = s.moves[0]?.sprite ?? s.sprite ?? (s.base ?? 0) & 0x7F;
    const b = make('button', {}, ball, NAMES[s.key] ?? s.title.replace(/\s*\(.*/, ''));
    b.dataset.path = f.path; b.onclick = () => take(f);
    return b;
  };
  team = readTeam(all.find(f => f.path.endsWith('/studio.team'))?.text ?? '');
  drawTeam();
  const game = files.filter(f => f.path.startsWith('studio/')), own = files.filter(f => !f.path.startsWith('studio/'));
  $('own').replaceChildren(...own.map(start));
  $('originals').replaceChildren(...game.map(start));
  showBalls();
}
async function save() {
  shot.title = $('name').value.trim();
  if (!shot.title) { say('اكتب اسم التسديدة أولًا', true); $('name').focus(); return; }
  if (!shot.key) shot.key = 'my_' + Date.now().toString(36);
  const ok = await post('/save?kind=shot&key=' + shot.key, writeShot(shot)) === 'ok';
  say(ok ? 'حُفظت' : 'لم تُحفظ: تعذرت الكتابة على القرص', !ok);
  if (ok) { done(); await list(); $('remove').hidden = false; }
  return ok;
}

/* ---- a team to try it with: who takes which shot ------------------------------------ */

const PLAYERS = ['كونيو (القائد)', 'كوجي', 'هيروشي', 'ميتسوهيرو', 'شينئتشي', 'تاكاشي'];                /* as the cartridge names them */
let team = {}, taker = 1, always = true, asked = false;
function readTeam(text) {
  const t = {};
  for (const m of text.matchAll(/\[player (\d)\]\s*shot = (\w+)/g)) t[m[1]] = m[2];
  if (!asked) always = !text.includes('shot_step = 07');                        /* what is chosen on the page stays */
  asked = true;
  $('when').value = always ? 'any' : '';
  return t;
}
const writeTeam = t => `key = studio\ntitle = Studio\ndisplay = Kun-Z\nbase = 00\nname = 01 02\nkit = 0F 30 26 0F 27 26\n`
  + PLAYERS.map((_, i) => `\n[player ${i + 1}]\n` + (t[i + 1] ? `shot = ${t[i + 1]}\nshot_step = ${always || i ? 'any' : '07'}\n` : '')).join('');
function drawTeam() {
  $('taker').replaceChildren(...PLAYERS.slice(0, 5).map((p, i) => {                         /* the keeper never shoots */
    const s = files.find(f => isOwn(f) && readShot(f.text).key === team[i + 1]);
    return make('option', { value: i + 1, textContent: p + (s ? ' — ' + readShot(s.text).title : ''), selected: taker === i + 1 });
  }));
}
async function match() {
  if (!await save()) return;
  team[taker] = shot.key;
  for (const k in team) if (!files.some(f => isOwn(f) && readShot(f.text).key === team[k])) delete team[k];
  const ok = await post('/save?kind=team&key=studio', writeTeam(team)) === 'ok' && await tryMatch({ team: 'studio', rival: '0' + $('rival').value });
  say(ok ? taker > 1 ? `تُفتح المباراة… حين تكون الكرة مع ${PLAYERS[taker - 1]} اضغط زر التسديد` : always ? 'تُفتح المباراة… كل تسديدة لكونيو ستكون هذه' : 'تُفتح المباراة… اركض بالكرة وسدّد عند الخطوة السابعة' : 'لم تُفتح المباراة', !ok);
  drawTeam();
}

/* ---- the game's picture and sound ------------------------------------------------- */

/* The engine is ahead of what is shown. Every picture says when its turn is; the sound is put on the same clock. */
const HEAD = 24, WAIT = 90, canvas = $('game'), ctx = canvas.getContext('2d');
let audio, voice, soundAt = 0, state = 0, run = -1, begin = 0, next;
const queue = [], spare = [];
function start(n, due) {                                       /* another run: nothing of the last one is left */
  run = n;
  spare.push(...queue.splice(0));
  clearTimeout(next);
  if (voice) voice.disconnect();
  voice = null;
  begin = performance.now() + WAIT - due;
  if (!audio || audio.state !== 'running') return;
  voice = audio.createGain();
  voice.connect(audio.destination);
  soundAt = Math.round((audio.currentTime + WAIT / 1000) * 48000);
  begin += (audio.outputLatency || 0) * 1000;
}
function hear(pcm) {
  if (!voice || !pcm.length) return;
  const b = audio.createBuffer(1, pcm.length, 48000), d = b.getChannelData(0);
  for (let i = 0; i < pcm.length; i++) d[i] = pcm[i] / 32768;
  const s = audio.createBufferSource(), late = audio.currentTime - soundAt / 48000;
  if (late > 0) { soundAt = Math.round((audio.currentTime + .15) * 48000); begin += late * 1000 + 150; }       /* the computer was away */
  s.buffer = b; s.connect(voice);
  s.start(soundAt / 48000);
  soundAt += pcm.length;
}
function picture(v, at0) {
  const w = v.getUint16(4, true), h = v.getUint16(6, true), n = v.getUint32(8, true), px = at0 + HEAD, end = px + w * h * 4;
  if (v.getUint32(16, true) !== run) start(v.getUint32(16, true), v.getFloat32(20, true) * 1000);
  hear(new Int16Array(v.buffer.slice(end, end + n * 2)));
  if (queue.length > 60) spare.push(queue.shift());         /* nobody is looking */
  let q = spare.pop();
  if (!q || q.img.width !== w || q.img.height !== h) q = { img: new ImageData(w, h) };
  q.img.data.set(new Uint8Array(v.buffer, px, w * h * 4));
  queue.push(Object.assign(q, { due: v.getFloat32(20, true) * 1000, state: v.getUint8(12), percent: v.getUint8(13), goal: v.getUint8(14) }));
}
function show(now) {
  requestAnimationFrame(show);
  let q;
  while (queue.length && begin + queue[0].due <= now) { if (q) spare.push(q); q = queue.shift(); }
  if (!q) return;
  if (canvas.width !== q.img.width || canvas.height !== q.img.height) { canvas.width = q.img.width; canvas.height = q.img.height; }
  ctx.putImageData(q.img, 0, 0);
  spare.push(q);
  const was = state;
  state = q.state;
  if (was === 0 && state !== 0) readLooks().then(() => shot && drawAll());
  $('loading').hidden = state !== 0;
  $('loading').querySelector('u').style.width = q.percent + '%';
  $('goal').hidden = !q.goal;
  if (state === 2 && was === 1 && $('loop').checked) next = setTimeout(again, 400);
}
async function watch() {
  const from = (await fetch('/stream')).body.getReader();
  let buf = new Uint8Array(1 << 22), n = 0;
  for (;;) {
    const { done, value } = await from.read();
    if (done) break;
    if (n + value.length > buf.length) { const b = new Uint8Array((n + value.length) * 2); b.set(buf.subarray(0, n)); buf = b; }
    buf.set(value, n); n += value.length;
    let p = 0;
    for (;;) {
      if (n - p < HEAD) break;
      const v = new DataView(buf.buffer, p), size = HEAD + v.getUint16(4, true) * v.getUint16(6, true) * 4 + v.getUint32(8, true) * 2;
      if (n - p < size) break;
      picture(v, p);
      p += size;
    }
    buf.copyWithin(0, p, n); n -= p;
  }
  say('توقف محرك اللعبة. أغلق النافذة وافتحها من جديد', true);
}

$('save').onclick = save;
$('undo').onclick = undo;
$('remove').onclick = async () => {
  if (!confirm(T('تحذف «' + shot.title + '»؟'))) return;
  say(await post('/remove?kind=shot&key=' + shot.key) === 'ok' ? 'حُذفت' : 'لم تُحذف');
  await list();
  take(files.find(f => f.path.includes('game_88')));
};
$('match').onclick = match;
$('taker').onchange = () => {
  taker = +$('taker').value;
  $('when').hidden = taker > 1;                                                /* a team-mate has no step of his own in the game */
};
$('when').onchange = () => { always = !!$('when').value; };
$('rival').replaceChildren(...RIVALS.map(r => make('option', { value: r[0], textContent: 'ضد ' + r[1] })));
$('again').onclick = again;
$('slow').onchange = $('smooth').onchange = again;
$('name').onchange = () => { shot.title = $('name').value; };
addEventListener('keydown', e => {
  if (e.target.matches('input:not([type=range]):not([type=checkbox])')) return;
  if (e.ctrlKey && e.code === 'KeyZ') { e.preventDefault(); undo(); }
  else if (e.code === 'Space' && !e.target.matches('select')) { e.preventDefault(); again(); }
});
try { audio = new AudioContext({ sampleRate: 48000 }); } catch {}
addEventListener('pointerdown', () => audio && audio.resume());
watch();
requestAnimationFrame(show);
list().then(() => {
  take(files.find(f => f.path.includes('game_88')) ?? files[0]);
  if (!kept()) return;                                                         /* back from another tab */
  const [key, text] = JSON.parse(kept());
  shot = readShot(text); shot.key = key; last = writeShot(shot, 'x');
  drawAll(); fly();
});
