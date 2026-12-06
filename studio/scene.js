/* scene.js - the story maker: moments one after another, each with its place, who is there, where he goes and what is said.
 *
 * The picture here is made by the rules of recomp/extras/scenes.c, so it is the game's (tests/scene_maker_check.py compares
 * them). A place is a picture made here from the player's cartridge, or his own; `photos` keeps his own with the story. */
'use strict';
const FPS = 60, FADE = 20, STEP = 8, MOMENTS = 32, CROWD = 11, STEPS = 32, LIST = 16, WIDE = 256, HIGH = 240, WORDS = 180;
const GROUNDS = ['عشب', 'تراب', 'خرسانة', 'رمل', 'جليد', 'حجارة'];
const DOES = { stand: ['يقف', [0]], run: ['يركض', [1, 2, 3, 2]], cheer: ['يحتفل', [27, 27, 0, 0]], kick: ['يركل', [15, 15, 19, 19]], reach: ['يمد يديه', [28]],
  tired: ['منحنٍ من التعب', [32]], sit: ['يجلس', [6]], lie: ['ملقى على الأرض', [9]], slide: ['ينزلق', [25]], back: ['يدير ظهره', [18]] };
const FACES = [                                                                 /* who tells the game's own story: his pictures, as he looks to the right or left in them */
  ['ميساكو', false, { stand: [0], run: [0, 1, 0, 2], talk: [0, 3] }, [0, 1, 2, 3, 43, 49]], ['المدير', false, { stand: [4], run: [4, 5, 4, 6], talk: [4, 46] }, [4, 5, 6, 46]],
  ['شينيتشي', true, { stand: [14], run: [10, 11, 12, 13], talk: [14, 47], kick: [15], reach: [7, 7, 8, 9] }, [7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 41, 42, 47]],
  ['كونيو', true, { stand: [25], run: [21, 22, 23, 24], kick: [26], reach: [19, 19, 8, 20] }, [8, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33, 34, 35, 44, 45]],
  ['الكرة', true, { stand: [18], run: [18, 48] }, [18, 48]], ['لاعب خلف الطاولة', true, { stand: [36], talk: [36, 37], cheer: [38, 39], reach: [40] }, [36, 37, 38, 39, 40]]];
const ROOMS = { r0: ['شاشة سوداء', 0, 0], r5: ['ساحة المدرسة', 0, 24], r6: ['غرفة النادي', 6, 22], r6a: ['غرفة النادي، بابها نصف مفتوح', 6, 22, 0xF4BF], r6b: ['غرفة النادي، بابها مفتوح', 6, 22, 0xF4BF, 0xF4E3], r6c: ['غرفة النادي، الجميع ينتبه', 6, 22, 0xF49F], r8: ['بوابة المدرسة', 9, 22], r10: ['غرفة الملابس 1', 4, 23], r11: ['غرفة الملابس 2', 4, 23], r12: ['غرفة الملابس 3', 4, 23],
  r15: ['غرفة الخصوم 1', 4, 23], r16: ['غرفة الخصوم 2', 4, 23], r17: ['غرفة الخصوم 3', 4, 23], r18: ['غرفة الخصوم 4', 4, 23], r19: ['غرفة الخصوم 5', 4, 23] };
const SKY = { morning: ['سطح المدرسة صباحًا', [0x21, 0x31, 0x31, 0x30], 0x11, 0x30], dusk: ['سطح المدرسة عند الغروب', [0x04, 0x15, 0x26, 0x27, 0x37], 0x03, 0x28], night: ['سطح المدرسة ليلًا', [0x0F, 0x01, 0x02, 0x03], 0x0F, 0x28] };
const TUNES = [['', 'تستمر كما هي'], ['none', 'صمت'], ...gameTunes(true, id => id)], SOUNDS = [['', 'بدون'], ...gameTunes(false, id => id)];   /* the game plays the id itself */
let art, held = null, showing = null, who = -1, part = 0;                      /* who is chosen, and which of his steps */

const newId = () => Math.random().toString(36).slice(2, 9);
const man = (team, n, x, y, more) => ({ id: newId(), team, n, x, y, to: null, does: 'stand', size: 1, right: false, ...more });
const moment = (place, men, say = '', more) => ({ place, view: [0, 0], pan: 0, time: 3, men, say: T(say), music: '', sound: '', fade: '', shake: 0, ...more });
const scene = (title, ...moments) => ({ key: '', title, photos: {}, moments });
const READY = [
  ['التحدي', () => scene('التحدي', moment('dusk', [man('00', 1, 70, 170, { right: true }), man('06', 1, 290, 170, { to: [180, 170], does: 'run' })], '', { fade: 'in', time: 2 }),
    moment('dusk', [man('00', 1, 70, 170, { right: true }), man('06', 1, 180, 170, { does: 'reach' })], 'الخصم: الكأس لنا هذا العام!'),
    moment('dusk', [man('00', 1, 70, 170, { right: true, does: 'cheer' }), man('06', 1, 180, 170)], 'القائد: سنرى ذلك في الملعب!'))],
  ['بين الشوطين', () => scene('بين الشوطين', moment('0', [man('00', 1, 128, 120), ...[60, 100, 156, 196].map((x, i) => man('00', i + 2, x, 165, { does: i % 2 ? 'tired' : 'sit', right: x < 128 }))], 'القائد: لم ينتهِ شيء بعد. هيا بنا!', { view: [384, 100] }))],
  ['الأبطال', () => scene('الأبطال', moment('0', [man('00', 1, 128, 170, { does: 'cheer', size: 2 }), ...[40, 80, 180, 220].map((x, i) => man('00', i + 2, x, 160, { does: 'cheer' }))], 'نحن الأبطال!', { view: [384, 100], fade: 'in', sound: '45' }))],
  ['+ من الصفر', () => scene('قصتي', moment('morning', [man('00', 1, 128, 170)]))],
];

/* ---- the game's own stories (studio/originals.js): each one an ordinary story, made from the player's cartridge ---- */

const ORIGINALS = [['البداية', [1, 2]], ['قبل كل مباراة', [...Array(12).keys()].map(i => 0x11 + i)], ['بين الشوطين', [...Array(12).keys()].map(i => 3 + i)],
  ['بعد النهائي', [0x1E, 0x1D]], ['النهاية', [0x0F, 0x10, ...Array.from({ length: 13 }, (_, i) => 0x1F + i)]]];
