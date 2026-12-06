/* sound.js - the sound maker: a line drawn with the mouse is how high the sound is, another how deep its noise is.
 *
 * { tone, noise } have a value for each of 48 moments, or null where they are silent: a piano's note, and the console's
 * noise (0 high - 15 low). The game's own sound driver plays it, here (POST /hear) as in a match. */
'use strict';
const LONG = 48, LOW = 48, HIGH = 95, W = 960, TONES = 288, GAP = 12, HISS = 96, DEEP = 15;
const WAVES = [['12', 'رفيع'], ['25', 'لامع'], ['50', 'ناعم'], ['tri', 'عميق']];
const NAMES12 = ['c', 'c+', 'd', 'd+', 'e', 'f', 'f+', 'g', 'g+', 'a', 'a+', 'b'];
let tool = 'draw', held = null, speaker;

/* ---- sounds to start from ---- */

const curve = (n, f) => Array.from({ length: LONG }, (_, i) => i < n ? Math.round(f(i / n, i)) : null), none = () => Array(LONG).fill(null);
const some = (a, b) => a + Math.random() * (b - a);
const effect = (title, tone, noise, more) => ({ key: '', title, wave: '25', speed: 1, loud: 15, end: 4, tone, noise, ...more });
const READY = [
  ['ليزر', () => { const a = some(84, 95), n = some(14, 30); return effect('ليزر', curve(n, t => a - (a - 50) * t), none()); }],
  ['قفزة', () => { const a = some(52, 62), n = some(12, 22); return effect('قفزة', curve(n, t => a + 26 * t * t), none(), { wave: '50' }); }],
  ['جائزة', () => { const a = Math.round(some(72, 80)); return effect('جائزة', curve(32, (t, i) => i < 8 ? a : a + 5), none(), { end: 1 }); }],
  ['انفجار', () => { const a = some(2, 6); return effect('انفجار', none(), curve(46, t => a + (DEEP - a) * Math.sqrt(t)), { speed: 2, end: 2 }); }],
  ['ضربة', () => { const a = some(60, 70); return effect('ضربة', curve(10, t => a - 14 * t), curve(14, t => 3 + 10 * t), { end: 6 }); }],
  ['صفّارة إنذار', () => { const n = some(1.5, 4); return effect('صفّارة إنذار', curve(48, t => 74 + 8 * Math.sin(2 * Math.PI * n * t)), none(), { wave: '50', speed: 2, end: 12 }); }],
];

/* ---- its file ---- */

function lines(list, name) {                                                    /* frames, pitch, volume; what stays the same is one line */
  const n = list.findLastIndex(v => v !== null) + 1, out = [];
  for (let i = 0; i < n; i++) {
    const v = list[i] === null ? 0 : Math.max(1, Math.round(it.loud + (it.end - it.loud) * i / Math.max(1, LENGTH() - 1))), p = list[i] ?? list.slice(0, i).findLast(x => x !== null) ?? list.find(x => x !== null);
    if (out.length && out.at(-1)[0] < 240 && out.at(-1)[1] === name(p) && out.at(-1)[2] === v) out.at(-1)[0] += it.speed; else out.push([it.speed, name(p), v]);
  }
  return out.map(l => l.join(' ') + '\n').join('');
}
const LENGTH = () => Math.max(...[it.tone, it.noise].map(l => l.findLastIndex(v => v !== null) + 1));
function writeSound(key = it.key) {
  let out = `key = ${key}\ntitle = ${plain(it.title, 60) || key}\npriority = 50\n`;
  if (it.tone.some(v => v !== null)) out += (it.wave === 'tri' ? '\n[triangle]\n' : `\n[pulse2]\nduty = ${it.wave}\n`) + lines(it.tone, p => NAMES12[p % 12] + (Math.floor(p / 12) - 1));
  if (it.noise.some(v => v !== null)) out += '\n[noise]\n' + lines(it.noise, p => p.toString(16).toUpperCase());
  return out;
}
const write = () => file('sound', it.key, '', writeSound());

/* ---- hearing it ---- */

let pcm, latest = 0;
async function hear() {
  const mine = ++latest;
  if (!LENGTH()) { say('ارسم خطًا أولًا', true); return; }
  speaker ??= new AudioContext();
  const r = await fetch(`/hear?seconds=${(LENGTH() * it.speed / 60 + .15).toFixed(3)}&sound=1`, { method: 'POST', body: writeSound('studio') });
  if (!r.ok) { say('لم يفهم المحرك هذا الصوت', true); return; }
  pcm = new Int16Array(await r.arrayBuffer());
  if (mine !== latest) return;
  const b = speaker.createBuffer(1, pcm.length, 48000), d = b.getChannelData(0), s = speaker.createBufferSource();
  pcm.forEach((v, i) => { d[i] = v / 32768; });
  s.buffer = b; s.connect(speaker.destination); s.start();
}

/* ---- the two lines, and a hand on them ---- */

