/* stadium.js - the stadium maker: its ground, its look, what lies on it, its weather and its music.
 *
 * Everything on the map is kept in the pitch's own 1024 columns, seen from above as the game draws it (TOP is its first
 * line here). On a longer pitch the engine draws the grass again and again (engine/length.c): so does the map. */
'use strict';
const W = 1024, TOP = 80, H = 368, DOT = 4, ROW = W / DOT, EMPTY = '.';
const GROUNDS = ['عشب', 'تراب', 'خرسانة', 'رمل', 'جليد', 'حجارة'];
const PARTS = [['الأرض', 0], ['الخطوط', 1], ['الحدود', 2], ['الظلال', 3]], ICE = [['الجليد', 0], ['اللمعان', 1], ['الخطوط', 2], ['الموج', 3]];
const DAMP = [0x400, 0x500, 0x200, 0x800, 0x200], ROLL = [0x60, 0x40, 0x30, 0x20, 0x10, 0x08, 0x04];       /* as the cartridge has them */
const GROUND_ROLL = [4, 4, 5, 2, 6], SECONDS = [0, 60, 40, 25, 15, 8];
const KINDS = {
  big: { name: 'حجر كبير', w: 16, h: 8 }, small: { name: 'حجر صغير', w: 8, h: 8 },
  belt: { name: 'سير متحرك', w: 224, h: 40, go: 'right', power: 5, light: 0x28, dark: 0x0F }, fast: { name: 'أرض سريعة', w: 192, h: 64, power: 5, light: 0x21, dark: 0x11 },
  slow: { name: 'أرض ثقيلة', w: 192, h: 64, power: 5, light: 0x18, dark: 0x08 }, spring: { name: 'نابض يقذف الكرة', w: 32, h: 24, power: 5, light: 0x27, dark: 0x16 },
};
const WAYS = { right: ['يمينًا', 1, 0], left: ['يسارًا', -1, 0], up: ['للأعلى', 0, 1], down: ['للأسفل', 0, -1] };
let art, tool = 'move', pen = 0x16, wide = 4, held = null, maps = [];

const onGround = (base, title) => ({ key: '', title: title ?? 'ملعب ' + GROUNDS[base], base: base === 5 ? 1 : base, colours: null, length: 100, goal: [100, 100], walls: false, gravity: 100, wind: [0, 0],
  bounce: 11 - DAMP[base % 5] / 256, roll: GROUND_ROLL[base % 5], ice: base === 4, tornado: 0, lightning: 0, rain: 0, music: '', paint: '',
  things: base === 5 ? art.stones().map(s => ({ kind: s.wide ? 'big' : 'small', x: s.x, y: 472 - s.y - TOP, w: s.wide ? 16 : 8, h: 8 })) : [] });

/* ---- a longer pitch (engine/length.c) ---- */

const more = () => Math.floor((Math.trunc((it.length - 100) * W / 100) + 32) / 64) * 64;
const FIRST = 256, SECOND = 544, ZONE = 224;
function column(x) {                                                           /* the game's column that is drawn at x */
  const half = more() / 2, zone = ZONE + half;
  for (const [i, at] of [FIRST, SECOND].entries()) {
    const from = at + i * half;
    if (x < from) return x - i * half;
    if (x < from + zone / 2) return at + (x - from) % ZONE;
    if (x < from + zone) return at + ZONE - 1 - (from + zone - 1 - x) % ZONE;
  }
  return x - 2 * half;
}
function real(x) {                                                             /* where the game's x is on it, and back */
  const half = more() / 2, zone = ZONE + half;
  return Math.round(x < FIRST ? x : x < FIRST + ZONE ? FIRST + (x - FIRST) * zone / ZONE : x < SECOND ? x + half : x < SECOND + ZONE ? SECOND + half + (x - SECOND) * zone / ZONE : x + 2 * half);
}
function game(x) {
  const half = more() / 2, zone = ZONE + half;
  return Math.round(x < FIRST ? x : x < FIRST + zone ? FIRST + (x - FIRST) * ZONE / zone : x < SECOND + half ? x - half : x < SECOND + half + zone ? SECOND + (x - SECOND - half) * ZONE / zone : x - 2 * half);
}

/* ---- the picture of the ground ---- */