function originalTitle(id) {
  if (id <= 2) return ['', 'الملعب والكرة', 'غرفة النادي'][id];
  if (id >= 0x11 && id <= 0x1C) return 'قبل مباراة ' + (RIVALS[id - 0x11]?.[1] ?? id - 0x10);
  if (id >= 3 && id <= 0x0E) return 'الشوط الأول ' + (id - 2) + (id === 0x0E ? ' (النهائي)' : '');
  if (id === 0x1E) return 'الفوز بالنهائي';
  if (id === 0x1D) return 'الخسارة في النهائي';
  if (id === 0x0F || id === 0x10) return 'النهاية' + (id === 0x10 ? ' (الطريق الآخر)' : '');
  return 'الخاتمة ' + (id - 0x1E);
}
const MUSIC_ENDS = id => (id >= 3 && id <= 0x0E) || (id >= 0x11 && id <= 0x1C);              /* the game ends these when their music ends */
async function songFrames(id) {                                                /* how long the game's song plays: the engine's /score */
  try { const r = await (await fetch('/score', { method: 'POST', body: 'game-' + hex2(id) })).json(); return r.frames || null; } catch { return null; }
}
async function original(id, as = {}) {                                         /* a copy of story `id`, told as the game tells it (with a score
                                                                                  of 1-0, or the game's state `as`: its words may depend on it) */
  const game = { mine: 1, theirs: 0, round: id >= 3 && id <= 0x0E ? id - 3 : 0, opponent: id >= 0x11 && id <= 0x1C ? id - 0x10 : 0, ...as }, o = new OriginalStories(art);
  const set = o.setting(id, game);
  if (MUSIC_ENDS(id)) game.length = await songFrames(set.music) ?? 600;
  const t = o.tell(id, game), rooms = {}, key = k => `o${hex2(id)}_${k}`;
  t.places.forEach((p, k) => { rooms[key(k)] = { n: t.room & 0x7F, changes: [...t.changes ?? [], ...p.changes], split: p.split ?? t.split }; });
  const look = { kind: t.kind, banks: t.banks, palette: t.palette, count: t.pictures };
  /* where the game changes its people's colours (t.looks), each of them goes on as another, seen from then on (`shown`) */
  const times = [0, ...t.looks.map(l => l.from), Infinity], palettes = [t.palette, ...t.looks.map(l => l.palette)];
  const men = t.actors.flatMap(a => {
    const all = a.steps.map(s => ({ from: [s.x + 32, s.y + 36], for: s.frames, does: 'own', poses: s.poses, holds: s.holds, right: s.right,
      by: s.by ?? [0, 1, 0, 1], after: s.after || undefined, per: s.per > 1 ? s.per : undefined, to: null }));
    let at = 0;
    const when = all.map(s => (at += s.for) - s.for);
    return palettes.map((palette, k) => {
      const mine = all.filter((s, i) => when[i] >= times[k] && when[i] < times[k + 1]);
      if (!mine.length) return null;
      const end = Math.min(times[k + 1], a.until ?? Infinity), [first, ...rest] = mine, shown = times.length > 2 || a.until != null ? [times[k], end === Infinity ? null : end] : undefined;
      return { ...man('story', 1, first.from[0], first.from[1], { look: { ...look, palette } }), ...first, from: undefined, more: rest, shown };
    }).filter(Boolean);
  });
  const rgb = c => NES[c].map(v => v.toString(16).padStart(2, '0')).join('').toUpperCase();
  const music = id === 1 ? '01' : id === 2 || id > 0x1F ? '' : hex2(t.music);
  return { ...scene(originalTitle(id), moment(key(0), men, '', { time: t.frames / FPS, wait: t.end === 'music' && !MUSIC_ENDS(id) ? 'forever' : false, music, fade: t.fade ? `in ${t.fade} game` : '', ink: rgb(t.ink), inks: t.inks.map(k => ({ from: k.from, ink: rgb(k.ink) })), backs: t.places.slice(1).map((p, k) => ({ from: p.from, place: key(k + 1) })),
    words: t.words, cues: t.cues.map(c => ({ frame: c.frame, sound: hex2(c.sound) })) })), font: 'game', letters: 3, grid: true, replaces: id, rooms,
    letter_sound: game.dd & 1 ? 'none' : undefined };                         /* the game's letters are quiet when $DD bit 0 is set (04:9A66) */
}
function library() {
  const mine = madeHere('scene').filter(t => t.replaces != null && t.instead !== false).map(t => t.replaces);
  $('library').replaceChildren(...ORIGINALS.map(([group, ids]) => make('details', {}, make('summary', { textContent: group }),
    ...ids.map(id => {
      const b = make('button', { title: 'افتح نسخة منها لتغيّرها', textContent: originalTitle(id) + (mine.includes(id) ? ' ✎' : '') });
      b.dataset.path = 'original' + id;
      b.onclick = async () => { b.disabled = true; try { take(await original(id), 'original' + id); } finally { b.disabled = false; } };
      return b;
    }))));
}

/* ---- places ---- */

const places = new Map();
const stadiums = () => madeHere('stadium').map(s => [s.key, s.title]);
const placeList = () => [...Object.entries(SKY).map(([k, v]) => [k, v[0]]), ...Object.entries(ROOMS).map(([k, v]) => [k, v[0]]), ...GROUNDS.map((g, i) => [String(i), 'ملعب ' + g]), ...stadiums(), ...Object.keys(it.photos).map((k, i) => [k, 'صورتي ' + (i + 1)])];
function roof([, bands, town, light]) {                                         /* bands of sky, the town behind a fence, and the roof they stand on */
  const c = make('canvas', { width: 512, height: HIGH }), ctx = c.getContext('2d');
  let seed = 7;
  const any = n => { seed = seed * 1103515245 + 12345 & 0x7FFFFFFF; return (seed >> 12) % n; }, box = (v, ...r) => { ctx.fillStyle = css(v); ctx.fillRect(...r); };
  for (let y = 0; y < 130; y += 2) for (let x = 0; x < 512; x += 2) { const p = y / 130 * bands.length; box(bands[Math.min(bands.length - 1, Math.floor(p) + (p % 1 > .7 && (x + y) % 4 === 0))], x, y, 2, 2); }
  if (bands[0] === 0x0F) for (let i = 0; i < 60; i++) box(0x30, any(512), any(70), 1, 1);
  for (let x = 0; x < 512;) {
    const w = 24 + any(28), h = 16 + any(50);
    box(town, x, 130 - h, w, h);
    for (let a = x + 4; a < x + w - 5; a += 8) for (let b = 134 - h; b < 124; b += 8) if (any(5) < 2) box(light, a, b, 3, 4);
    x += w + any(8);
  }
  for (let x = 0; x < 512; x += 12) box(0x10, x, 112, 2, 24);
  for (const y of [112, 123, 134]) box(0x10, 0, y, 512, 1);
  box(0x10, 0, 136, 512, 104); box(0x00, 0, 136, 512, 3);
  for (let y = 150; y < HIGH; y += 12) { box(0x00, 0, y, 512, 1); for (let x = y / 12 % 2 * 14; x < 512; x += 28) box(0x00, x, y, 1, 12); }
  return c;
}
async function picture(src) { const i = new Image(); i.src = src; await i.decode(); return i; }
async function build(place) {
  if (SKY[place]) return roof(SKY[place]);
  if (it.rooms?.[place]) {                                                     /* a room of the game's own story, as its script has changed it */
    const c = make('canvas', { width: WIDE, height: HIGH }), im = new ImageData(WIDE, HIGH), r = it.rooms[place], rows = r.split ? [0, 30] : ROOMS['r' + r.n]?.slice(1, 3) ?? [0, 30];      /* with its banks, all of it */
    art.room(r.n, ...rows, ...r.changes, ...r.split ? [{ split: r.split }] : []).forEach((v, i) => im.data.set([...NES[v], 255], 4 * i));
    c.getContext('2d').putImageData(im, 0, 0);
    return c;
  }
  if (it.photos[place]) { const i = await picture(it.photos[place]), c = make('canvas', { width: i.width, height: i.height }); c.getContext('2d').drawImage(i, 0, 0); return c; }
  if (ROOMS[place]) {
    const c = make('canvas', { width: WIDE, height: HIGH }), im = new ImageData(WIDE, HIGH), [, ...how] = ROOMS[place];
    art.room(parseInt(place.slice(1)), ...how).forEach((v, i) => im.data.set([...NES[v], 255], 4 * i));
    c.getContext('2d').putImageData(im, 0, 0);
    return c;
  }
  const s = madeHere('stadium').find(s => s.key === place), base = s?.base ?? (+place || 0), pal = s?.colours ?? art.groundColours(base), c = make('canvas', { width: 1024, height: 480 }), im = new ImageData(1024, 480);
  art.ground(base).forEach((v, i) => im.data.set([...NES[pal[v >> 2 === 2 ? 4 + (v & 3) : v & 3]], 255], 4 * i));
  c.getContext('2d').putImageData(im, 0, 0);
  if (s?.paint || s?.things.some(t => t.kind === 'big' || t.kind === 'small')) c.getContext('2d').drawImage(await picture(`/file?path=${HOME}stadiums/${place}.png`), 0, 0);
  return c;
}
function placeOf(place) {                                                      /* a canvas, or nothing yet */
  if (!places.has(place)) {
    places.set(place, null);
    build(place).catch(() => build('0')).then(c => { places.set(place, c); drawMap(); drawWhere(); drawTune(); });
  }
  return places.get(place);
}
const detail = place => it.photos[place] ? 2 : 1;
function room(m) {                                                             /* how far its place can be moved about, and where it stands */
  const c = places.get(m.place), low = SKY[m.place] || ROOMS[m.place] || it.rooms?.[m.place] || it.photos[m.place] ? 0 : 64;
  return c ? [c.width / detail(m.place) - WIDE, c.height / detail(m.place) - HIGH, low] : [0, 0, 0];
}
function view(m) {
  const [w, h, low] = room(m), x = inside(m.view[0], 0, w), y = inside(m.view[1], low, h);
  return [x, y, inside(x + m.pan, 0, w)];
}

