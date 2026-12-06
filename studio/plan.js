/* plan.js - the tactic maker: where a team's players stand.
 *
 * As in the game: while the others have the ball everybody has one place to go back to (row 0); while we have it there is a place
 * for each part of the pitch the ball is in (rows 1-3; by our own goal, row 0 again).
 * The map shows the game's own places: x as it is, y from below. The sixth man is the goalkeeper, who is not placed. The
 * place by the opponent's goal may be one of four taken by chance (a pool), until a hand moves it. */
'use strict';
const X0 = 96, TOP = 400, LEFT = 144, RIGHT = 880, LOW = 144, HIGH = 296, EDGES = [0, 368, 512, 656, 1024];      /* 0C:96D1 */
const PARTS = ['قرب مرمانا، في أماكن الدفاع نفسها', 'في نصفنا', 'في نصفهم', 'قرب مرماهم'], MEN = ['المهاجم الأسفل', 'المهاجم الأعلى', 'أنت', 'المدافع الأسفل', 'المدافع الأعلى'];
const WHEN = { they: ['حين تكون الكرة معهم', '0-0'], we: ['حين تكون الكرة معنا', '1-4'], '': ['دائمًا', '0-4'] };
let art, ours = false, pitch, ball = [440, 220], held = null, cast, stand = [], run = 0;

const word = a => art.at(12, a) | art.at(12, a + 1) << 8, part = x => EDGES.findIndex((e, i) => x < EDGES[i + 1]), row = () => ours ? part(ball[0]) : 0;
const pool = g => [0, 1, 2, 3].map(i => [word(0x986C + 16 * g + 4 * i), word(0x986E + 16 * g + 4 * i)]);
const place = (man, row) => { const a = 0x97F4 + (man * 5 + row) * 4, x = word(a), y = word(a + 2); return x < 0x8000 ? [x, y] : [...[0, 1].map(k => Math.round(pool(y).reduce((s, p) => s + p[k], 0) / 4)), y]; };
const original = () => MEN.map((_, m) => [0, 1, 2, 3].map(row => place(m, row)));
const inside = (v, low, high) => Math.round(Math.max(low, Math.min(high, v)));
const moved = (back, ahead, spread = 1) => original().map(man => man.map((p, r) => [inside(p[0] + (r ? ahead : back), LEFT, RIGHT), inside(220 + (p[1] - 220) * spread, LOW, HIGH)]));
const newPlan = (title, more) => ({ key: '', title, men: original(), press: word(0x98C9), jobs: MEN.map(() => null), ...more });
const READY = [
  ['خطة اللعبة', () => newPlan('خطتي')],
  ['دفاع محكم', () => newPlan('دفاع محكم', { men: moved(-88, -48, .7), press: 560 })],
  ['هجوم شامل', () => newPlan('هجوم شامل', { men: moved(72, 112), press: 720 })],
  ['رجل لرجل', () => newPlan('رجل لرجل', { jobs: [null, null, null, { who: 1, gap: 24, when: 'they' }, { who: 2, gap: 24, when: 'they' }] })],
  ['حول الكرة', () => newPlan('حول الكرة', { jobs: [[80, -40], [80, 40], null, [-72, -32], [-72, 32]].map(d => d && { dx: d[0], dy: d[1], when: 'we' }) })],
];

/* ---- where everybody is ---- */

