/* cup.js - the tournament maker: who is met, in what order, where, and by what rules. */
'use strict';
const GROUNDS = ['عشب', 'تراب', 'خرسانة', 'رمل', 'جليد', 'حجارة'], ROUNDS = 64;
const TUNES = [['', 'اللحن المعتاد'], ...gameTunes(true, id => id)];                    /* the game plays the id itself */
let art;

const round = (opponent, stadium) => ({ opponent, stadium, music: '' });
const rules = () => ({ period: 90, periods: 2, players: 6, extra: 0, golden: false, shootout: 0 });
const original = n => Array.from({ length: n }, (_, i) => { const r = n < 12 ? Math.round(i * 11 / (n - 1)) : i; return round('0' + art.at(15, 0xE845 + r).toString(16).toUpperCase(), String(art.at(15, 0xE839 + r))); });
const newCup = (title, n, more) => ({ key: '', title, team: '', league: false, rules: { ...rules(), ...more?.rules }, rounds: original(n), ...(more?.league && { league: true }) });
const READY = [['كأس من أربع جولات', () => newCup('كأسي', 4, { rules: { extra: 60, golden: true, shootout: 5 } })], ['بطولة اللعبة الأصلية', () => newCup('البطولة الأصلية', 12)], ['دوري من ستة فرق', () => newCup('دوري المدارس', 6, { league: true })]];

/* ---- the rounds ---- */

function face(opponent) {
  const c = make('canvas', { width: 24, height: 24 }), t = madeHere('team').find(t => t.key === opponent), n = parseInt(opponent, 16);
  if (t || /^0[0-9A-C]$/.test(opponent)) paintOn(c.getContext('2d'), art.draw({ look: t ? t.players[0].look : [1, n, 0] }, 0, new Uint8Array(CELL * CELL)), CELL, t ? t.kit : art.kit(n), -20, -6);
  return c;
}
function told(r) {                                                             /* the stories of a round, once there are any */
  const all = named('scene'), WHEN = [['before', 'قبلها'], ['halftime', 'بين الشوطين'], ['after', 'بعد الفوز']];
  return all.length ? [make('details', { open: WHEN.some(([k]) => r[k]) }, make('summary', { textContent: 'القصة' }), ...WHEN.map(([k, t]) => choice(t, [['', 'بدون'], ...all], r[k] ?? '', v => { r[k] = v; })))] : [];
}
function drawRounds() {
  const last = it.rounds.length - 1, move = (i, by) => () => { const r = it.rounds.splice(i, 1)[0]; it.rounds.splice(i + by, 0, r); changed(); };
  const places = [...GROUNDS.map((g, i) => [String(i), g]), ...named('stadium')];
  $('rounds').replaceChildren(...it.rounds.map((r, i) => make('li', {}, make('b', { textContent: i === last && !it.league ? 'النهائي' : 'الجولة ' + (i + 1) }), face(r.opponent),
    choice('ضد', rivals(), r.opponent, v => { r.opponent = v; }), choice('على', places, r.stadium, v => { r.stadium = v; }), choice('الموسيقى', TUNES, r.music, v => { r.music = v; }),
    Object.assign(button('▲', 'قدّمها', move(i, -1)), { disabled: !i }), Object.assign(button('▼', 'أخّرها', move(i, 1)), { disabled: i === last }),
    Object.assign(button('✕', 'احذف الجولة', () => { it.rounds.splice(i, 1); changed(); }), { disabled: !last }), ...told(r))),
  ...(it.rounds.length < ROUNDS ? [button('+ جولة', '', () => { it.rounds.push(round(rivals()[it.rounds.length % 12][0], '0')); changed(); }, 'add')] : []));
}
const clock = s => Math.floor(s / 60) + ':' + String(s % 60).padStart(2, '0');
function drawTune() {
  const r = it.rules, n = v => v;
  $('tune').replaceChildren(make('h2', { textContent: 'البطولة' }), choice('تلعب بفريق', [['', 'نيكيتسو'], ...named('team')], it.team, v => { it.team = v; }),
    choice('النظام', [['', 'كأس'], ['1', 'دوري']], it.league ? '1' : '', v => { it.league = !!v; }),
    ...(named('scene').length ? [choice('بعد الفوز بها', [['', 'نهاية اللعبة'], ...named('scene')], it.ending ?? '', v => { it.ending = v; })] : []),
    make('h2', { textContent: 'قوانين المباراة' }), slider('مدة الشوط', 15, 540, 15, r.period, v => { r.period = v; }, clock), slider('عدد الأشواط', 1, 4, 1, r.periods, v => { r.periods = v; }, n),
    slider('لاعبو كل فريق', 6, 16, 1, r.players, v => { r.players = v; }, n),
    make('h2', { textContent: 'عند التعادل' }), slider('وقت إضافي', 0, 300, 15, r.extra, v => { r.extra = v; }, v => v ? clock(v) : 'بدون'),
    tick('الهدف الذهبي ينهي الوقت الإضافي', r.golden, v => { r.golden = v; }), slider('ركلات ترجيح لكل فريق', 0, 9, 1, r.shootout, v => { r.shootout = v; }),
    make('small', { textContent: it.league ? 'التعادل في الدوري نقطة لكل فريق.' : 'إذا بقي التعادل تُعاد المباراة، كما في اللعبة.' }));
}

/* ---- its files, and playing it ---- */

const writeRules = c => { const r = c.rules; return `key = ${c.key}\ntitle = ${plain(c.title, 60)}\nperiod = ${clock(r.period)}\nperiods = ${r.periods}\n` + (r.players > 6 ? `players = ${r.players}\n` : '')
  + (r.extra ? `draw = extra_time\nextra = ${clock(r.extra)}\n` + (r.golden ? 'golden_goal = yes\n' : '') : 'draw = loss\n') + (r.shootout ? `shootout = ${r.shootout}\n` : ''); };
const write = async () => await file('rules', it.key, '', writeRules(it)) && await file('tournament', it.key, '', cupText({ ...it, rules: it.key, final: !it.league }));
async function play(more) {
  const ok = await post('/match?tournament=' + it.key + more) === 'ok';
  say(ok ? 'تُفتح البطولة…' : 'لم تُفتح البطولة', !ok);
}
$('match').onclick = async () => { if (await save()) play(''); };
$('go-on').onclick = async () => { if (await save()) play('&continue=1'); };
async function offer() {                                                       /* the round it was left at */
  const key = it.key, n = key ? +await (await fetch('/saved?tournament=' + key)).text() : 0;
  if (key !== it.key) return;
  $('go-on').hidden = !(n > 1 && n <= it.rounds.length); $('go-on').textContent = 'أكمل من الجولة ' + n;
}
addEventListener('focus', () => { if (it) offer(); });

function draw() { $('name').value = it.title; $('remove').hidden = !it.key; drawRounds(); drawTune(); offer(); }
page = { kind: 'tournament', draw, light: () => {}, write, own: () => [], fresh: READY[0][1], freshPath: 'r0', removed: c => post('/remove?kind=rules&key=' + c.key) };
(async () => {
  if (!(art = await cartridge())) return;
  $('originals').append(...READY.map(([t, get], i) => starter(t, 'r' + i, get)));
  open();
})();