const COL = W / LONG, yTone = p => TONES - (p - LOW + 1) * TONES / (HIGH - LOW + 1), yNoise = p => TONES + GAP + p * HISS / (DEEP + 1);
function drawMap() {
  const ctx = $('map').getContext('2d');
  ctx.fillStyle = '#16181d'; ctx.fillRect(0, 0, W, TONES + GAP + HISS);
  ctx.fillStyle = '#20242b'; for (let p = LOW; p <= HIGH; p += 12) ctx.fillRect(0, yTone(p), W, 1);
  ctx.fillStyle = '#4a515c'; ctx.fillRect(0, TONES + 5, W, 2);
  for (let i = 0; i < LONG; i++) {
    if (i % 4 === 0) { ctx.fillStyle = '#262a31'; ctx.fillRect(i * COL, 0, 1, TONES + GAP + HISS); }
    ctx.globalAlpha = LENGTH() ? Math.max(.25, (it.loud + (it.end - it.loud) * i / LENGTH()) / 15) : 1;
    if (it.tone[i] !== null) { ctx.fillStyle = '#2bd930'; ctx.fillRect(i * COL + 1, yTone(it.tone[i]), COL - 2, 8); }
    if (it.noise[i] !== null) { ctx.fillStyle = '#ff8433'; ctx.fillRect(i * COL + 1, yNoise(it.noise[i]), COL - 2, TONES + GAP + HISS - yNoise(it.noise[i])); }
    ctx.globalAlpha = 1;
  }
  ctx.fillStyle = '#9aa3ad'; ctx.font = '16px Segoe UI'; ctx.direction = ENGLISH ? 'ltr' : 'rtl'; ctx.textAlign = 'right';
  ctx.fillText(T('النغمة'), W - 8, 20); ctx.fillText(T('الضجيج'), W - 8, TONES + GAP + 18);
}
const under = e => { const r = $('map').getBoundingClientRect(); return [(e.clientX - r.x) / r.width * W, (e.clientY - r.y) / r.height * (TONES + GAP + HISS)]; };
const within = (v, low, high) => Math.max(low, Math.min(high, Math.floor(v)));
function dab(x, y) {
  const i = within(x / COL, 0, LONG - 1), l = held.noise ? it.noise : it.tone;
  l[i] = tool === 'rub' ? null : held.noise ? within((y - TONES - GAP) / HISS * (DEEP + 1), 0, DEEP) : within(LOW + (TONES - y) / TONES * (HIGH - LOW + 1), LOW, HIGH);
}
$('map').onpointerdown = e => { const [x, y] = under(e); $('map').setPointerCapture(e.pointerId); held = { noise: y > TONES + GAP / 2, x, y }; dab(x, y); drawMap(); };
$('map').onpointermove = e => {
  if (!held) return;
  const [x, y] = under(e), n = Math.ceil(Math.abs(x - held.x) / COL * 2) || 1;        /* a quick hand leaves no gaps */
  for (let i = 1; i <= n; i++) dab(held.x + (x - held.x) * i / n, held.y + (y - held.y) * i / n);
  Object.assign(held, { x, y }); drawMap();
};
$('map').onpointerup = () => { if (held) { held = null; changed(); hear(); } };

/* ---- the rest ---- */

function drawThing() {
  const t = (id, text) => button(text, '', () => { tool = id; drawThing(); }, tool === id ? 'on' : '');
  $('thing').replaceChildren(t('draw', 'ارسم'), t('rub', 'امسح'), button('امسح النغمة', '', () => { it.tone = none(); changed(); }), button('امسح الضجيج', '', () => { it.noise = none(); changed(); }),
    make('small', { textContent: 'ارسم بالفأرة: كلما ارتفع الخط ارتفعت النغمة. وتحته الضجيج: فوق حادّ، وتحت عميق.' }));
}
function drawTune() {
  const n = v => v;
  $('tune').replaceChildren(make('h2', { textContent: 'الصوت' }), choice('لونه', WAVES, it.wave, v => { it.wave = v; }), slider('البطء', 1, 6, 1, it.speed, v => { it.speed = v; }, n),
    slider('العلو في أوله', 1, 15, 1, it.loud, v => { it.loud = v; }, n), slider('العلو في آخره', 1, 15, 1, it.end, v => { it.end = v; }, n),
    make('h2', { textContent: 'أين يُسمع؟' }), make('small', { textContent: 'اختره لانطلاق تسديدة في صفحة التسديدات، أو لهدف فريقك في صفحة الفرق، أو للقطة في صفحة القصص.' }));
}
function draw() { $('name').value = it.title; $('remove').hidden = !it.key; drawThing(); drawTune(); drawMap(); }
$('play').onclick = hear;
$('tune').onchange = hear;                                                     /* a change is heard at once */
page = { kind: 'sound', draw, light: drawMap, write, own: () => [], fresh: READY[0][1], freshPath: 'r0' };
$('originals').append(...READY.map(([t, get], i) => { const b = starter(t, 'r' + i, get); b.addEventListener('click', hear); return b; }));       /* another one at every click */
gameLibrary(false);
open();