const them = () => [0, 1, 2, 3, 4].map(m => { const [x, y] = place(m, ours ? 0 : 3 - part(ball[0])); return [1024 - x, y]; });
function spot(m) {                                                             /* as the engine does it: engine/tactics.c */
  const job = it.jobs[m], near = job && (!job.when || (job.when === 'we') === row() > 0) && (job.who ? them()[job.who - 1] : ball);
  return near ? [inside(near[0] + (job.who ? -job.gap : job.dx), LEFT, RIGHT), inside(near[1] + (job.dy ?? 0), LOW, HIGH)] : it.men[m][row()];
}
function drawMap() {
  const ctx = $('map').getContext('2d'), at2 = ([x, y]) => [x - X0, TOP - y - 40];
  ctx.drawImage(pitch, X0, 40, 832, 320, 0, 0, 832, 320);
  if (ours) {
    ctx.fillStyle = '#0005';
    EDGES.slice(0, 4).forEach((e, i) => { if (i !== row()) ctx.fillRect(e - X0, 0, EDGES[i + 1] - e, 320); });
  } else {
    ctx.strokeStyle = css(0x16); ctx.lineWidth = 3; ctx.setLineDash([10, 8]);
    ctx.beginPath(); ctx.moveTo(it.press - X0, 0); ctx.lineTo(it.press - X0, 320); ctx.stroke(); ctx.setLineDash([]);
  }
  const all = [...them().map(p => [p, 5, false]), ...stand.map((p, m) => [p, m, true])].sort((a, b) => b[0][1] - a[0][1]);
  for (const [p, m, ours] of all) {
    const [x, y] = at2(p), to = ours ? spot(m) : p, far = Math.hypot(to[0] - p[0], to[1] - p[1]);
    if (ours) {
      ctx.fillStyle = m === at ? css(0x27) : '#0007';
      ctx.beginPath(); ctx.ellipse(x, y, 17, 7, 0, 0, 7); ctx.fill();
    }
    ctx.globalAlpha = ours ? 1 : .55;
    ctx.save(); ctx.translate(x, y); ctx.scale((ours ? to[0] < p[0] - 1 : true) ? 1.5 : -1.5, 1.5);
    ctx.drawImage(cast[m][far > 3 ? 1 + (run >> 3 & 1) : 0], -32, -44);
    ctx.restore(); ctx.globalAlpha = 1;
  }
  const [x, y] = at2(ball);
  ctx.fillStyle = '#fff'; ctx.strokeStyle = '#000'; ctx.lineWidth = 2;
  ctx.beginPath(); ctx.arc(x, y - 7, 8, 0, 7); ctx.fill(); ctx.stroke();
  ctx.fillStyle = '#000'; ctx.beginPath(); ctx.arc(x, y - 7, 3, 0, 7); ctx.fill();
}
function walk() {
  if (it && !document.hidden) {
    run++;
    MEN.forEach((_, m) => {
      const to = spot(m), p = stand[m] ??= [...to], d = Math.hypot(to[0] - p[0], to[1] - p[1]), step = held?.m === m ? d : Math.min(d, 2 + d / 12);
      if (d) stand[m] = [p[0] + (to[0] - p[0]) * step / d, p[1] + (to[1] - p[1]) * step / d];
    });
    drawMap();
  }
  requestAnimationFrame(walk);
}

/* ---- a hand on the map ---- */

const under = e => { const r = $('map').getBoundingClientRect(); return [X0 + (e.clientX - r.x) / r.width * 832, TOP - 40 - (e.clientY - r.y) / r.height * 320]; };
$('map').onpointerdown = e => {
  const [x, y] = under(e), near = ([a, b], up, r) => Math.hypot(x - a, y - b - up) < r;
  $('map').setPointerCapture(e.pointerId);
  const m = stand.findIndex(p => near(p, 22, 30));
  if (near(ball, 7, 16) || m < 0) held = { m: -1 };
  else { at = m; held = { m, dx: stand[m][0] - x, dy: stand[m][1] - y }; drawThing(); }
  $('map').onpointermove(e);
};
$('map').onpointermove = e => {
  if (!held) return;
  const [x, y] = under(e), was = row();
  if (held.m < 0) { ball = [inside(x, 120, 904), inside(y, 100, 330)]; if (row() !== was) drawWhere(); return; }
  const to = [inside(x + held.dx, LEFT, RIGHT), inside(y + held.dy, LOW, HIGH)], old = spot(held.m);
  if (it.jobs[held.m] || !held.go && Math.hypot(to[0] - old[0], to[1] - old[1]) < 4) return;                  /* a click only chooses him */
  held.go = true; it.men[held.m][was] = to;
};
$('map').onpointerup = () => { const go = held?.go; held = null; if (go) changed(false); };

/* ---- what is said beside it ---- */

