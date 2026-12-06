/* common.js - what every page of the studio has: its tabs, its controls, the engine's server. */
'use strict';
const $ = id => document.getElementById(id);
const HOME = 'mods/local-studio/';
const TABS = [['home.html', 'البداية'], ['index.html', 'التسديدات'], ['team.html', 'الفرق'], ['plan.html', 'الخطط'], ['mind.html', 'الشخصيات'], ['stadium.html', 'الملاعب'], ['song.html', 'الموسيقى'], ['sound.html', 'الأصوات'], ['tune.html', 'الورشة'], ['scene.html', 'القصص'], ['cup.html', 'البطولات'], ['settings.html', 'الإعدادات']];

/* ---- the other language: whatever appears on a page and is in en.js is shown in English ---- */

const ENGLISH = document.cookie.includes('lang=en'), LIKE = Object.entries(EN).filter(([a]) => a.includes('*')).sort((a, b) => b[0].length - a[0].length).map(([a, e]) => [new RegExp('^' + a.replace(/[.+?()]/g, '\\$&').replaceAll('*', '(.*)') + '$', 's'), e]);
function T(s) {
  if (!ENGLISH || !/[\u0621-\u064A]/.test(s)) return s;
  const t = s.trim(), like = EN[t] ? null : LIKE.find(([r]) => r.test(t));
  let i = 0;
  const e = EN[t] ?? like?.[1].replaceAll('*', () => T(t.match(like[0])[++i]));
  return e === undefined ? s : s.replace(t, () => e);
}
if (ENGLISH) {
  const ATTRIBUTES = ['title', 'placeholder', 'aria-label'], put = n => {
    if (n.nodeType === 3) { const t = T(n.data); if (t !== n.data) n.data = t; return; }
    if (n.nodeType !== 1) return;
    for (const a of ATTRIBUTES) if (n.hasAttribute(a)) { const t = T(n.getAttribute(a)); if (t !== n.getAttribute(a)) n.setAttribute(a, t); }
    n.childNodes.forEach(put);
  };
  Object.assign(document.documentElement, { lang: 'en', dir: 'ltr' });
  put(document.documentElement);
  new MutationObserver(l => { for (const m of l) if (m.type === 'childList') m.addedNodes.forEach(put); else put(m.target); }).observe(document.documentElement, { subtree: true, childList: true, characterData: true, attributes: true, attributeFilter: ATTRIBUTES });
}
const NAMES = {
  game_80: 'المستقيمة', game_81: 'شحن الطاقة', game_82: 'المتقلّبة', game_83: 'المنتفخة', game_84: 'انعطاف المرمى', game_85: 'القافزة',
  game_86: 'الموجة', game_87: 'توقّف وانطلق', game_88: 'المتعرجة', game_89: 'الصاعدة', game_8a: 'المربّعة', game_8b: 'الملساء',
  game_8c: 'البيضاوية', game_8d: 'المدفع', game_8e: 'الشائكة', game_8f: 'المتعرجة البطيئة', game_90: 'السمكة', game_91: 'المهتزة',
  game_92: 'المربّعة الدوّارة', game_93: 'الزاحفة', game_94: 'الراجعة', game_95: 'الموزة',
};
const RIVALS = [['1', 'هوريهوري'], ['2', 'شيتشيفوكو'], ['3', 'شيغوما'], ['4', 'يوشوئين'], ['5', 'ماتاغي'], ['6', 'إيبونزوري'], ['7', 'إيدوبانا'],
  ['8', 'يوشيموتو'], ['9', 'ياماموتو'], ['A', 'أوسوريزان'], ['B', 'هاتوري'], ['C', 'شيمانتشو']];

/* ---- the engine's server ---- */

async function post(url, body) {
  try { return await (await fetch(url, { method: 'POST', body })).text(); } catch { return 'gone'; }
}
async function readFiles() {
  return (await (await fetch('/files')).text()).split('\x1E').filter(Boolean).map(r => { const [path, text] = r.split('\x1F'); return { path, text }; });
}
const valueOf = (f, key) => f.text.match(new RegExp('^' + key + '[ \\t]*=[ \\t]*([^#\\r\\n]*)', 'm'))?.[1].trim() ?? '';
const nameOf = f => (isOwn(f) && valueOf(f, 'display')) || valueOf(f, 'title') || valueOf(f, 'key');
const namedIn = (files, ext) => files.filter(f => (f.path.endsWith('.' + ext) || f.path.endsWith('.tune') && valueOf(f, 'kind') === ext) && !f.path.endsWith('/studio.' + ext))
  .map(f => [valueOf(f, 'key'), nameOf(f)]);                                   /* .tune: a game's tune changed in the workshop (tune.html) */
const isOwn = f => f.path.startsWith(HOME);

/* The game's own music (35) and sounds (47). Content names them `game-XX` and the
   engine plays them from the cartridge; scenes and tournaments may name the id itself (the game plays it).
   A name only where it is known where the game plays it; the others go by their number. */