const isStone = t => t.kind === 'big' || t.kind === 'small';
const map = g => maps[g] ??= art.ground(g).subarray(TOP * W, (TOP + H) * W);
const colours = () => it.colours ?? art.groundColours(it.base);
function own() {                                                               /* what is on it that the game's ground has not: 7 + NES colour, or 0 */
  const px = new Uint8Array(W * H), lines = map(0);
  if (it.paint) for (let y = 0; y < H; y++) for (let x = 0; x < W; x++) {
    const c = it.paint[(y >> 2) * ROW + (x >> 2)], l = lines[y * W + x];
    if (c !== EMPTY && l !== 5 && l !== 6) px[y * W + x] = c.charCodeAt(0) - 48 + 7;                       /* the lines and the goals stay */
  }
  const light = colours()[0] === 0x37 ? 0x10 : 0x37;
  for (const t of it.things) if (isStone(t)) art.stone(t.kind === 'big').forEach((v, i) => {
    const x = t.x + i % t.w, y = t.y + Math.floor(i / t.w);
    if (v && x < W && y < H) px[y * W + x] = 7 + (v === 9 ? light : 15);
  });
  return px;
}
function picture(codes, pal, extra) {
  const im = new ImageData(W, codes.length / W);
  codes.forEach((v, i) => im.data.set([...NES[extra?.[i] ? extra[i] - 7 : pal[v >> 2 === 2 ? 4 + (v & 3) : v & 3]], 255], 4 * i));
  return im;
}
const sheet = make('canvas', { width: W, height: H });
function drawGround() {
  const key = [it.base, colours(), it.paint, JSON.stringify(it.things.filter(isStone))].join();
  if (drawGround.key !== key) sheet.getContext('2d').putImageData(picture(map(it.base), colours(), own()), 0, 0);
  drawGround.key = key;
}
function drawMap() {
  const c = $('map'), wide = W + more(), ctx = c.getContext('2d');
  if (c.width !== wide) { c.width = wide; c.height = H; }
  drawGround();
  for (let x = 0, n; x < wide; x += n) {
    const from = column(x);
    for (n = 1; x + n < wide && column(x + n) === from + n;) n++;
    ctx.drawImage(sheet, from, 0, n, H, x, 0, n, H);
  }
  if (it.walls) { ctx.fillStyle = css(0x00); for (const y of [113, 410]) ctx.fillRect(0, y - TOP - 10, wide, 10); }
  for (const t of it.things) {
    const r = box(t), k = KINDS[t.kind];
    if (!isStone(t)) {
      ctx.fillStyle = css(k.light) + ''; ctx.globalAlpha = .55; ctx.fillRect(...r); ctx.globalAlpha = 1;
      ctx.strokeStyle = css(k.dark); ctx.lineWidth = 3; ctx.strokeRect(...r);
      ctx.fillStyle = css(k.dark); ctx.font = 'bold 22px Tahoma'; ctx.textAlign = 'center'; ctx.textBaseline = 'middle';
      ctx.fillText({ belt: { right: '▶▶', left: '◀◀', up: '▲', down: '▼' }[t.go], fast: '»»', slow: '~~', spring: '✶' }[t.kind], r[0] + r[2] / 2, r[1] + r[3] / 2 + 1);
    }
    if (t === it.things[at] && tool === 'move') {
      ctx.strokeStyle = '#fff'; ctx.lineWidth = 2; ctx.setLineDash([6, 4]); ctx.strokeRect(r[0] - 4, r[1] - 4, r[2] + 8, r[3] + 8); ctx.setLineDash([]);
      if (!isStone(t)) { ctx.fillStyle = '#fff'; ctx.fillRect(r[0] + r[2] - 6, r[1] + r[3] - 6, 12, 12); }
    }
  }
}
function box(t) {                                                              /* on the map; a stone is where its column is first drawn */
  if (!isStone(t)) return [real(t.x), t.y, real(t.x + t.w) - real(t.x), t.h];
  let x = 0;
  while (x < W + more() && column(x) !== t.x) x++;
  return [x, t.y, t.w, t.h];
}

/* ---- a hand on the map ---- */

