/* maker.js - what the pages that make a thing share: the thing (`it`), taking a step back, its list, keeping and removing it.
 *
 * A page says what it is with `page`: { kind, draw(), light() for what a moving slider shows, write() its files, listed(), own(it) a picture }.
 * A thing is kept twice: as the content file the engine reads, and as it stands here (.json), to go on with. */
'use strict';
const FOLDER = { ai: 'ai', song: 'music' };
let it, at = 0, files = [], past = [], last = '', drawLater, page;
const drawAll = () => page.draw();

function changed(draw) {
  const text = JSON.stringify(it);
  if (text === last) return;
  past.push(last); if (past.length > 200) past.shift();
  last = text;
  keep(text);
  clearTimeout(drawLater);
  if (draw !== false) drawAll(); else drawLater = setTimeout(page.light, 30);
}
function undo() {
  const text = past.pop();
  if (!text) return;
  const key = it.key;
  it = JSON.parse(text); it.key = key; last = text; at = 0;
  keep(text); drawAll();
}
function take(t, path) {
  if (!t.key) { t.title = T(t.title); for (const p of t.players ?? []) p.name = T(p.name); }
  it = t; at = 0; past = []; last = JSON.stringify(it); done();
  for (const b of document.querySelectorAll('#start button')) b.classList.toggle('on', !!path && b.dataset.path === path);
  drawAll();
}

/* ---- the lists ---- */

const madeHere = kind => files.filter(f => isOwn(f) && f.path.endsWith('.json') && f.path.includes('/' + (FOLDER[kind] ?? kind + 's') + '/')).map(f => JSON.parse(f.text));
const named = ext => namedIn(files, ext);

/* The game's own, to hear: POST /hear with its key, played by the port of the game's driver from the cartridge.
   A second click stops it. They are chosen wherever a tune or a sound is chosen. */
function gameLibrary(music) {
  let playing = null, latest = 0, ears;
  const stop = () => { playing?.source.stop(); playing?.button.classList.remove('on'); playing = null; };
  const play = async (key, b) => {
    const again = playing?.button === b;
    stop(); latest++;
    if (again) return;
    const mine = latest;
    ears ??= new AudioContext();
    b.classList.add('on');
    const r = await fetch(`/hear?seconds=${music ? 30 : 3}${music ? '' : '&sound=1'}`, { method: 'POST', body: key });
    const pcm = r.ok ? new Int16Array(await r.arrayBuffer()) : null;
    if (mine !== latest) return;
    if (!pcm?.length) { b.classList.remove('on'); say('لم يفهم المحرك هذا الصوت', true); return; }
    const buf = ears.createBuffer(1, pcm.length, 48000), d = buf.getChannelData(0), s = ears.createBufferSource();
    pcm.forEach((v, i) => { d[i] = v / 32768; });
    s.buffer = buf; s.connect(ears.destination); s.onended = () => { if (playing?.source === s) stop(); }; s.start();
    playing = { source: s, button: b, key, pcm };
    window.gameHeard = { key, pcm };                                         /* for the checks */
  };
  $('game').replaceChildren(...gameTunes(music).map(([key, title]) => {
    const b = make('button', { textContent: title, title: key });
    b.dataset.key = key; b.onclick = () => play(key, b);
    return b;
  }));
}
const ownTeams = () => files.filter(f => isOwn(f) && f.path.endsWith('.team') && !f.path.endsWith('/studio.team'));
const rivals = () => [...RIVALS.map(r => ['0' + r[0], r[1]]), ...named('team')];
function starter(text, path, get, ...inside) {
  const b = make('button', {}, ...inside, text);
  b.dataset.path = path; b.onclick = () => take(get(), path);
  return b;
}
function fill(select, options) {
  const was = select.value;
  select.replaceChildren(...options.map(([value, textContent]) => make('option', { value, textContent })));
  if (options.some(o => o[0] === was)) select.value = was;
}
async function list() {
  files = await readFiles();
  $('own').replaceChildren(...madeHere(page.kind).map(t => starter(t.title, t.key, () => structuredClone(t), ...page.own(t))));
  if ($('rival')) fill($('rival'), rivals().map(([v, t]) => [v, 'ضد ' + t]));
  if ($('side')) fill($('side'), [['', 'نيكيتسو'], ...ownTeams().map(f => [valueOf(f, 'key'), nameOf(f)])]);
  page.listed?.();
}

/* ---- keeping it ---- */