const hex2 = n => n.toString(16).toUpperCase().padStart(2, '0');
const GAME_NAMES = { '01': 'لحن القصة 1', '02': 'لحن القصة 2', '03': 'لحن القصة 3', '04': 'لحن اختيار الفريق', '11': 'لحن البطولة 1', '12': 'لحن البطولة 2',
  '13': 'لحن البطولة 3', '14': 'لحن البطولة 4', '15': 'لحن البطولة 5', '16': 'لحن المباراة', '1D': 'لحن الشعار',
  '42': 'صفارة', '2C': 'تسديدة خاصة', '45': 'هدف', '33': 'رمية', '32': 'مسكة', '34': 'ارتداد الكرة', '39': 'حركة المؤشر' };
const GAME_IDS = music => (music ? [...Array(0x20).keys()].map(i => i + 1).concat([0x50, 0x51, 0x52]) : [...Array(0x2F).keys()].map(i => i + 0x21)).map(hex2);
const gameTunes = (music, value = id => 'game-' + id) => GAME_IDS(music).map(id => [value(id), GAME_NAMES[id] ?? (music ? 'لحن اللعبة ' : 'صوت اللعبة ') + id]);
const plain = (s, bytes) => {                                                  /* a name as a content file can hold it */
  s = s.replace(/[#=[\]\r\n]/g, ' ').trim();
  while (new TextEncoder().encode(s).length > bytes) s = s.slice(0, -1);
  return s;
};

/* ---- a tournament's file, and a match at once ---- */

const cupText = c => `key = ${c.key}\ntitle = ${plain(c.title, 60)}\n` + (c.team ? `team = ${c.team}\n` : '') + (c.rules ? `rules = ${c.rules}\n` : '') + (c.league ? 'format = league\n' : '') + (c.ending ? `ending = ${c.ending}\n` : '')
  + c.rounds.map((r, i) => '\n[round]\n' + (c.final && i === c.rounds.length - 1 ? 'scenes = B\n' : '') + `opponent = ${r.opponent}\n` + (r.stadium ? `stadium = ${r.stadium}\n` : '') + (r.music ? `music = ${r.music}\n` : '') + ['before', 'halftime', 'after'].map(k => r[k] ? `${k} = ${r[k]}\n` : '').join('')).join('');
async function tryMatch({ team, rival, stadium, before }) {                            /* a win leads to the next of the game's teams */
  const n = RIVALS.findIndex(r => '0' + r[0] === rival), then = n < 0 ? [rival] : RIVALS.slice(n).map(r => '0' + r[0]);
  const ok = await post('/save?kind=tournament&key=studio', cupText({ key: 'studio', title: 'Studio', team, rounds: then.map((opponent, i) => ({ opponent, stadium, before: i ? '' : before })) })) === 'ok' && await post('/match') === 'ok';
  say(ok ? 'تُفتح المباراة…' : 'لم تُفتح المباراة', !ok);
  return ok;
}

let quiet;
function say(t, bad) {
  $('said').textContent = t; $('said').className = bad ? 'bad' : '';
  clearTimeout(quiet); quiet = setTimeout(() => { $('said').textContent = ''; }, 4000);
}

/* ---- controls; every page has its own changed() ---- */

function make(tag, props, ...inside) {
  const e = Object.assign(document.createElement(tag), props);
  e.append(...inside);
  return e;
}
function slider(label, min, max, step, value, set, show) {
  const out = make('output', {}), r = make('input', { type: 'range', min, max, step, value });
  const tell = () => { out.textContent = show ? show(+r.value) : +r.value ? r.value : 'بدون'; };
  r.oninput = () => { set(+r.value); tell(); changed(false); };
  r.onchange = () => drawAll();
  tell();
  return make('label', { className: 'slider' }, make('span', { textContent: label }), out, r);
}
function choice(label, options, value, set) {
  const s = make('select', {});
  for (const [v, t] of options) s.append(make('option', { value: v, textContent: t, selected: String(v) === String(value) }));
  s.onchange = () => { set(s.value); changed(); };
  return make('label', { className: 'choice' }, make('span', { textContent: label }), s);
}
function tick(label, value, set) {
  const c = make('input', { type: 'checkbox', checked: value });
  c.onchange = () => { set(c.checked); changed(); };
  return make('label', { className: 'tick' }, c, ' ' + label);
}
function button(text, title, fn, className = '') {
  const b = make('button', { textContent: text, title, className });
  b.onclick = fn;
  return b;
}

/* ---- the tabs, and work that is not saved yet ---- */

let dirty = false;
const here = location.pathname.slice(1) || 'index.html';
document.body.prepend(make('nav', {}, make('b', { textContent: 'Kun-Z' }),
  ...TABS.map(([page, name]) => make('a', { href: page, textContent: name, className: page === here ? 'on' : '' })), make('i', { className: 'gap' }),
  make('a', { href: here, id: 'language', textContent: ENGLISH ? 'العربية' : 'English' })));
for (const a of document.querySelectorAll('nav a')) a.onclick = () => { dirty = false; };      /* it waits in this window */
$('language').onclick = () => { dirty = false; document.cookie = `lang=${ENGLISH ? 'ar' : 'en'}; max-age=99999999; samesite=strict`; };
addEventListener('beforeunload', e => { if (dirty) e.preventDefault(); });
const keep = text => { dirty = true; sessionStorage[here] = text; };
const kept = () => sessionStorage[here];
const done = () => { dirty = false; delete sessionStorage[here]; };
