/* team.js - the team maker: its colours, its players, their looks and what they can do. */
'use strict';
const GRASS = 0x2A, MAX = 24;                                    /* players: REG_PLAYERS */
const RUN = [0, 1, 0, 2];
const CHARACTERS = { striker: 'هدّاف: يسدد كثيرًا', playmaker: 'صانع ألعاب: يمرر ويتقدم', dribbler: 'مراوغ: يحتفظ بالكرة', anchor: 'مدافع: يقطع الكرات', brawler: 'مشاكس: ينزلق على حامل الكرة' };
const PLANS = { catenaccio: 'دفاع إيطالي: خمسة خلف الكرة' };
let art, pose = 0, frame = 0, pen = 1, tool = 'pen', everyone = false;
const drawn = () => it.players[at].own?.[pose], picture = (p = it.players[at], s = frame) => art.draw(p, pose, new Uint8Array(CELL * CELL), CELL, 0, 0, undefined, s);

/* ---- a team and its players ---- */

const newPlayer = (name, look) => ({ name, look, hair: null, skin: null, paint: {}, stamina: 40, speed: 2, power: 56, trap: 0, reach: 0, curve: 0, ai: '', shot: '', when: 'any' });
function fromGame(t) {
  const players = [0, 1, 2, 3, 4, 5].map(m => Object.assign(newPlayer('', null), art.player(t, m)));
  players[0].shot = art.shotOf(t).toString(16).toUpperCase(); players[0].when = '07';
  return { key: '', title: t ? RIVALS[t - 1][1] : 'نيكيتسو', base: t, kit: art.kit(t), players };
}
function fromSequel(t) {
  return { key: '', title: 'فريق الجزء الثاني ' + t, base: 3, kit: art.kit(3), players: [0, 1, 2, 3, 4, 5].map(m => newPlayer('لاعب ' + (m + 1), [2, t, m])) };
}
const anyHead = () => [1, Math.floor(Math.random() * 13), Math.floor(Math.random() * 6)];
function fromNothing() {
  return { key: '', title: 'فريقي', base: 3, kit: { main: 0x16, second: 0x30, skin: 0x26 }, players: [1, 2, 3, 4, 5, 6].map(n => newPlayer('لاعب ' + n, anyHead())) };
}

const hex = n => (n < 0 ? '-' : '') + Math.abs(n).toString(16).toUpperCase().padStart(2, '0');
function writeTeam(t) {
  const out = [`key = ${t.key}`, `title = ${plain(t.title, 60)}`, `display = ${plain(t.title, 90)}`, `base = ${hex(t.base)}`,
    `kit = 0F ${hex(t.kit.second)} ${hex(t.kit.skin)} 0F ${hex(t.kit.main)} ${hex(t.kit.skin)}`, `portraits = ${t.key}_f.png`];
  if (t.tactic) out.push(`tactic = ${t.tactic}`);
  if (t.cheer) out.push(`goal_sound = ${t.cheer}`);
  t.players.forEach((p, i) => {
    out.push('', `[player ${i + 1}]`, `display = ${plain(p.name, 60) || i + 1}`, `frames = ${t.key}_${i + 1}.png`, `stamina = ${hex(p.stamina)}`, `speed = ${hex(p.speed)}`);
    if (p.power !== 56) out.push(`power = ${hex(p.power)}`);
    if (p.trap) out.push(`trap = ${p.trap}`);
    if (p.reach) out.push(`reach = ${hex(p.reach)}`);
    if (p.curve) out.push(`curve = ${hex(p.curve)}`);
    if (p.ai) out.push(`ai = ${p.ai}`);
    if (p.shot) out.push(`shot = ${p.shot}`, `shot_step = ${p.when}`);
  });
  return out.join('\n') + '\n';
}

/* ---- the squad, as it stands on the pitch ---- */