const under = e => { const c = $('map'), r = c.getBoundingClientRect(); return [(e.clientX - r.x) / r.width * c.width, (e.clientY - r.y) / r.height * c.height]; };
const inside = (v, low, high) => Math.round(Math.max(low, Math.min(high, v)));
function hit(X, Y) {
  for (let i = it.things.length - 1; i >= 0; i--) {
    const t = it.things[i], r = box(t), x = isStone(t) ? t.x + X - column(Math.floor(X)) - (X - Math.floor(X)) : r[0];
    if (X >= x - 5 && X < x + r[2] + 5 && Y >= r[1] - 5 && Y < r[1] + r[3] + 5) return i;
  }
  return -1;
}
function brush(X, Y) {
  const cells = [...(it.paint || EMPTY.repeat(ROW * H / DOT))], x0 = Math.round(column(Math.floor(X)) / DOT - wide / 2), y0 = Math.round(Y / DOT - wide / 2);
  for (let y = Math.max(0, y0); y < Math.min(H / DOT, y0 + wide); y++) for (let x = Math.max(0, x0); x < Math.min(ROW, x0 + wide); x++)
    cells[y * ROW + x] = tool === 'rub' ? EMPTY : String.fromCharCode(48 + pen);
  it.paint = cells.every(c => c === EMPTY) ? '' : cells.join('');
}
$('map').onpointerdown = e => {
  const [X, Y] = under(e), k = KINDS[tool];
  $('map').setPointerCapture(e.pointerId);
  if (tool === 'pen' || tool === 'rub') { brush(X, Y); held = { last: [X, Y] }; drawMap(); return; }
  if (k) {
    if (it.things.filter(t => isStone(t) === isStone({ kind: tool })).length >= (isStone({ kind: tool }) ? 63 : 24)) { say('لا مكان للمزيد من هذا النوع', true); return; }
    const t = { kind: tool, w: k.w, h: k.h, ...(k.go && { go: k.go }), ...(k.power && { power: k.power }) }, x = isStone(t) ? column(Math.floor(X)) : game(X);
    t.x = inside(x - t.w / 2, 0, W - t.w); t.y = inside(Y - t.h / 2, 0, H - t.h);
    at = it.things.push(t) - 1; tool = 'move'; changed(); return;
  }
  const n = hit(X, Y), t = it.things[n];
  at = n;
  if (t) {
    const r = box(t);
    held = { t, size: !isStone(t) && X > r[0] + r[2] - 14 && Y > r[1] + r[3] - 14, dx: X - r[0], dy: Y - t.y };
  }
  drawThing(); drawMap();
};
$('map').onpointermove = e => {
  if (!held) return;
  const [X, Y] = under(e), t = held.t;
  if (held.last) {
    const [x, y] = held.last, n = Math.ceil(Math.hypot(X - x, Y - y) / DOT) || 1;
    for (let i = 1; i <= n; i++) brush(x + (X - x) * i / n, y + (Y - y) * i / n);
    held.last = [X, Y];
  } else if (held.size) { t.w = inside(game(X) - t.x, 16, W - t.x); t.h = inside(Y - t.y, 16, H - t.y); }
  else {
    t.x = isStone(t) ? inside(column(inside(X, 0, W + more() - 1)) - 4, 0, W - t.w) : inside(game(X - held.dx), 0, W - t.w);
    t.y = inside(Y - held.dy, 0, H - t.h);
  }
  drawMap();
};
$('map').onpointerup = () => { if (held) { held = null; changed(); } };
function drop() { if (it.things[at]) { it.things.splice(at, 1); at = -1; changed(); } }
addEventListener('keydown', e => { if (e.code === 'Delete' && !e.target.matches('input')) drop(); });

/* ---- tools and numbers ---- */

