/* mind.js - the character maker: what a player does when he has to choose.
 *
 * The game asks a player a question when he gets the ball, presses, or a ball flies by. Here a question is a
 * moment on the pitch, its answers are arrows, and how often he takes each is an arrow's width. */
'use strict';
const MOMENTS = {                                                              /* where he is; his answers: [words, where that leads him or the ball] */
  own: { name: 'الكرة معه قرب مرماه', at: [250, 200], answers: [['يمرر', [470, 250], 'ball'], ['يراوغ ويتقدم', [370, 190]]] },
  middle: { name: 'في الوسط', at: [440, 210], answers: [['يمرر', [640, 270], 'ball'], ['يراوغ ويتقدم', [570, 200]]] },
  attack: { name: 'في نصف الخصم', at: [620, 210], answers: [['يسدد', [900, 225], 'ball'], ['يتقدم', [730, 200]], ['ينطلق إلى الجانب', [720, 100]], ['يمرر', [740, 290], 'ball']] },
  box: { name: 'أمام المنطقة', at: [740, 200], answers: [['يسدد', [900, 225], 'ball'], ['يمرر', [800, 290], 'ball'], ['يتقدم', [840, 190]], ['ينطلق إلى الجانب', [830, 100]]] },
  cross: { name: 'تصله تمريرة أمام المرمى', at: [790, 210], flying: [650, 300], answers: [['يوقفها', [760, 250]], ['يسدد من أول لمسة', [900, 225], 'ball']] },
  press: { name: 'الكرة مع خصم', at: [430, 210], rival: [560, 220], answers: [['ينزلق من بعيد', [535, 240]], ['يلتحم به عن قرب', [535, 190]]] },
  high: { name: 'تمريرة عالية للخصم', at: [380, 200], flying: [640, 280], answers: [['يذهب ليقطعها', [500, 230]], ['يبقى مكانه', [380, 150]]] },
  keeper: { name: 'حارسًا والخصم في منطقته', at: [130, 220], rival: [290, 210], answers: [['يخرج إليه', [255, 225]], ['يبقى على خطه', [130, 160]]] },
};
const newMind = (title, more) => ({ key: '', title, does: { own: [50, 50], middle: [50, 50], attack: [30, 40, 15, 15], box: [60, 10, 15, 15], cross: [10, 90], press: [50, 50], high: [60, 40], keeper: [50, 50], ...more } });
const READY = [
  ['متوازن', {}],
  ['هدّاف', { middle: [30, 70], attack: [50, 35, 10, 5], box: [80, 5, 10, 5], press: [90, 10] }],
  ['صانع ألعاب', { own: [85, 15], middle: [85, 15], attack: [10, 25, 10, 55], box: [25, 60, 5, 10] }],
  ['مراوغ', { own: [5, 95], middle: [5, 95], attack: [10, 60, 25, 5], box: [40, 5, 30, 25] }],
  ['مدافع', { own: [80, 20], press: [20, 80], high: [100, 0], keeper: [70, 30] }],
  ['مشاكس', { middle: [60, 40], press: [100, 0], high: [90, 10], keeper: [100, 0] }],
];
let art, pitch, moment = 'middle', him, them;

/* ---- the moment on the pitch ---- */