let step = 0;
function drawSquad() {
  $('squad').replaceChildren(...it.players.map((p, i) => {
    const b = make('button', { className: i === at ? 'on' : '' }, make('canvas', { width: 32, height: 44 }), make('b', { textContent: p.name || i + 1 }));
    b.onclick = () => { at = i; drawAll(); };
    return b;
  }), ...(it.players.length < MAX ? [button('+', 'لاعب جديد، على دكة البدلاء', () => {
    it.players.push(newPlayer(T('لاعب ' + (it.players.length + 1)), anyHead())); at = it.players.length - 1; changed();
  }, 'add')] : []));
  walk();
}
function walk() {
  document.querySelectorAll('#squad canvas').forEach((c, i) => {
    const px = art.draw(it.players[i], i === at ? RUN[step % RUN.length] : 0, new Uint8Array(CELL * CELL)), ctx = c.getContext('2d');
    ctx.clearRect(0, 0, 32, 44);
    paintOn(ctx, px, CELL, it.kit, -16, -2);
  });
}
setInterval(() => { if (it && !document.hidden) { step++; walk(); } }, 160);

/* ---- drawing on a player ---- */

const COLOURS = [[1, 'الخطوط'], [2, 'اللون الثاني'], [3, 'البشرة'], [5, 'لون الفريق']];
function drawTools() {
  const t = (id, text, title) => button(text, title, () => { tool = id; drawTools(); }, tool === id ? 'on' : '');
  const swatch = (code, title) => {
    const b = button('', title, () => { pen = code; if (tool === 'pick' || tool === 'rub' || tool === 'back') tool = 'pen'; drawTools(); }, pen === code ? 'on' : '');
    b.style.background = `rgb(${colourOf(code, it.kit)})`;
    return b;
  };
  $('tools').replaceChildren(make('div', { className: 'row' }, t('pen', 'ارسم', 'نقطة نقطة'), t('fill', 'لوّن', 'يملأ المساحة كلها'), t('rub', 'امسح', 'يجعلها شفافة'), t('back', 'كالأصل', 'يعيد رسم اللعبة')),
    make('div', { className: 'swatches' }, ...COLOURS.map(c => swatch(...c))), make('div', { className: 'swatches' }, ...USABLE.map(c => swatch(7 + c, ''))),
    ...(drawn() ? frames() : [make('label', { className: 'tick' }, Object.assign(make('input', { type: 'checkbox', checked: everyone }), { onchange: e => { everyone = e.target.checked; } }), ' ارسم على الفريق كله'),
      make('small', { textContent: 'ما ترسمه يظهر في كل حركات اللاعب.' }),
      button('ارسم هذه الحركة وحدها', 'تصير لك: ترسمها كما تريد، إطارًا بعد إطار', () => { const p = it.players[at]; (p.own ??= {})[pose] = [pack(picture())]; frame = 0; changed(); })]));
}
function frames() {                                                            /* a movement of one's own: its frames, shown ten a second */
  const l = drawn();
  return [make('div', { className: 'row' }, ...l.map((_, i) => button(String(i + 1), 'إطار ' + (i + 1), () => { frame = i; drawTools(); drawPictures(); }, i === frame ? 'on' : '')),
    ...(l.length < 8 ? [button('+ إطار', 'ينسخ هذا الإطار لتغيّر فيه', () => { l.splice(++frame, 0, l[frame - 1]); changed(); })] : [])),
  make('div', { className: 'row' }, ...(l.length > 1 ? [button('✕ الإطار', '', () => { l.splice(frame, 1); frame = Math.max(0, frame - 1); changed(); })] : []),
    button('أعد الحركة الأصلية', '', () => { const o = it.players[at].own; delete o[pose]; if (!Object.keys(o).length) delete it.players[at].own; changed(); })),
  make('small', { textContent: 'هذه الحركة رسمك أنت. أضف إطارات لتتحرك.' })];
}
function drawPaper() {
  const ctx = $('paper').getContext('2d'), sheet = px => { const c = make('canvas', { width: CELL, height: CELL }); paintOn(c.getContext('2d'), px, CELL, it.kit); return c; };
  ctx.clearRect(0, 0, CELL, CELL);
  if (drawn() && frame) { ctx.globalAlpha = .3; ctx.drawImage(sheet(picture(undefined, frame - 1)), 0, 0); ctx.globalAlpha = 1; }      /* the one before it, faintly */
  ctx.drawImage(sheet(picture()), 0, 0);
}
function drawPoses() {
  const strip = $('poses');
  if (!strip.children.length) strip.append(...art.poses.map((_, f) => {
    const b = make('button', { title: 'حركة ' + (f + 1) }, make('canvas', { width: 48, height: 48 }));
    b.onclick = () => { pose = f; frame = 0; drawTools(); drawPictures(); };
    return b;
  }));
  [...strip.children].forEach((b, f) => {
    const ctx = b.firstChild.getContext('2d');
    b.className = f === pose ? 'on' : '';
    ctx.clearRect(0, 0, 48, 48);
    paintOn(ctx, art.draw(it.players[at], f, new Uint8Array(CELL * CELL), CELL, 0, 0, undefined, beat), CELL, it.kit, -8, -4);
  });
}
let beat = 0;
setInterval(() => { if (it && !document.hidden && it.players[at]?.own) { beat++; drawPoses(); } }, 100);
function drawPictures() { walk(); drawPaper(); drawPoses(); }