function drawBag() {
  const t = (id, text, title = '') => button(text, title, () => { tool = id; drawBag(); drawThing(); drawMap(); }, tool === id ? 'on' : '');
  $('kit-bag').replaceChildren(t('move', 'حرّك', 'اسحب ما على الأرض'), ...Object.entries(KINDS).map(([id, k]) => t(id, '+ ' + k.name, 'ثم انقر مكانه على الأرض')), t('pen', 'ارسم على الأرض'), t('rub', 'امسح الرسم'));
}
function drawThing() {
  const t = it.things[at], s = $('thing');
  if (tool === 'pen' || tool === 'rub') {
    s.replaceChildren(make('div', { className: 'swatches' }, ...USABLE.map(c => {
      const b = button('', '', () => { pen = c; tool = 'pen'; drawBag(); drawThing(); }, tool === 'pen' && c === pen ? 'on' : '');
      b.style.background = css(c);
      return b;
    })), choice('حجم الفرشاة', [[1, 'رفيعة'], [4, 'متوسطة'], [12, 'عريضة']], wide, v => { wide = +v; }));
  } else if (KINDS[tool]) s.replaceChildren('انقر على الأرض حيث تريد: ' + KINDS[tool].name);
  else if (!t) s.replaceChildren('أضف شيئًا من الأعلى، أو انقر على ما في الأرض لتغييره.');
  else s.replaceChildren(make('b', { textContent: KINDS[t.kind].name }),
    ...(t.go ? [choice('يتحرك', Object.entries(WAYS).map(([k, w]) => [k, w[0]]), t.go, v => { t.go = v; })] : []),
    ...(t.power ? [slider('القوة', 1, 10, 1, t.power, v => { t.power = v; }, v => v)] : []), button('احذفه', 'Delete', drop));
}
const seldom = v => ['أبدًا', 'نادرًا', 'أحيانًا', 'كثيرًا', 'كثيرًا جدًا', 'بلا توقف'][v];
function drawTune() {
  const all = colours(), part = ([name, i]) => colour(name, all[i], v => { it.colours = [...colours()]; it.colours[i] = v; if (!i) it.colours[4] = v; });
  $('tune').replaceChildren(
    make('h2', { textContent: 'الشكل' }), choice('الأرض', GROUNDS.slice(0, 5).map((g, i) => [i, g]), it.base, v => { const n = onGround(+v); for (const k of ['base', 'colours', 'bounce', 'roll', 'ice']) it[k] = n[k]; }),
    ...(it.base === 4 ? ICE : PARTS).map(part), button('الألوان الأصلية', '', () => { it.colours = null; changed(); }),
    make('h2', { textContent: 'الحجم' }), slider('طول الملعب', 75, 400, 25, it.length, v => { it.length = v; }, v => v + '%'),
    slider('عرض المرمى', 50, 200, 10, it.goal[0], v => { it.goal[0] = v; }, v => v + '%'), slider('ارتفاع المرمى', 50, 200, 10, it.goal[1], v => { it.goal[1] = v; }, v => v + '%'),
    tick('جدران: الكرة لا تخرج أبدًا', it.walls, v => { it.walls = v; }),
    make('h2', { textContent: 'الكرة والأرض' }), slider('ارتداد الكرة', 1, 10, 1, it.bounce, v => { it.bounce = v; }, v => v), slider('تدحرج الكرة', 1, 7, 1, it.roll, v => { it.roll = v; }, v => v),
    slider('الجاذبية', 25, 200, 25, it.gravity, v => { it.gravity = v; }, v => v + '%'), tick('أرض زلقة كالجليد', it.ice, v => { it.ice = v; }),
    make('h2', { textContent: 'الطقس' }), slider('ريح نحو اليمين أو اليسار', -8, 8, 1, it.wind[0], v => { it.wind[0] = v; }, v => v ? (v > 0 ? 'يمينًا ' : 'يسارًا ') + Math.abs(v) : 'بدون'),
    slider('ريح نحو الأعلى أو الأسفل', -8, 8, 1, it.wind[1], v => { it.wind[1] = v; }, v => v ? (v > 0 ? 'للأعلى ' : 'للأسفل ') + Math.abs(v) : 'بدون'),
    slider('مطر', 0, 9, 1, it.rain, v => { it.rain = v; }), slider('إعصار', 0, 5, 1, it.tornado, v => { it.tornado = v; }, seldom), slider('صواعق', 0, 5, 1, it.lightning, v => { it.lightning = v; }, seldom),
    make('h2', { textContent: 'الموسيقى' }), choice('أثناء اللعب', [['', 'موسيقى اللعبة'], ...named('song'), ...gameTunes(true)], it.music, v => { it.music = v; }),
    make('label', { className: 'file' }, 'استخدم ملفًا صوتيًا من جهازك…', Object.assign(make('input', { type: 'file', accept: 'audio/*' }), { onchange: e => song(e.target.files[0]) })));
}
async function song(f) {                                                        /* any sound the browser can open, kept as a recording the engine plays */
  if (!f) return;
  say('نجهّز الموسيقى…');
  let sound;
  try {
    const heard = await new AudioContext().decodeAudioData(await f.arrayBuffer()), off = new OfflineAudioContext(1, Math.ceil(Math.min(heard.duration, 600) * 22050), 22050), s = off.createBufferSource();
    s.buffer = heard; s.connect(off.destination); s.start();
    sound = (await off.startRendering()).getChannelData(0);
  } catch { say('لم نستطع فتح هذا الملف', true); return; }
  const wav = new DataView(new ArrayBuffer(44 + 2 * sound.length)), word = (p, s) => [...s].forEach((c, i) => wav.setUint8(p + i, c.charCodeAt(0))), key = 'song_' + Date.now().toString(36);
  word(0, 'RIFF'); wav.setUint32(4, 36 + 2 * sound.length, true); word(8, 'WAVEfmt '); wav.setUint32(16, 16, true); wav.setUint16(20, 1, true); wav.setUint16(22, 1, true);
  wav.setUint32(24, 22050, true); wav.setUint32(28, 44100, true); wav.setUint16(32, 2, true); wav.setUint16(34, 16, true); word(36, 'data'); wav.setUint32(40, 2 * sound.length, true);
  sound.forEach((v, i) => wav.setInt16(44 + 2 * i, Math.max(-1, Math.min(1, v)) * 32767, true));
  const ok = await file('song', key, 'wav', wav.buffer) && await file('song', key, '', `key = ${key}\ntitle = ${plain(f.name.replace(/\.\w+$/, ''), 60) || key}\nwave = ${key}.wav\nloop = yes\n`);
  say(ok ? 'أضيفت الموسيقى' : 'لم تُحفظ الموسيقى', !ok);
  if (ok) { await list(); it.music = key; changed(); }
}