const file = (kind, key, ext, body) => post(`/save?kind=${kind}&key=${key}${ext ? '&ext=' + ext : ''}`, body).then(r => r === 'ok');
async function borrow(side, change) {                                           /* a team as it is (one made here, or the game's number), but for what is tried */
  const f = ownTeams().find(f => valueOf(f, 'key') === side), n = f ? 0 : parseInt(side || '0', 16), k = art.kit(n);
  const text = f ? f.text.replace(/^key *=.*\n/m, '')
    : `display = ${T(n ? RIVALS[n - 1][1] : 'نيكيتسو')}\nbase = ${n.toString(16)}\nkit = 0F ${[k.second, k.skin, 15, k.main, k.skin].map(v => v.toString(16).padStart(2, '0')).join(' ')}\n` + [1, 2, 3, 4, 5, 6].map(n => `\n[player ${n}]\n`).join('');
  return file('team', 'studio', '', 'key = studio\n' + change(text));
}
async function save() {
  it.title = $('name').value.trim();
  if (!it.title) { say('اكتب الاسم أولًا', true); $('name').focus(); return false; }
  if (!it.key) it.key = page.kind + '_' + Date.now().toString(36);
  const ok = await file(page.kind, it.key, 'json', JSON.stringify(it)) && await page.write();
  say(ok ? 'تم الحفظ' : 'لم يُحفظ: تعذرت الكتابة على القرص', !ok);
  if (ok) { last = JSON.stringify(it); done(); await list(); $('remove').hidden = false; }
  return ok;
}
async function remove() {
  const uses = files.filter(f => /\.(tournament|team|stadium|scene|shot)$/.test(f.path) && valueOf(f, 'key') !== it.key && new RegExp('= *' + it.key + '\\b').test(f.text));
  const by = uses.find(f => !/\/studio\.\w+$/.test(f.path));
  if (by) { say('مستخدم في «' + nameOf(by) + '». غيّره هناك أولًا', true); return; }
  if (!confirm(T('تحذف «' + it.title + '»؟'))) return;
  if (uses.length) for (const kind of ['tournament', 'team', 'stadium']) await post(`/remove?kind=${kind}&key=studio`);
  say(await post(`/remove?kind=${page.kind}&key=${it.key}`) === 'ok' ? 'تم الحذف' : 'لم يُحذف');
  await page.removed?.(it);
  await list();
  first();
}
function first() {
  const own = madeHere(page.kind)[0];
  take(own ?? page.fresh(), own?.key ?? page.freshPath);
}
async function open() {                                                        /* once the page has what it needs */
  await list();
  const bake = location.hash.match(/^#bake=(\w+)$/);                            /* home.js asks: a recipe came, make its files here */
  if (bake) {
    it = madeHere(page.kind).find(t => t.key === bake[1]);
    drawAll();
    parent.postMessage(await page.write(), location.origin);
    return;
  }
  const was = kept();
  if (was) { take(JSON.parse(was), ''); keep(was); } else first();
}

const css = c => `rgb(${NES[c]})`;
function colour(label, value, set, none) {
  const pick = v => () => { set(v); changed(); };
  return make('details', { className: 'colour' }, make('summary', {}, label, make('i', { style: value == null ? '' : 'background:' + css(value), textContent: value == null ? none : '' })),
    make('div', {}, ...(none ? [button(none, '', pick(null))] : []), ...USABLE.map(c => {
      const b = button('', '', pick(c), c === value ? 'on' : '');
      b.style.background = css(c);
      return b;
    })));
}
async function cartridge() {                                                   /* the player's own games, to draw with */
  const rom = async url => { const r = await fetch(url); return r.ok ? new Uint8Array(await r.arrayBuffer()) : null; };
  const game = await rom('/rom');
  if (game) return new Art(game, await rom('/rom2'));
  $('said').textContent = 'أغلق الاستوديو وافتحه من جديد لتعمل هذه الصفحة';                /* the program is older than this page */
  return null;
}
function grass() {                                                             /* the game's first pitch: 1024 wide, from its 80th line */
  const c = make('canvas', { width: 1024, height: 400 }), pal = art.groundColours(0), im = new ImageData(1024, 400);
  art.ground(0).subarray(80 * 1024).forEach((v, i) => im.data.set([...NES[pal[v >> 2 === 2 ? 4 + (v & 3) : v & 3]], 255], 4 * i));
  c.getContext('2d').putImageData(im, 0, 0);
  return c;
}
function figure(look, team, pose = 0) {
  const c = make('canvas', { width: CELL, height: CELL });
  paintOn(c.getContext('2d'), art.draw({ look }, pose, new Uint8Array(CELL * CELL)), CELL, art.kit(team));
  return c;
}

$('save').onclick = save;
$('undo').onclick = undo;
$('remove').onclick = remove;
$('name').oninput = () => { it.title = $('name').value; changed(false); };
addEventListener('keydown', e => {
  if (e.ctrlKey && e.code === 'KeyZ' && !e.target.matches('input:not([type=range]):not([type=checkbox])')) { e.preventDefault(); undo(); }
});
fetch('/stay');