function drawWhere() {
  const has = (text, we) => button(text, '', () => { ours = we; drawWhere(); }, ours === we ? 'on' : '');
  $('where').replaceChildren(has('الكرة معهم', false), has('الكرة معنا', true), make('b', { textContent: ours ? PARTS[row()] : 'كل لاعب يعود إلى مكانه في الدفاع' }),
    make('small', { textContent: ours ? 'اسحب الكرة إلى جزء آخر من الملعب، واسحب اللاعبين إلى أماكنهم.' : 'اسحب اللاعبين إلى أماكنهم.' }));
}
function drawThing() {
  const job = it.jobs[at], set = v => { it.jobs[at] = v; };
  $('thing').replaceChildren(make('b', { textContent: 'اللاعب: ' + MEN[at] }),
    choice('مهمته', [['', 'يقف في مكانه'], ['who', 'يراقب خصمًا'], ['ball', 'يبقى قرب الكرة']], !job ? '' : job.who ? 'who' : 'ball', v => set(v === 'who' ? { who: 1, gap: 24, when: 'they' } : v ? { dx: -64, dy: 0, when: 'we' } : null)),
    ...(job ? [choice('متى', Object.entries(WHEN).map(([k, [t]]) => [k, t]), job.when, v => { job.when = v; })] : []),
    ...(job?.who ? [choice('الخصم', MEN.map((m, i) => [i + 1, i === 2 ? 'قائدهم' : m]), job.who, v => { job.who = +v; }), slider('المسافة بينهما', 0, 96, 8, job.gap, v => { job.gap = v; })]
      : job ? [slider('أمام الكرة أو خلفها', -160, 160, 8, job.dx, v => { job.dx = v; }, v => v ? (v > 0 ? 'أمامها ' : 'خلفها ') + Math.abs(v) : 'معها'),
        slider('أعلى منها أو أسفل', -80, 80, 8, job.dy, v => { job.dy = v; }, v => v ? (v > 0 ? 'أعلى ' : 'أسفل ') + Math.abs(v) : 'معها')] : []));
}
function draw() {
  $('name').value = it.title; $('remove').hidden = !it.key;
  $('tune').replaceChildren(make('h2', { textContent: 'الفريق كله' }),
    slider('يخرج المدافعون للكرة حتى', 256, 880, 16, it.press, v => { it.press = v; }, v => Math.round((v - 128) / 7.68) + '%'),
    make('small', { textContent: 'الخط المتقطع على الملعب: خلفه يخرج المدافعون لقطع الكرة من خصم، وأمامه المهاجمان.' }),
    make('h2', { textContent: 'من يلعب بها؟' }), make('small', { textContent: 'اختر الخطة لفريقك في صفحة الفرق. أنت تتحكم بلاعب واحد، والباقون يتبعون الخطة. والحارس يبقى في مرماه.' }));
  drawWhere(); drawThing();
}

/* ---- its file, and trying it ---- */

const hex = n => n.toString(16).toUpperCase().padStart(3, '0');
function writePlan(p) {
  const spots = (m, r) => { const s = p.men[m]?.[Math.min(r, 3)] ?? place(m, r); return s.length > 2 ? r < 4 ? 'pool ' + s[2] : place(m, 4).slice(0, 2).map(hex).join(' ') : s.map(hex).join(' '); };
  return [`key = ${p.key}`, `title = ${plain(p.title, 60)}`, 'base = 0', `zone = ${hex(p.press)} ${hex(1024 - p.press)}`,
    ...[0, 1, 2, 3, 4, 5].map(m => `slot${m + 1} = ` + [0, 1, 2, 3, 4].map(r => spots(m, r)).join('  ')),
    ...p.jobs.flatMap((j, m) => j ? [`role${m + 1} = ` + (j.who ? `mark ${j.who} ${j.gap}` : `ball ${j.dx} ${j.dy}`) + ' rows ' + WHEN[j.when][1]] : [])].join('\n') + '\n';
}
$('match').onclick = async () => { if (await save() && await borrow($('side').value, t => `tactic = ${it.key}\n` + t.replace(/^tactic *=.*\n/m, ''))) tryMatch({ team: 'studio', rival: $('rival').value }); };
page = { kind: 'tactic', draw, light: () => {}, write: () => file('tactic', it.key, '', writePlan(it)), own: () => [], fresh: READY[0][1], freshPath: 'r0' };
(async () => {
  if (!(art = await cartridge())) return;
  pitch = grass();
  const three = (look, team) => [0, 1, 2].map(f => figure(look, team, f));
  cast = [...[1, 0, 2, 3, 4].map(m => three([1, 0, m], 0)), three([1, 3, 0], 3)];
  at = 0;
  $('originals').append(...READY.map(([t, get], i) => starter(t, 'r' + i, get)));
  await open();
  walk();
})();