const on = ([x, y]) => [x - 96, 360 - y];
function drawMap() {
  const ctx = $('map').getContext('2d'), m = MOMENTS[moment], share = it.does[moment], [x, y] = on(m.at);
  const dot = ([a, b], up = 0) => { ctx.fillStyle = '#fff'; ctx.strokeStyle = '#000'; ctx.lineWidth = 2; ctx.beginPath(); ctx.arc(a, b - 7 - up, 8, 0, 7); ctx.fill(); ctx.stroke(); };
  const man = (pic, [a, b], way) => { ctx.save(); ctx.translate(a, b); ctx.scale(1.5 * way, 1.5); ctx.drawImage(pic, -32, -44); ctx.restore(); };
  ctx.drawImage(pitch, 96, 40, 832, 320, 0, 0, 832, 320);
  m.answers.forEach(([words, to, ball], i) => {
    if (!share[i]) return;
    const [a, b] = on(to), long = Math.hypot(a - x, b - y), way = Math.atan2(b - y, a - x), wide = 3 + share[i] * .22;
    ctx.save(); ctx.translate(x, y - 12); ctx.rotate(way);
    ctx.fillStyle = ball ? css(0x27) : '#fff'; ctx.strokeStyle = '#000'; ctx.lineWidth = 2; ctx.globalAlpha = .85;
    ctx.beginPath(); ctx.moveTo(22, -wide / 2); ctx.lineTo(long - 16, -wide / 2); ctx.lineTo(long - 16, -wide / 2 - 7); ctx.lineTo(long, 0); ctx.lineTo(long - 16, wide / 2 + 7); ctx.lineTo(long - 16, wide / 2); ctx.lineTo(22, wide / 2); ctx.closePath();
    ctx.fill(); ctx.stroke(); ctx.restore();
  });
  man(him, [x, y], -1);
  if (m.rival) { man(them, on(m.rival), 1); dot([on(m.rival)[0] - 16, on(m.rival)[1]]); }
  else if (m.flying) dot(on(m.flying), 40);
  else dot([x + 18, y]);
  ctx.font = 'bold 14px Tahoma'; ctx.textAlign = 'center'; ctx.lineWidth = 4; ctx.strokeStyle = '#000'; ctx.fillStyle = '#fff';
  m.answers.forEach(([words, to], i) => {
    if (!share[i]) return;
    const [a, b] = on(to), t = T(words) + ' ‎' + share[i] + '%', w = ctx.measureText(t).width / 2 + 4, at2 = [Math.max(w, Math.min(832 - w, a)), Math.max(16, b - 26)];
    ctx.strokeText(t, ...at2); ctx.fillText(t, ...at2);
  });
}
function portion(list, i, v) {                                                  /* the others share what is left as they did */
  const rest = list.reduce((s, n, k) => s + (k === i ? 0 : n), 0), out = list.map((n, k) => k === i ? v : Math.floor(rest ? n * (100 - v) / rest : (100 - v) / (list.length - 1)));
  out[out.findIndex((_, k) => k !== i)] += 100 - out.reduce((s, n) => s + n);
  return out;
}
function draw() {
  $('name').value = it.title; $('remove').hidden = !it.key;
  $('where').replaceChildren(...Object.entries(MOMENTS).map(([id, m]) => button(m.name, '', () => { moment = id; draw(); }, id === moment ? 'on' : '')));
  const was = it.does[moment];
  $('thing').replaceChildren(...MOMENTS[moment].answers.map(([words], i) => slider(words, 0, 100, 5, was[i], v => { it.does[moment] = portion(was, i, v); }, v => v + '%')));
  $('tune').replaceChildren(make('h2', { textContent: 'لمن هذه الشخصية؟' }), make('small', { textContent: 'في صفحة الفرق، اختر لاعبًا ثم «يلعب». الشخصية لمن يقودهم الحاسوب: زملاؤك وخصومك.' }),
    make('h2', { textContent: 'كيف يختار؟' }), make('small', { textContent: 'في كل موقف يختار اللاعب مرة واحدة. السهم الأعرض هو ما يفعله أكثر.' }));
  drawMap();
}

/* ---- its file, and trying it ---- */

function writeMind(p) {
  const d = p.does, two = v => [v, 100 - v], rest = d.attack[0] + d.attack[1] + d.attack[2], go = rest ? portion([...d.attack.slice(0, 3).map(n => Math.floor(n * 100 / rest))], 0, Math.round(d.attack[0] * 100 / rest)) : [0, 100, 0], first = d.cross[1];
  const types = { '10': d.own, '0F': d.middle, '05': two(d.attack[3]), '06': two(d.attack[3]), '09': two(d.attack[3]), '07': go, '08': go, '04': d.box,
    '16': [d.cross[0], first - 2 * Math.floor(first / 3), Math.floor(first / 3), Math.floor(first / 3)], '18': d.press, '1B': d.high, '15': d.keeper, '1C': d.keeper };
  return [`key = ${p.key}`, `title = ${plain(p.title, 60)}`, 'base = 0C', ...Object.entries(types).map(([t, c]) => `\n[type ${t}]\nchance = ${c.join(' ')}`)].join('\n') + '\n';
}
$('match').onclick = async () => {
  if (await save() && await borrow($('rival').value, t => t.replace(/^ai *=.*\n/gm, '').replace(/^\[player \d+\]\n/gm, p => p + `ai = ${it.key}\n`))) tryMatch({ team: $('side').value, rival: 'studio' });
};
page = { kind: 'ai', draw, light: drawMap, write: () => file('ai', it.key, '', writeMind(it)), own: () => [], fresh: () => newMind(...READY[0]), freshPath: 'r0' };
(async () => {
  if (!(art = await cartridge())) return;
  pitch = grass(); him = figure([1, 0, 1], 0); them = figure([1, 3, 0], 3);
  $('originals').append(...READY.map((r, i) => starter(r[0], 'r' + i, () => newMind(...r))));
  open();
})();