/* ---- people ---- */

const made = team => madeHere('team').find(t => t.key === team);
const teams = () => [['story', 'قصة اللعبة الأصلية'], ['00', 'نيكيتسو'], ...RIVALS.map(r => ['0' + r[0], r[1]]), ...madeHere('team').map(t => [t.key, t.title])];
const people = team => team === 'story' ? FACES.map(f => f[0]) : made(team)?.players.map(p => p.name) ?? Array.from({ length: team === '00' ? 10 : 6 }, (_, m) => art.name(parseInt(team, 16) || 0, m));
const figures = new Map();
function body(p, f) {
  const id = [p.team, p.n, f, JSON.stringify(p.look ?? '')].join();
  if (!figures.has(id)) {
    const t = made(p.team), n = parseInt(p.team, 16) || 0, c = make('canvas', { width: CELL, height: CELL });
    if (p.team === 'story') { const im = new ImageData(CELL, CELL); art.storyPose(f, p.look).forEach((v, i) => { if (v) im.data.set([...NES[v - 1], 255], 4 * i); }); c.getContext('2d').putImageData(im, 0, 0); }
    else paintOn(c.getContext('2d'), art.draw(t?.players[p.n - 1] ?? { look: [1, n, p.n - 1] }, f, new Uint8Array(CELL * CELL)), CELL, t?.kit ?? art.kit(n));
    figures.set(id, c);
  }
  return figures.get(id);
}
const cast = m => [...m.men].sort((a, b) => stand(m, a, 0).y - stand(m, b, 0).y);        /* who is nearer stands in front */

/* ---- what they do, one thing after another: the first is the man's own, `more` follow ---- */

const steps = p => [p, ...p.more ?? []], plainly = p => !p.more?.length && !p.for && !p.sound && !p.loop;
const able = p => p.look ? { stand: ['يقف', [steps(p)[0].poses?.[0] ?? 0]] } : p.team === 'story' ? Object.fromEntries(Object.entries(FACES[p.n - 1][2]).map(([k, l]) => [k, [k === 'run' ? 'يمشي' : DOES[k]?.[0] ?? 'يتكلم', l]])) : DOES;
const poses = (p, s) => s.does === 'own' && s.poses?.length ? s.poses : (able(p)[s.does] ?? able(p).stand)[1], pace = s => s.does === 'own' ? s.pace ?? STEP : STEP;
const mirror = (p, s) => p.team === 'story' && !p.look ? s.right !== FACES[p.n - 1][1] : s.right;
/* A step `by` moves as the game moves its people: in its first frame and then on every per-th, by[0]/by[1] dots across and
   by[2]/by[3] down each time, whole, as if `after` times before (engine/scene.c eng_step_gone). */
const moved = (s, k, n) => { const m = s.per > 1 ? Math.floor((n + s.per - 1) / s.per) : n, a = s.after ?? 0, [v, d] = k ? [s.by[2], s.by[3]] : [s.by[0], s.by[1]]; return Math.trunc((a + m) * v / d) - Math.trunc(a * v / d); };
const ends = (s, at) => { at = s.from ?? at; return s.by ? [at[0] + moved(s, 0, s.for), at[1] + moved(s, 1, s.for)] : s.to ?? at; };
function start(p, i) {                                                         /* where his step i begins */
  const all = steps(p);
  let at = [p.x, p.y];
  for (let k = 0; k < i && k < all.length; k++) at = ends(all[k], at);
  return all[i]?.from ?? at;
}
function poseAt(l, s, t) {                                                     /* his picture t frames into a step: each for its own time, or `pace` */
  if (!s.holds) return l[Math.floor(t / pace(s)) % l.length];
  let u = t % s.holds.reduce((a, b) => a + b, 0), k = 0;
  while (k + 1 < l.length && u >= s.holds[k]) u -= s.holds[k++];
  return l[k];
}
function origin(m, p) {                                                        /* he goes on with what he was doing: who he was when he began, when, and what comes before */
  let i = it.moments.indexOf(m), gone = 0, q;
  while (p.on && i > 0 && (q = it.moments[i - 1].men.find(o => o.id === p.id))) { m = it.moments[--i]; gone += Math.round(lasts(m)); p = q; }
  return [m, p, gone];
}
const long = (m, p) => steps(p).map(s => s.for ?? Math.max(1, Math.round(m.time * FPS)));
function stand(m, man, t) {                                                    /* `t` frames into moment m: scenes.c has the same */
  const [home, p, gone] = origin(m, man), all = steps(p), time = long(home, p);
  t += gone - (man.shown?.[0] ?? 0);                                            /* one seen from a frame counts his steps from it */
  if (p.loop) t %= time.reduce((a, b) => a + b);
  let i = 0;
  while (i + 1 < all.length && t >= time[i]) t -= time[i++];
  const s = all[i], [x, y] = start(p, i), to = s.to ?? [x, y], k = Math.min(1, t / (plainly(p) ? home.time * FPS : time[i])), l = poses(p, s);
  if (s.by) { const n = t < time[i] ? t + 1 : time[i]; return { p, x: x + moved(s, 0, n), y: y + moved(s, 1, n), pose: poseAt(l, s, t), flip: mirror(p, s) }; }
  return { p, x: x + (to[0] - x) * k, y: y + (to[1] - y) * k, pose: poseAt(l, s, t), flip: mirror(p, s) };
}
function settle(m, p) {                                                        /* from here on he does something new */
  if (!p.on) return;
  const s = stand(m, p, 0);
  Object.assign(p, { on: false, x: Math.round(s.x), y: Math.round(s.y), to: null, does: 'stand', more: undefined, for: undefined, sound: '', loop: false, by: undefined, from: undefined, holds: undefined });
}

/* ---- the picture of a moment, `t` frames into it, S pixels for one of the game's ---- */

