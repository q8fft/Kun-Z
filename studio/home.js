/* home.js - the first page: playing, what was made here, and things that go from one player to another.
 *
 * A .kunz file is JSON: { kunz: 1, title, things: [{ kind, key, ext, text }] }. It holds recipes, texts and the player's own
 * recordings, never a picture: pictures are made of the cartridge, so they are made again here, by the pages that make them. */
'use strict';
const GROUNDS = ['عشب', 'تراب', 'خرسانة', 'رمل', 'جليد', 'حجارة'];
const KINDS = { shot: ['shots', 'تسديدة'], song: ['music', 'موسيقى'], sound: ['sounds', 'صوت', 'sound.html'], ai: ['ai', 'شخصية', 'mind.html'], tactic: ['tactics', 'خطة', 'plan.html'], team: ['teams', 'فريق', 'team.html'], stadium: ['stadiums', 'ملعب', 'stadium.html'], scene: ['scenes', 'قصة', 'scene.html'], tournament: ['tournaments', 'بطولة', 'cup.html'] };
let files = [];

/* ---- playing ---- */

async function play(how) { const ok = await post('/match?' + how) === 'ok'; say(ok ? 'تُفتح اللعبة…' : 'لم تُفتح اللعبة', !ok); }
$('whole').onclick = () => play('game=1');
$('match').onclick = () => tryMatch({ team: $('side').value, rival: $('rival').value, stadium: $('place').value });
async function cups() {
  $('cups').replaceChildren(...await Promise.all(namedIn(files, 'tournament').map(async ([key, title]) => {
    const n = +await (await fetch('/saved?tournament=' + key)).text();
    return make('li', {}, make('b', { textContent: title }), ...(n > 1 ? [button('أكمل من الجولة ' + n, '', () => play(`tournament=${key}&continue=1`), 'go')] : []), button('العب', '', () => play('tournament=' + key)));
  })));
}

/* ---- what was made here, and giving it away ---- */

function things() {                                                             /* what can be given: a recipe, a shot, a recording */
  return Object.entries(KINDS).flatMap(([kind, [dir, , page]]) => files.filter(f => f.path.startsWith(HOME + dir + '/') && f.path.endsWith(page ? '.json' : '.' + kind)).map(f => {
    const key = f.path.match(/(\w+)\.\w+$/)[1];
    return { kind, key, ext: page ? 'json' : '', text: f.text, title: page ? JSON.parse(f.text).title : nameOf(f) };
  }));
}
async function packed(thing) {                                                  /* with everything it uses */
  const all = things(), out = [thing];
  for (const t of out) out.push(...all.filter(o => !out.some(x => x.key === o.key) && new RegExp('\\b' + o.key + '\\b').test(t.text)));
  const bytes = async k => new Uint8Array(await (await fetch(`/file?path=${HOME}music/${k}.wav`)).arrayBuffer());
  for (const t of out.filter(t => t.kind === 'song')) {                         /* a recording, or the notes as they were written */
    const notes = files.find(f => f.path === `${HOME}music/${t.key}.json`);
    let s = '';
    if (!notes) for (const b of await bytes(t.key)) s += String.fromCharCode(b);
    out.push(notes ? { kind: 'song', key: t.key, ext: 'json', text: notes.text } : { kind: 'song', key: t.key, ext: 'wav', text: btoa(s) });
  }
  return JSON.stringify({ kunz: 1, title: thing.title, things: out.map(({ kind, key, ext, text }) => ({ kind, key, ext, text })) });
}
async function give(thing) {
  const a = make('a', { href: URL.createObjectURL(new Blob([await packed(thing)])), download: thing.title.replace(/[\\/:*?"<>|]/g, ' ') + '.kunz' });
  a.click();
  say('حُفظ الملف في مجلد التنزيلات. أرسله لمن تريد');
}

/* ---- taking what another made ---- */

const bake = (kind, key) => new Promise(done => {                               /* its own page makes its pictures, unseen */
  const f = make('iframe', { src: `${KINDS[kind][2]}#bake=${key}`, className: 'unseen' });
  const end = ok => { removeEventListener('message', heard); f.remove(); done(ok); }, heard = e => { if (e.source === f.contentWindow) end(e.data === true); };
  addEventListener('message', heard);
  setTimeout(end, 60000, false);
  document.body.append(f);
});
async function bring(text) {
  let got;
  try {
    got = JSON.parse(text);
    if (got.kunz !== 1 || !got.things.length || !got.things.every(t => KINDS[t.kind] && /^[a-z0-9_]{1,31}$/.test(t.key) && ['', 'json', 'wav'].includes(t.ext) && typeof t.text === 'string')) throw 0;
    for (const t of got.things) if (t.ext === 'json' && JSON.parse(t.text).key !== t.key) throw 0;
  } catch { say('هذا الملف ليس من Kun-Z', true); return; }
  const mine = things(), same = got.things.filter(t => mine.some(m => m.key === t.key && m.ext === t.ext && m.text !== t.text));
  if (same.length && !confirm(T('عندك نسخة أخرى مما في هذا الملف. تستبدلها؟'))) return;
  say('نضيف ما في الملف…');
  let ok = true;
  for (const t of got.things) ok = ok && await post(`/save?kind=${t.kind}&key=${t.key}${t.ext && '&ext=' + t.ext}`, t.ext === 'wav' ? Uint8Array.from(atob(t.text), c => c.charCodeAt(0)) : t.text) === 'ok';
  for (const kind in KINDS) for (const t of got.things) if (ok && t.kind === kind && t.ext === 'json' && KINDS[kind][2]) ok = await bake(kind, t.key);
  await list();
  say(ok ? 'أضيف: ' + got.title : 'لم يُضف كل ما في الملف', !ok);
}
$('bring').onchange = async () => { const f = $('bring').files[0]; $('bring').value = ''; if (f) bring(await f.text()); };
$('example').onclick = async () => {                                            /* it speaks the player's language */
  const got = JSON.parse(await (await fetch('/example.kunz')).text());
  for (const t of got.things) t.text = t.text.replace(/("(?:title|name)":")([^"]+)|(^title = )(.+)/gm, (_, a, b, c, d) => (a ?? c) + T(b ?? d));
  bring(JSON.stringify({ ...got, title: T(got.title) }));
};
addEventListener('dragover', e => e.preventDefault());
addEventListener('drop', async e => { e.preventDefault(); const f = e.dataTransfer.files[0]; if (f) bring(await f.text()); });

async function list() {
  files = await readFiles();
  const fill = (id, options) => $(id).replaceChildren(...options.map(([value, textContent]) => make('option', { value, textContent })));
  fill('side', [['', 'نيكيتسو'], ...namedIn(files, 'team')]);
  fill('rival', [...RIVALS.map(r => ['0' + r[0], r[1]]), ...namedIn(files, 'team')].map(([v, t]) => [v, 'ضد ' + t]));
  fill('place', [...GROUNDS.map((g, i) => [i, g]), ...namedIn(files, 'stadium')].map(([v, t]) => [v, 'على ' + t]));
  const made = things();
  $('made').replaceChildren(...made.map(t => make('li', {}, make('small', { textContent: KINDS[t.kind][1] }), make('b', { textContent: t.title }), button('شاركها', 'ملف واحد فيه كل ما تحتاجه', () => give(t)))),
    ...(made.length ? [] : [make('li', { textContent: 'لا شيء بعد. ابدأ من الأعلى، أو أضف المثال الجاهز.' })]));
  await cups();
}
addEventListener('focus', cups);
fetch('/stay');
list();