/* ---- its files ---- */

const hex = (n, w = 4) => (n < 0 ? '-' : '') + Math.abs(Math.round(n)).toString(16).toUpperCase().padStart(w, '0');
function zone(t) {
  const x = real(t.x), where = `${hex(x)} ${hex(480 - TOP - t.y - t.h)} ${hex(real(t.x + t.w) - x)} ${hex(t.h)}`, way = WAYS[t.go], p = t.power;
  return 'zone = ' + where + (way ? ` belt ${hex(way[1] * p * 0x40)} ${hex(way[2] * p * 0x40)}` : t.kind === 'spring' ? ` spring ${hex(p * 0x100)}` : ` speed ${t.kind === 'fast' ? 100 + 20 * p : 100 - 9 * p}`);
}
function writeStadium(s) {
  const out = [`key = ${s.key}`, `title = ${plain(s.title, 60)}`, `base = ${s.base}`, `bounce = ${hex((11 - s.bounce) * 0x100)}`, `roll_friction = ${hex(ROLL[s.roll - 1])}`, `slide = ${s.ice ? 'yes' : 'no'}`];
  if (s.colours) out.push('palette = ' + [...s.colours].filter((_, i) => i !== 4).map(c => hex(c, 2)).join(' '));
  if (more()) out.push(`length = ${s.length}`);
  if (s.goal.some(v => v !== 100)) out.push('goal = ' + s.goal.join(' '));
  if (s.walls) out.push('walls = 90');
  if (s.gravity !== 100) out.push(`gravity = ${hex(s.gravity * 2.56)}`);
  if (s.wind.some(v => v)) out.push('wind = ' + s.wind.map(v => hex(v * 0x20)).join(' '));
  for (const k of ['tornado', 'lightning']) if (s[k]) out.push(`${k} = ${SECONDS[s[k]]}`);
  if (s.rain) out.push(`rain = ${s.rain}`);
  if (s.music) out.push(`music = ${s.music}`);
  if (s.paint || s.things.some(isStone)) out.push(`pitch = ${s.key}.png`);
  const stones = s.things.filter(isStone);
  out.push(...(stones.length ? stones.map(t => `stone = ${hex(t.x)} ${hex(472 - TOP - t.y)}${t.kind === 'big' ? ' wide' : ''}`) : ['stones = none']), ...s.things.filter(t => !isStone(t)).map(zone));
  return out.join('\n') + '\n';
}
async function write() {
  const px = new Uint8Array(W * 480);
  px.set(own(), TOP * W);
  return await file('stadium', it.key, 'png', await png(px, W)) && await file('stadium', it.key, '', writeStadium(it));
}

function view(base, pal) {                                                      /* a small one for the lists */
  const c = make('canvas', { width: 48, height: 24 }), big = make('canvas', { width: W, height: H });
  big.getContext('2d').putImageData(picture(map(base), pal ?? art.groundColours(base)), 0, 0);
  c.getContext('2d').drawImage(big, 0, 0, W, H, 0, 0, 48, 24);
  return c;
}
function draw() {
  $('name').value = it.title; $('remove').hidden = !it.key;
  if (!(tool in KINDS)) at = Math.min(at, it.things.length - 1);
  drawBag(); drawThing(); drawTune(); drawMap();
}
$('match').onclick = async () => { if (await save()) tryMatch({ team: $('side').value, rival: $('rival').value, stadium: it.key }); };
page = { kind: 'stadium', draw, light: drawMap, write, own: s => [view(s.base, s.colours)], fresh: () => onGround(0), freshPath: 'g0' };
(async () => {
  if (!(art = await cartridge())) return;
  $('originals').append(...GROUNDS.map((g, i) => starter(g, 'g' + i, () => onGround(i), view(i))));
  open();
})();