function person(ctx, { p, x, y, pose, flip }, S) {
  const s = p.size * S, w = CELL / 2 * s, h = CELL * 9 / 16 * s;
  ctx.save();
  ctx.translate(...p.team === 'story' ? [Math.trunc(x * S - w) + w, Math.trunc(y * S - h) + h] : [Math.trunc(x * S), Math.trunc(y * S)]);
  if (flip) ctx.scale(-1, 1);
  ctx.drawImage(body(p, pose), -w, -h, CELL * s, CELL * s);
  ctx.restore();
}
const KANAS = [...'あいうえおかきくけこさしすせそたちつてとなにぬねのはひふへほまみむめもやゆよらりるれろわをん'], MARKS_OF = { '\u3099': 0x38, '\u309A': 0x39 };
const SIGNS = Object.fromEntries([...' 　、。「」．！？ー♥ぁぃぅぇぉゃゅょっ'].map((c, i) => [c, [0, 0, 0x78, 0x3A, 0x3B, 0x3C, 0x3F, 0x40, 0xDF, 0x79, 0xFF, 0x2F, 0x30, 0x31, 0x32, 0x33, 0x34, 0x35, 0x36, 0x37][i]]));
function letter(c) {                                                           /* the game's own: its tile and the mark above it */
  if (SIGNS[c] !== undefined) return [SIGNS[c], 0];
  if (c >= '' && c <= '') return [c.charCodeAt(0) & 0xFF, 0];         /* the game's own tile, as it is */
  if (/[!-Za-z]/.test(c)) return [c.charCodeAt(0) + (c > 'Z' ? 0x80 : 0xA0), 0];
  const [base, mark] = [...c.normalize('NFD')], kata = base >= 'ァ' && base <= 'ヶ', hira = kata ? String.fromCharCode(base.charCodeAt(0) - 0x60) : base, t = SIGNS[hira] ?? KANAS.indexOf(hira) + 1;
  return t ? [t + (kata ? 0x40 : 0), MARKS_OF[mark] ?? 0] : null;
}
let ink = '#fff';                                                              /* the moment's: the game's own colour of its letters */
function gameWords(ctx, say, S, n, left = 2, y = 25) {                          /* two rows for each line */
  if (!art || it.font !== 'game' || [...say].some(c => c !== '\n' && !place(c) && !letter(c))) return false;
  ctx.fillStyle = ink;
  let x = left;
  for (const c of say) {
    if (!n--) break;
    if (c === '\n') { x = left; y += 2; continue; }
    if (place(c)) { n++; [x, y] = place(c); continue; }                          /* {@C,R} */
    if (x < 32 && y < 30 && !hide?.has(x)) letter(c).forEach((t, k) => { for (let i = 0; i < 64; i++) if (art.letter(t, i & 7, i >> 3)) ctx.fillRect((x * 8 + (i & 7)) * S, ((y - k) * 8 + (i >> 3)) * S, S, S); });
    x++;
  }
  return true;
}
function caption(ctx, s, S) {
  const n = [...s].length;
  if (gameWords(ctx, s, S, n, n < 32 ? Math.floor((33 - n) / 2) : 0, 4)) return;
  ctx.fillStyle = '#00000090'; ctx.fillRect(0, 8 * S, WIDE * S, 32 * S);
  Object.assign(ctx, { fillStyle: '#fff', textAlign: 'center', textBaseline: 'middle', direction: /[֐-ࣿ]/.test(s) ? 'rtl' : 'ltr' });
  let size = 16;
  do ctx.font = `600 ${size * S}px "Segoe UI"`; while (ctx.measureText(s).width > 250 * S && --size > 4);
  ctx.fillText(s, WIDE / 2 * S, 24 * S);
}
const place = c => { const v = c.charCodeAt(0) - 0xE000; return v >= 0 && v < 32 * 30 && [v & 31, v >> 5]; };      /* {@C,R} in written() */
let hide = null;                                                               /* the columns a clear has taken so far (queued) */
function words(ctx, say, S, n) {
  if (gameWords(ctx, say, S, n) || hide) return;
  say = [...say].filter(c => !place(c)).join('');                               /* only the game's letters have places */
  ctx.fillStyle = '#000000d0'; ctx.fillRect(8 * S, WORDS * S, 240 * S, 52 * S);
  ctx.lineWidth = 1.5 * S; ctx.strokeStyle = '#fff'; ctx.strokeRect(8.75 * S, (WORDS + .75) * S, 238.5 * S, 50.5 * S);
  const rtl = (say.match(/[֐-ࣿa-z]/i) ?? ['a'])[0] > 'Ԁ';
  Object.assign(ctx, { fillStyle: '#fff', direction: rtl ? 'rtl' : 'ltr', textAlign: rtl ? 'right' : 'left', textBaseline: 'middle' });
  for (let size = 13; size > 3; size--) {                                        /* as large as fits */
    ctx.font = `600 ${size * S}px "Segoe UI"`;
    const lines = say.split('\n').flatMap(l => l.split(' ').reduce((out, w) => { const a = (out.at(-1) + ' ' + w).trim(); if (ctx.measureText(a).width > 220 * S) out.push(w); else out[out.length - 1] = a; return out; }, ['']));
    if (lines.length * size * 1.33 > 46) continue;
    lines.forEach((l, i) => ctx.fillText(l.slice(0, Math.max(0, n - lines.slice(0, i).join(' ').length)), (rtl ? 238 : 18) * S, (WORDS + 27 + (i - (lines.length - 1) / 2) * size * 1.33) * S));
    return;
  }
}
const placeAt = (m, t) => [{ from: 0, place: m.place }, ...m.backs ?? []].findLast(b => b.from <= t).place;      /* it changes at given frames */
const WORD = /\{(\d+)\}|(\{\/\})|\{@(\d+),(\d+)\}|\{wipe \w+\}|([^{]|\{)/gu;   /* {N} a pause, {/} a new line, {@C,R} a place, {wipe top} */
function written(w, t, shown) {                                                /* words from a frame: a letter every 3 frames, {N} N more, {/} a new line */
  let out = '', f = w.frame, k = 0;                                             /* shown: when each letter is seen instead (queued) */
  for (const [, pause, line, col, row, c] of w.text.matchAll(WORD)) {
    if (pause) f += +pause; else if (line) out += '\n'; else if (col !== undefined) out += String.fromCharCode(0xE000 + 32 * +row + +col);
    else if (c !== undefined) { if ((shown ? shown[k] : f) > t) break; out += c; f += it.letters || 3; k++; }
  }
  return out;
}
/* The game's letters go through its queue, as the engine's (recomp/extras/scenes.c, queue_for): a letter costs 15 a tile,
   the box's clear (`words = F`) 27 columns of 18 from column 2, the line above's (`{wipe top}`) 29 of 16 from column 0, and
   120 go through a frame, in order. The frames (and sounds) stay the script's; this is when each is seen. */
const queues = new WeakMap();
function queued(m) {
  const key = JSON.stringify([m.words, it.letters]);
  if (queues.get(m)?.key === key) return queues.get(m);
  const entries = [], out = { key, start: [], shown: [], gone: [], wipe: [] };
  m.words.forEach((w, i) => {
    const wipe = !w.text ? 1 : w.text === '{wipe top}' ? 2 : 0;
    out.wipe[i] = wipe; out.shown[i] = []; out.gone[i] = [];
    if (wipe) { for (let c = wipe === 1 ? 2 : 0; c <= 28; c++) entries.push({ frame: w.frame, cost: wipe === 1 ? 18 : 16, i, column: c }); return; }
    let f = w.frame, k = 0;
    for (const [, pause, , , , c] of w.text.matchAll(WORD)) {
      if (pause) f += +pause;
      else if (c !== undefined) { for (let j = 0; j < (letter(c)?.[1] ? 2 : 1); j++) entries.push({ frame: f, cost: 15, i, k }); out.shown[i][k++] = 0; f += it.letters || 3; }
    }
  });
  entries.sort((a, b) => a.frame - b.frame);                                    /* (stable) */
  for (let n = 0, g = entries[0]?.frame ?? 0; n < entries.length; g++) {
    g = Math.max(g, entries[n].frame);
    for (let budget = 120; n < entries.length && entries[n].frame <= g && entries[n].cost <= budget; n++) { budget -= entries[n].cost; entries[n].done = g; }
  }
  for (const e of entries) {
    if (e.column !== undefined) out.gone[e.i][e.column] = e.done; else out.shown[e.i][e.k] = Math.max(out.shown[e.i][e.k], e.done);
    out.start[e.i] = Math.min(out.start[e.i] ?? Infinity, e.done);
  }
  m.words.forEach((w, i) => { out.start[i] ??= w.frame; });
  queues.set(m, out);
  return out;
}
function paint(ctx, m, t, S, edit) {
  const c = placeOf(placeAt(m, t)), length = m.time * FPS, k = Math.min(1, t / length), [x, y, end] = view(m), whole = it.grid ? Math.floor : v => v, [fade, slow = FADE] = m.fade.split(' '), shake = m.shake && t < length ? (t & 2 ? 1 : -1) * m.shake : 0, d = detail(m.place);
  ctx.imageSmoothingEnabled = false;
  ctx.fillStyle = '#000'; ctx.fillRect(0, 0, WIDE * S, HIGH * S);
  if (c) ctx.drawImage(c, Math.trunc(whole(-(x + (end - x) * k)) * S), (shake - y) * S, c.width / d * S, c.height / d * S);
  for (const p of cast(m)) {
    if (p.shown && (t < p.shown[0] || (p.shown[1] != null && t >= p.shown[1]))) continue;
    if (edit && !p.on && (plainly(p) || p === m.men[who])) steps(p).forEach((s, i) => { if (s.to) { ctx.globalAlpha = .45; person(ctx, { p, x: s.to[0], y: s.to[1], pose: poses(p, s)[0], flip: mirror(p, s) }, S); ctx.globalAlpha = 1; } });
    const s = stand(m, p, t);
    person(ctx, { ...s, x: whole(s.x), y: whole(s.y) + shake }, S);
  }
  ink = m.ink ? '#' + (m.inks?.findLast(k => k.from <= t)?.ink ?? m.ink) : '#fff';
  if (m.caption) caption(ctx, m.caption, S);
  if (m.say) words(ctx, m.say, S, edit || !it.letters ? 1e9 : Math.floor(t / it.letters) + 1);
  const w = m.words?.findLast(w => w.frame <= t) ?? (edit ? m.words?.[0] : null);
  if (!edit && w && it.font === 'game' && art) {                               /* through the game's queue */
    const q = queued(m), i = q.start.findLastIndex(s => s <= t), at = q.wipe[i] ? i - 1 : i;
    if (at >= 0 && !q.wipe[at]) {
      hide = q.wipe[i] ? new Set(q.gone[i].flatMap((g, c) => g <= t ? [c] : [])) : null;
      words(ctx, written(m.words[at], t, q.shown[at]), S, 1e9);
      hide = null;
    }
  } else if (w?.text && !/^\{wipe /.test(w.text)) words(ctx, written(w, edit ? 1e9 : t), S, 1e9);
  if (m.fade.split(' ')[2] === 'game') {                                       /* the game's steps, as the engine: recomp/extras/scenes.c */
    let level = 3;
    if (!edit && /in|both/.test(fade) && t < slow) { const left = slow - t; level = left > 6 ? -1 : 3 - Math.floor((left + 1) / 2); }
    if (!edit && /out|both/.test(fade) && !waits(m) && t + +slow >= length) { const u = t - (length - slow); level = Math.min(level, u >= 6 ? -1 : 2 - Math.floor(u / 2)); }
    if (level < 3) gameFade(ctx, level, S);
    return;
  }
  const dark = edit ? 0 : Math.max(/in|both/.test(fade) && t < slow ? 1 - t / slow : 0, /out|both/.test(fade) && !waits(m) ? Math.min(1, (t + +slow - length) / slow) : 0);
  if (dark > 0) { ctx.fillStyle = `rgba(0,0,0,${dark})`; ctx.fillRect(0, 0, WIDE * S, HIGH * S); }
}
const NES_OF = new Map(NES.map((c, i) => [c[0] << 16 | c[1] << 8 | c[2], i]).reverse());           /* the first of equal colours */
function gameFade(ctx, level, S) {                                            /* each colour at most `level` bright, black below 0 */
  const im = ctx.getImageData(0, 0, WIDE * S, HIGH * S), d = im.data;
  for (let i = 0; i < d.length; i += 4) {
    const v = NES_OF.get(d[i] << 16 | d[i + 1] << 8 | d[i + 2]);
    const to = level < 0 ? NES[0x0F] : v === undefined ? d.slice(i, i + 3).map(c => c * (level + 1) / 4) : v >> 4 > level && (v & 15) < 14 ? NES[level << 4 | v & 15] : null;
    if (to) d.set([to[0], to[1], to[2]], i);
  }
  ctx.putImageData(im, 0, 0);
}

/* ---- the stage, and a hand on it ---- */

const inside = (v, low, high) => Math.round(Math.max(low, Math.min(high, v))), flag = p => { const [x, y] = start(p, part); return steps(p)[part].to ?? [inside(x + (x < 200 ? 26 : -26), 2, 250), y]; };
function drawMap() {
  const ctx = $('map').getContext('2d'), m = it.moments[at], S = 4, p = m.men[who];
  if (showing) return;
  paint(ctx, m, 0, S, true);
  if (!p) return;
  const s = stand(m, p, 0), [x, y] = flag(p), h = 34 * p.size;
  ctx.strokeStyle = '#fff'; ctx.lineWidth = 4; ctx.setLineDash([12, 8]);
  ctx.strokeRect((s.x - 13 * p.size) * S, (s.y - h) * S, 26 * p.size * S, (h + 3) * S);
  if (p.on) { ctx.setLineDash([]); return; }
  ctx.beginPath(); ctx.moveTo(p.x * S, p.y * S); for (const q of steps(p)) if (q.to) ctx.lineTo(q.to[0] * S, q.to[1] * S); ctx.stroke();
  ctx.setLineDash([]);
  ctx.fillStyle = '#fff'; ctx.fillRect(x * S - 3, (y - 14) * S, 6, 14 * S);
  ctx.fillStyle = '#ff8433'; ctx.beginPath(); ctx.moveTo(x * S + 3, (y - 14) * S); ctx.lineTo((x + 10) * S, (y - 10) * S); ctx.lineTo(x * S + 3, (y - 6) * S); ctx.fill();
}
const under = e => { const r = $('map').getBoundingClientRect(); return [(e.clientX - r.x) / r.width * WIDE, (e.clientY - r.y) / r.height * HIGH]; };
$('map').onpointerdown = e => {
  if (showing) { stop(); return; }
  const [x, y] = under(e), m = it.moments[at], p = m.men[who], f = p && !p.on && flag(p), near = (p, X, Y) => Math.abs(x - X) < 13 * p.size && y < Y + 4 && y > Y - 34 * p.size, over = p => { const s = stand(m, p, 0); return near(p, s.x, s.y) || !p.on && steps(p).some(s => s.to && near(p, ...s.to)); };
  $('map').setPointerCapture(e.pointerId);
  if (f && x > f[0] - 5 && x < f[0] + 12 && y > f[1] - 17 && y < f[1] + 4) { held = { p, flag: true }; return; }
  if (!p || !over(p)) who = m.men.indexOf(cast(m).findLast(over));                /* the chosen one, even behind others */
  const q = m.men[who], [vx, vy] = view(m), s = q && stand(m, q, 0);
  if (q !== p) part = 0;
  held = q ? { p: q, m0: m, dx: s.x - x, dy: s.y - y } : { m, x: vx + x, y: vy + y };
  drawThing(); drawMap();
};
$('map').onpointermove = e => {
  if (!held) return;
  const [x, y] = under(e), p = held.p;
  if (held.m) { const [w, h, low] = room(held.m); held.m.view = [inside(held.x - x, 0, w), inside(held.y - y, low, h)]; }
  else if (held.flag) {
    const go = [inside(x, -30, 286), inside(y, 20, HIGH)], s = steps(p)[part], from = start(p, part);
    s.to = Math.hypot(go[0] - from[0], go[1] - from[1]) < (p.more?.length ? 1 : 5) ? null : go;
    if (s.to && s.does === 'stand') s.does = 'run';
    if (s.to && s.to[0] !== from[0]) s.right = s.to[0] > from[0];
  } else if (!p.on || Math.hypot(x + held.dx - stand(held.m0, p, 0).x, y + held.dy - stand(held.m0, p, 0).y) > 3) {
    settle(held.m0, p);
    const was = [p.x, p.y];
    p.x = inside(x + held.dx, -30, 286); p.y = inside(y + held.dy, 20, HIGH);
    for (const s of steps(p)) for (const k of ['to', 'from']) if (s[k] && (k === 'from' || !s.by)) s[k] = [s[k][0] + p.x - was[0], s[k][1] + p.y - was[1]];
  }
  drawMap();
};
$('map').onpointerup = () => { if (held) { held = null; changed(); } };
function nudge(e, dx, dy) {                                                     /* the arrows: a dot at a time; with Shift, his flag */
  const m = it.moments[at], p = m.men[who];
  if (!p) return;
  e.preventDefault();
  if (e.shiftKey) { const s = steps(p)[part]; if (s.to && !p.on) s.to = [s.to[0] + dx, s.to[1] + dy]; }
  else { settle(m, p); p.x += dx; p.y += dy; for (const s of steps(p)) for (const k of ['to', 'from']) if (s[k]) s[k] = [s[k][0] + dx, s[k][1] + dy]; }
  changed();
}
function drop() { if (it.moments[at].men[who]) { it.moments[at].men.splice(who, 1); who = -1; changed(); } }
addEventListener('keydown', e => {
  if (e.target.matches('input:not([type=checkbox]), textarea, select')) return;
  const way = { ArrowLeft: [-1, 0], ArrowRight: [1, 0], ArrowUp: [0, -1], ArrowDown: [0, 1] }[e.code];
  if (e.code === 'Delete') drop(); else if (way) nudge(e, ...way);
});

/* ---- showing it here ---- */

const waits = m => m.say && m.wait !== false, lasts = m => m.time * FPS + (waits(m) ? 60 + (3 + (it.letters ?? 0)) * m.say.length : 0);              /* here nobody presses a button: time to read it */
function stop() { showing = null; $('play').textContent = 'شغّلها من هنا'; drawAll(); }
function show(now) {
  if (!showing) return;
  showing.from ??= now;
  const t = Math.floor((now - showing.from) / 1000 * FPS), m = it.moments[at];
  if (t < lasts(m)) paint($('map').getContext('2d'), m, t, 4);
  else if (at + 1 < it.moments.length) { at++; showing.from = now; drawWhere(); }
  else { stop(); return; }
  requestAnimationFrame(show);
}
$('play').onclick = () => {
  if (showing) { stop(); return; }
  if (at === it.moments.length - 1) at = 0;
  showing = {}; $('play').textContent = 'أوقف'; drawWhere(); requestAnimationFrame(show);
};

/* ---- moments, words and numbers ---- */

const after = m => ({ ...structuredClone(m), say: '', music: '', sound: '', fade: '', shake: 0, pan: 0, view: [view(m)[2], view(m)[1]],       /* the story goes on from where they are */
  men: m.men.map(p => {
    p.id ??= newId();
    const [home, q, gone] = origin(m, p), end = stand(m, p, lasts(m)), s = steps(q).at(-1);
    if (q.loop || !plainly(q) && gone + lasts(m) < long(home, q).reduce((a, b) => a + b)) return { ...structuredClone(p), on: true };
    return { ...man(q.team, q.n, Math.round(end.x), Math.round(end.y)), id: p.id, size: q.size, right: s.right, does: s.does === 'run' && s.to ? 'stand' : s.does, ...(s.does === 'own' && { poses: s.poses, pace: s.pace }) };
  }) });
function drawWhere() {
  const all = it.moments;
  $('where').replaceChildren(...all.map((m, i) => {
    const c = make('canvas', { width: WIDE, height: HIGH }), b = make('button', { title: 'لقطة ' + (i + 1), className: i === at ? 'on' : '' }, c, String(i + 1));
    paint(c.getContext('2d'), m, 0, 1, true);
    b.onclick = () => { if (showing) stop(); at = i; who = -1; drawAll(); };
    return b;
  }), ...(all.length < MOMENTS ? [button('+ لقطة', 'تكمل القصة من حيث وصلوا', () => { all.splice(++at, 0, after(all[at - 1])); who = -1; changed(); }, 'add')] : []),
  ...(all.length > 1 ? [Object.assign(button('▶', 'قدّم اللقطة', () => { [all[at - 1], all[at]] = [all[at], all[at - 1]]; at--; changed(); }), { disabled: !at }),
    Object.assign(button('◀', 'أخّر اللقطة', () => { [all[at + 1], all[at]] = [all[at], all[at + 1]]; at++; changed(); }), { disabled: at === all.length - 1 }),
    button('✕', 'احذف اللقطة', () => { all.splice(at, 1); at = Math.max(0, at - 1); who = -1; changed(); })] : []));
}
function drawThing() {
  const m = it.moments[at], p = m.men[who], add = button('+ لاعب', '', () => {
    const was = p ?? m.men.at(-1) ?? man('00', 0, 100, 170);
    who = m.men.push(man(was.team, was.n % people(was.team).length + 1, inside(was.x + 34, 10, 246), was.y, { size: was.size, right: was.right })) - 1; part = 0; changed();
  });
  if (!p) { $('thing').replaceChildren(...m.men.map((p, i) => button(p.look ? 'شخص ' + (i + 1) : people(p.team)[p.n - 1] ?? '', 'اختره', () => { who = i; part = 0; drawAll(); }, 'man')), ...(m.men.length < CROWD ? [add] : []), make('small', { textContent: 'انقر لاعبًا لتغيّره، واسحبه إلى مكانه. واسحب المكان نفسه لترى جزءًا آخر منه.' })); return; }
  const before = at && it.moments[at - 1].men.some(o => p.id && o.id === p.id), goes = before ? [tick('يكمل ما كان يفعله', !!p.on, v => { if (v) p.on = true; else settle(m, p); part = 0; })] : [];
  if (p.on) { $('thing').replaceChildren(...goes, ...(m.men.length < CROWD ? [add] : []), button('احذفه', 'Delete', drop), make('small', { textContent: 'اسحبه ليبدأ شيئًا جديدًا من هنا.' })); return; }
  const all = steps(p), s = all[part = Math.min(part, all.length - 1)], fit = () => { for (const s of all) { s.poses = undefined; if (!able(p)[s.does]) s.does = 'stand'; } };
  const own = s.by ? [make('small', { textContent: 'يتحرك هنا كما يحركه الجهاز.' }), button('حرّكه أنا بالعلم', 'تصير الخطوة انتقالًا عاديًا إلى نهايتها', () => {
    const i = part, end = ends(s, start(p, i)); Object.assign(s, { to: end, by: undefined, after: undefined, per: undefined }); if (i) s.from = undefined; changed(); })] : [];
  $('thing').replaceChildren(...(p.look ? [make('small', { textContent: 'من قصة اللعبة الأصلية' })] : [choice('من فريق', teams(), p.team, v => { p.team = v; p.n = Math.min(p.n, people(v).length); fit(); }), choice('اللاعب', people(p.team).map((t, i) => [i + 1, t]), p.n, v => { p.n = +v; if (p.team === 'story') fit(); })]),
    ...own,
    slider('حجمه', 1, 4, .5, p.size, v => { p.size = v; }, v => v === 1 ? 'عادي' : '× ' + v), ...goes,
    make('div', { className: 'steps' }, ...(all.length > 1 ? all.map((_, i) => button(String(i + 1), 'خطوة ' + (i + 1), () => { part = i; drawAll(); }, i === part ? 'on' : '')) : []),
      ...(all.length < STEPS ? [button('+ ثم…', 'شيء آخر يفعله بعد ذلك', () => { p.for ??= Math.round(m.time * FPS / 2); p.more = [...p.more ?? [], { to: null, does: 'stand', right: all.at(-1).right, for: 60 }]; part = all.length; changed(); })] : []),
      ...(part ? [button('احذف الخطوة', '', () => { p.more.splice(part - 1, 1); part--; changed(); })] : [])),
    choice('ماذا يفعل', [...Object.entries(able(p)).map(([k, d]) => [k, d[0]]), ['own', 'حركة أختار صورها']], s.does, v => { s.does = v; }), tick('ينظر يمينًا', s.right, v => { s.right = v; }),
    ...(all.length > 1 ? [seconds('كم يستغرق', (s.for ?? 60) / FPS, v => { s.for = Math.max(1, Math.round(v * FPS)); }), choice('صوته', [...SOUNDS, ...named('sound')], s.sound ?? '', v => { s.sound = v; }), tick('يعيدها كلها', !!p.loop, v => { p.loop = v; })] : []),
    ...(s.does === 'own' ? [strip(p, s)] : []),
    ...(m.men.length < CROWD ? [add] : []), button('احذفه', 'Delete', drop), make('small', { textContent: s.to ? 'أعد العلم إليه ليبقى مكانه.' : 'اسحب العلم إلى حيث تريده أن يذهب.' }));
}
function seconds(label, value, set) {
  const i = make('input', { type: 'number', min: 0, max: 600, step: .5, value: +value.toFixed(2) });
  i.onchange = () => { if (i.value > 0) set(+i.value); changed(); };
  return make('label', { className: 'choice' }, make('span', { textContent: label }), i);
}
function strip(p, s) {                                                         /* his pictures: a click puts one after the others */
  const list = s.poses ??= [...poses(p, { ...s, does: 'stand' })], all = p.look ? Array.from({ length: p.look.count }, (_, i) => i) : p.team === 'story' ? FACES[p.n - 1][3] : Array.from({ length: POSES }, (_, i) => i);
  const one = (f, title, fn) => { const b = button('', title, fn), c = make('canvas', { width: 40, height: 40 }); c.getContext('2d').drawImage(body(p, f), 12, 4, 40, 40, 0, 0, 40, 40); b.append(c); b.dataset.pose = f; return b; };
  return make('div', { className: 'strip' }, make('small', { textContent: 'حركته: انقر صورة لحذفها' }), make('div', { className: 'mine' }, ...list.map((f, i) => one(f, 'احذفها', () => { if (list.length > 1) { list.splice(i, 1); s.holds?.splice(i, 1); changed(); } }))),
    seconds('تبقى كل صورة', pace(s) / FPS, v => { s.pace = Math.max(1, Math.min(240, Math.round(v * FPS))); }), make('small', { textContent: 'انقر صورة لتأتي بعدها' }),
    make('div', { className: 'every' }, ...all.map(f => one(f, 'أضفها', () => { if (list.length < (s.holds ? 64 : LIST)) { list.push(f); s.holds?.push(pace(s)); changed(); } }))));
}
function drawTune() {
  const m = it.moments[at], [w] = room(m);
  $('tune').replaceChildren(make('h2', { textContent: 'المكان' }), choice('أين', placeList(), m.place, v => { m.place = v; m.view = SKY[v] || ROOMS[v] || it.photos[v] ? [0, 0] : [384, 100]; m.pan = 0; }),
    ...(w ? [slider('تتحرك الصورة', -128, 128, 16, m.pan, v => { m.pan = v; }, v => v ? (v > 0 ? 'يمينًا ' : 'يسارًا ') + Math.abs(v) : 'ثابتة')] : []),
    make('label', { className: 'file' }, 'استخدم صورة من جهازك…', Object.assign(make('input', { type: 'file', accept: 'image/*' }), { onchange: e => photo(e.target.files[0]) })),
    make('h2', { textContent: 'الوقت' }), seconds('مدة اللقطة بالثواني', m.time, v => { m.time = v; }),
    ...(m.say ? [tick('تنتظر حتى يُقرأ الكلام', m.wait !== false, v => { m.wait = v; })] : []),
    ...(it.replaces != null ? [make('h2', { textContent: 'قصة اللعبة الأصلية' }), tick('تُعرض في اللعبة بدل الأصلية', it.instead !== false, v => { it.instead = v; })] : []),
    make('h2', { textContent: 'الكلام في القصة كلها' }), choice('حروفه', [['', 'حديثة'], ['game', 'حروف اللعبة (إنجليزي وياباني)']], it.font ?? '', v => { it.font = v; }),
    choice('يظهر', [['0', 'دفعة واحدة'], ['3', 'حرفًا حرفًا']], it.letters ?? 0, v => { it.letters = +v; }),
    choice('صوت كل حرف', [['', 'صوت حروف اللعبة'], ['none', 'بلا صوت'], ...SOUNDS.slice(1)], it.letter_sound ?? '', v => { it.letter_sound = v || undefined; }),
    make('h2', { textContent: 'ما يُسمع' }), choice('الموسيقى', [...TUNES, ...named('song')], m.music, v => { m.music = v; }), choice('صوت', [...SOUNDS, ...named('sound')], m.sound, v => { m.sound = v; }),
    make('h2', { textContent: 'الصورة' }), make('label', { className: 'choice' }, make('span', { textContent: 'عنوان فوقها' }), Object.assign(make('input', { maxLength: 40, value: m.caption ?? '' }), { oninput: e => { m.caption = e.target.value; changed(false); }, onchange: drawAll })), choice('السواد', [['', 'بدون'], ['in', 'تبدأ منه'], ['out', 'تنتهي إليه'], ['both', 'منه وإليه'], ['in 8', 'تبدأ منه سريعًا'], ['out 8', 'تنتهي إليه سريعًا'], ['both 8', 'منه وإليه سريعًا']], m.fade, v => { m.fade = v; }), slider('اهتزاز', 0, 8, 1, m.shake, v => { m.shake = v; }), tick('حركة بالنقاط كالجهاز القديم', !!it.grid, v => { it.grid = v; }));
}
async function photo(f) {                                                       /* as much of it as fills the screen, kept with the story */
  if (!f) return;
  let i;
  try { i = await createImageBitmap(f); } catch { say('لم نستطع فتح هذه الصورة', true); return; }
  const c = make('canvas', { width: 2 * WIDE, height: 2 * HIGH }), k = Math.max(c.width / i.width, c.height / i.height);
  c.getContext('2d').drawImage(i, (c.width - i.width * k) / 2, (c.height - i.height * k) / 2, i.width * k, i.height * k);
  for (const k in it.photos) if (!it.moments.some(m => m.place === k)) delete it.photos[k];
  const id = 'photo' + (1 + Math.max(0, ...Object.keys(it.photos).map(k => +k.slice(5))));
  it.photos[id] = c.toDataURL('image/jpeg', .8);
  Object.assign(it.moments[at], { place: id, view: [0, 0], pan: 0 });
  places.delete(id); changed();
}
$('words').oninput = () => { it.moments[at].say = $('words').value; changed(false); };
$('words').onchange = drawAll;

/* ---- its files ---- */

async function write() {
  const used = [...new Set(it.moments.flatMap(m => [m.place, ...(m.backs ?? []).map(b => b.place)]))], out = [`key = ${it.key}`, `title = ${plain(it.title, 60)}`, ...['font', 'letters', 'letter_sound'].filter(k => it[k]).map(k => `${k} = ${it[k]}`), ...(it.grid ? ['grid = yes'] : []),
    ...(it.replaces != null && it.instead !== false ? [`replaces = ${hex2(it.replaces)}`] : [])];
  const looks = [...new Set(it.moments.flatMap(m => m.men.filter(p => p.look).map(p => JSON.stringify(p.look))))];
  for (const [i, p] of used.entries()) {
    const c = await build(p).catch(() => build('0'));
    places.set(p, c);
    if (!await file('scene', it.key + '_' + i, 'png', await new Promise(done => c.toBlob(done)))) return false;
  }
  if (it.moments.some(m => m.men.some(p => p.team === 'story' && !p.look))) {               /* who tells the game's own story, a picture beside the other */
    const c = make('canvas', { width: 50 * CELL, height: CELL });
    for (let f = 0; f < 50; f++) c.getContext('2d').drawImage(body({ team: 'story', n: 1 }, f), f * CELL, 0);
    if (!await file('scene', it.key + '_cast', 'png', await new Promise(done => c.toBlob(done)))) return false;
  }
  for (const [j, l] of looks.entries()) {                                       /* the pictures of a story of the game's own kind, side by side */
    const look = JSON.parse(l), c = make('canvas', { width: look.count * CELL, height: CELL });
    for (let f = 0; f < look.count; f++) c.getContext('2d').drawImage(body({ team: 'story', n: 1, look }, f), f * CELL, 0);
    if (!await file('scene', it.key + '_look' + j, 'png', await new Promise(done => c.toBlob(done)))) return false;
  }
  for (const [i, m] of it.moments.entries()) {
    const [x, y, end] = view(m), before = i ? cast(it.moments[i - 1]) : [];
    const backs = m.backs ?? [], until = k => k < backs.length ? ` until ${backs[k].from}` : '';
    out.push('', '[moment]', `time = ${m.time}`, `picture = ${it.key}_${used.indexOf(m.place)}.png at ${-x} ${-y}` + (end !== x ? ` to ${-end} ${-y}` : '') + (detail(m.place) === 2 ? ' size 0.5' : '') + until(0));
    backs.forEach((b, k) => out.push(`picture = ${it.key}_${used.indexOf(b.place)}.png at ${-x} ${-y} from ${b.from}` + until(k + 1)));
    for (const man of cast(m)) {
      const [home, p] = origin(m, man), tale = p.team === 'story', go = ([x, y]) => `${x - (tale ? 32 * p.size : 0)} ${y - (tale ? 36 * p.size : 0)}`, time = long(home, p);
      const list = s => poses(p, s).map((f, k) => s.holds ? f + '/' + s.holds[k] : f).join(' '), how = s => ` pose ${list(s)}` + (pace(s) !== STEP ? ` every ${pace(s)}` : '');
      out.push((p.look ? `picture = ${it.key}_look${looks.indexOf(JSON.stringify(p.look))}.png steps ${p.look.count}` : tale ? `picture = ${it.key}_cast.png steps 50` : `player = ${p.team} ${p.n}`) + ` at ${go([p.x, p.y])}` + (plainly(p) && man === p && p.to ? ` to ${go(p.to)}` : '') + how(p) + (p.size !== 1 ? ` size ${p.size}` : '') + (mirror(p, p) ? ' right' : '')
        + (p.shown ? ` from ${p.shown[0]}` + (p.shown[1] != null ? ` until ${p.shown[1]}` : '') : ''));
      if (plainly(p) && man === p) continue;
      steps(p).forEach((s, i) => out.push(`step = ${time[i]} to ${go(s.by ? start(p, i) : s.to ?? start(p, i))}` + (s.by ? ` by ${s.by[0]}/${s.by[1]} ${s.by[2]}/${s.by[3]}` + (s.after ? ` after ${s.after}` : '') + (s.per > 1 ? ` per ${s.per}` : '') : '')
        + ` pose ${list(s)} every ${pace(s)} ${mirror(p, s) ? 'right' : 'left'}` + (s.sound ? ` sound ${s.sound}` : '')));
      if (p.loop) out.push('loop = yes');
      if (man !== p) out.push(`on = ${before.findIndex(o => o.id === man.id) + 2}`);
    }
    for (const k of ['music', 'sound', 'fade', 'shake', 'ink']) if (m[k]) out.push(`${k} = ${m[k]}`);
    for (const k of m.inks ?? []) out.push(`ink = ${k.ink} from ${k.from}`);
    for (const c of m.cues ?? []) out.push(`sound = ${c.sound} at ${c.frame}`);
    for (const w of m.words ?? []) {                                            /* none: the words are wiped; blanks before are letters too */
      const say = plain(w.text, 1000) && plain('.' + w.text.trimEnd() + '.', 1000).slice(1, -1);
      out.push(`words = ${w.frame}${say ? ' ' + say : ''}`);
    }
    if (plain(m.caption ?? '', 120)) out.push(`caption = ${plain(m.caption, 120)}`);
    for (const l of m.say.split('\n')) if (plain(l, 400)) out.push(`say = ${'\u3000'.repeat(l.length - l.trimStart().length)}${plain(l, 400)}`);       /* a line may begin further in */
    if (m.say && m.wait === false) out.push('wait = no');
    if (m.wait === 'forever') out.push('wait = forever');
  }
  return file('scene', it.key, '', out.join('\n') + '\n');
}
let shown;
function draw() {
  const m = it.moments[at = Math.min(at, it.moments.length - 1)];
  if (shown !== it.photos) { shown = it.photos; for (const k of places.keys()) if (/^photo/.test(k)) places.delete(k); }
  $('name').value = it.title; $('remove').hidden = !it.key; $('words').value = m.say;
  if (!m.men[who]) who = -1;
  drawWhere(); drawThing(); drawTune(); drawMap();
}
$('match').onclick = async () => { if (await save()) tryMatch({ rival: $('rival').value, before: it.key }); };
page = { kind: 'scene', draw, light: () => { drawMap(); drawWhere(); }, write, own: () => [], fresh: READY[0][1], freshPath: 'r0', listed: () => { if (art) library(); } };
(async () => {
  if (!(art = await cartridge())) return;
  $('originals').append(...READY.map(([t, get], i) => starter(t, 'r' + i, get)));
  library();
  open();
})();