const under = e => { const r = $('paper').getBoundingClientRect(); return [Math.floor((e.clientX - r.x) / r.width * CELL), Math.floor((e.clientY - r.y) / r.height * CELL)]; };
function ink(p, spot, code) {                                                   /* code undefined: as the game has it */
  const [tile, x, y] = spot, k = x + ',' + y, l = p.paint[tile] ??= {};
  if (code === undefined) delete l[k]; else l[k] = code;
  if (!Object.keys(l).length) delete p.paint[tile];
}
let from;
function touch(e, on) {                                                         /* a quick hand leaves no gaps */
  const to = under(e), n = on ? Math.max(1, Math.abs(to[0] - from[0]), Math.abs(to[1] - from[1])) : 1;
  for (let i = 1; i <= n; i++) dab(on ? to.map((v, k) => Math.round(from[k] + (v - from[k]) * i / n)) : to);
  from = to;
  drawPaper();
}
function dab([x, y]) {
  const p = it.players[at];
  if (x < 0 || y < 0 || x >= CELL || y >= CELL) return;
  const code = tool === 'rub' ? 0 : tool === 'back' ? undefined : pen, px = picture(), was = px[y * CELL + x], spots = [];
  if (drawn()) {                                                               /* his own drawing: the pixels themselves */
    const game = code === undefined && picture({ ...p, own: undefined }), todo = [[x, y]], to = i => game ? game[i] : code;
    while (todo.length) {
      const [a, b] = todo.pop(), i = b * CELL + a;
      if (tool !== 'fill') { px[i] = to(i); continue; }
      if (a < 0 || b < 0 || a >= CELL || b >= CELL || px[i] !== was || was === code) continue;
      px[i] = code; todo.push([a + 1, b], [a - 1, b], [a, b + 1], [a, b - 1]);
    }
    drawn()[frame] = pack(px);
    return;
  }
  if (tool !== 'fill') spots.push(art.touch(p, pose, x, y));
  else if (was && was !== code) {                                              /* the area of one colour around it */
    const who = [], todo = [[x, y]], seen = new Set();
    art.draw(p, pose, new Uint8Array(CELL * CELL), CELL, 0, 0, who);
    while (todo.length) {
      const [a, b] = todo.pop(), i = b * CELL + a;
      if (a < 0 || b < 0 || a >= CELL || b >= CELL || px[i] !== was || seen.has(i)) continue;
      seen.add(i); spots.push(who[i]);
      todo.push([a + 1, b], [a - 1, b], [a, b + 1], [a, b - 1]);
    }
  }
  for (const s of spots) if (s) for (const q of everyone ? it.players : [p]) ink(q, s, code);
}
let drawing = false;
$('paper').onpointerdown = e => { $('paper').setPointerCapture(e.pointerId); drawing = true; touch(e); };
$('paper').onpointermove = e => { if (drawing && tool !== 'fill') touch(e, true); };
$('paper').onpointerup = () => { drawing = false; changed(false); };

/* ---- what a player is ---- */

function headButton(look, size = 24) {
  const c = make('canvas', { width: size, height: size });
  const p = it.players[at];
  paintOn(c.getContext('2d'), art.draw({ look, hair: p.hair, skin: p.skin }, 0, new Uint8Array(CELL * CELL)), CELL, it.kit, -20, -6);
  return c;
}
function heads() {
  const all = [];
  for (let t = 0; t < 13; t++) for (let m = 0; m < 6; m++) all.push([1, t, m]);
  if (art.chr2) for (let t = 1; t < 16; t++) for (let m = 0; m < 6; m++) all.push([2, t, m]);
  const seen = new Set();
  $('heads').lastElementChild.replaceChildren(...all.flatMap(look => {
    const c = headButton(look), src = c.toDataURL();
    if (seen.has(src)) return [];
    seen.add(src);
    const b = make('button', {}, c);
    b.onclick = () => { it.players[at].look = look; for (const t in it.players[at].paint) if (t < 8) delete it.players[at].paint[t]; $('heads').close(); changed(); };
    return [b];
  }));
  $('heads').showModal();
}
$('shut').onclick = () => $('heads').close();

function drawPlayer() {
  const p = it.players[at], name = make('input', { value: p.name, maxLength: 20 });
  name.oninput = () => { p.name = name.value; document.querySelectorAll('#squad b')[at].textContent = p.name; changed(false); };
  const head = make('button', { className: 'head', title: 'اختر رأسًا آخر' }, headButton(p.look), ' اختر رأسًا');
  head.onclick = heads;
  const shots = files.filter(f => f.path.endsWith('.shot')).map(f => {
    const key = valueOf(f, 'key');
    return f.path.startsWith('studio/') ? [key.slice(5).toUpperCase(), NAMES[key]] : [key, '★ ' + valueOf(f, 'title').replace(/\s*\(.*/, '')];
  }).sort((a, b) => (b[1][0] === '★') - (a[1][0] === '★'));
  const minds = files.filter(f => f.path.endsWith('.ai')).map(f => [valueOf(f, 'key'), CHARACTERS[valueOf(f, 'key')] ?? valueOf(f, 'title')]);
  const like = [...[0, 1, 2, 3, 4, 5].map(m => ['0' + m, 'مثل ' + art.player(0, m).name]), ...RIVALS.map((r, i) => [hex(i + 10), 'مثل لاعبي ' + r[1]])];
  $('player').replaceChildren(
    make('label', { className: 'choice' }, make('span', { textContent: 'اسمه' }), name), head,
    colour('لون الشعر', p.hair, v => { p.hair = v; }, 'كالأصل'), colour('لون البشرة', p.skin, v => { p.skin = v; }, 'كالأصل'),
    make('h3', { textContent: 'قدراته' }),
    slider('اللياقة', 10, 120, 2, p.stamina, v => { p.stamina = v; }, v => v),
    slider('السرعة', -4, 24, 1, p.speed, v => { p.speed = v; }, v => v),
    slider('قوة التسديد', 24, 128, 4, p.power, v => { p.power = v; }, v => v),
    slider('انحناء تسديداته', 0, 8, 1, p.curve, v => { p.curve = v; }),
    slider('يوقف التسديدات', 0, 100, 5, p.trap, v => { p.trap = v; }, v => v + '%'),
    slider('يصل إلى الكرة من بعيد', 0, 40, 2, p.reach, v => { p.reach = v; }),
    make('h3', { textContent: 'شخصيته في اللعب' }),
    choice('يلعب', [['', 'كفريقه الأصلي'], ...minds, ...like], p.ai, v => { p.ai = v; }),
    make('h3', { textContent: 'تسديدته الخاصة' }),
    choice('التسديدة', [['', 'بدون'], ...shots], p.shot, v => { p.shot = v; }));
  if (p.shot) $('player').append(choice('تخرج', [['any', 'في كل تسديدة له'], ['07', 'بعد سبع خطوات جري']], p.when, v => { p.when = v; }));
  if (it.players.length > 6) $('player').append(button('احذف اللاعب', '', () => { it.players.splice(at, 1); at = Math.max(0, at - 1); changed(); }));
}

function draw() {
  at = Math.min(at, it.players.length - 1);
  frame = Math.min(frame, (drawn()?.length ?? 1) - 1);
  $('name').value = it.title;
  $('remove').hidden = !it.key;
  $('kit').replaceChildren(colour('اللون الأساسي', it.kit.main, v => { it.kit.main = v; }), colour('اللون الثاني', it.kit.second, v => { it.kit.second = v; }), colour('البشرة', it.kit.skin, v => { it.kit.skin = v; }),
    choice('الخطة', [['', 'كفريقه الأصلي'], ...files.filter(f => f.path.endsWith('.tactic')).map(f => [valueOf(f, 'key'), PLANS[valueOf(f, 'key')] ?? nameOf(f)])], it.tactic ?? '', v => { it.tactic = v; }),
    choice('صوت أهدافه', [['', 'كالأصل'], ...named('sound'), ...gameTunes(false)], it.cheer ?? '', v => { it.cheer = v; }));
  drawSquad(); drawTools(); drawPlayer(); drawPictures();
}

/* ---- teams to start from, keeping them, trying them ---- */

function starterOf(text, kit, look, path, get) { return starter(text, path, get, face(kit, look)); }
function face(kit, look) {
  const c = make('canvas', { width: 24, height: 24 });
  paintOn(c.getContext('2d'), art.draw({ look }, 0, new Uint8Array(CELL * CELL)), CELL, kit, -20, -6);
  return c;
}
async function write() {
  const faces = new Uint8Array(16 * 21 * it.players.length);
  let ok = true;
  for (const [i, p] of it.players.entries()) {
    faces.set(art.face(p).map(v => v && v < 7 ? 7 + (KIT[v] === 'line' ? 15 : it.kit[KIT[v]]) : v), i * 16 * 21);
    ok = await file('team', `${it.key}_${i + 1}`, 'png', await png(art.sheet(p), 7 * CELL)) && ok;
  }
  return ok && await file('team', it.key + '_f', 'png', await png(faces, 16)) && await file('team', it.key, '', writeTeam(it));
}
$('match').onclick = async () => { if (await save()) tryMatch({ team: it.key, rival: $('rival').value }); };
$('scratch').onclick = () => take(fromNothing());
page = { kind: 'team', draw, light: drawPictures, write, own: t => [face(t.kit, t.players[0].look)], fresh: () => fromGame(0), freshPath: 'g0' };
(async () => {
  if (!(art = await cartridge())) return;
  $('originals').append(starterOf('نيكيتسو', art.kit(0), [1, 0, 0], 'g0', () => fromGame(0)), ...RIVALS.map((r, i) => starterOf(r[1], art.kit(i + 1), [1, i + 1, 0], 'g' + (i + 1), () => fromGame(i + 1))));
  if (art.chr2) $('originals').append(make('h2', { textContent: 'من الجزء الثاني' }), ...Array.from({ length: 15 }, (_, i) => starterOf('فريق ' + (i + 1), art.kit(3), [2, i + 1, 0], 's' + i, () => fromSequel(i + 1))));
  open();
})();
