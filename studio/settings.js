/* settings.js - the picture, the sound and the controls: config.ini and kunz.ini beside the program. */
'use strict';
const KEYS = { up: 'أعلى', down: 'أسفل', left: 'يسار', right: 'يمين', b: 'تسديد', a: 'تمرير', start: 'توقف', select: 'اختيار' };
const USUAL = { 'Keyboard.Player1|a': 'Z', 'Keyboard.Player1|b': 'X', 'Keyboard.Player1|select': '\\', 'Keyboard.Player1|start': 'Return', 'Keyboard.Player1|up': 'Up', 'Keyboard.Player1|down': 'Down',
  'Keyboard.Player1|left': 'Left', 'Keyboard.Player1|right': 'Right', 'Input|Player1Source': '1', 'Input|Player2Source': '2', 'Audio|Volume': '100', 'Kun-Z|View': 'wide', 'Kun-Z|Motion': 'smooth', 'Display|Fullscreen': '0' };
const SEQUEL = 'cb1d51fc66910759dc74fcdbf408aefd2475811667a3135033b96bea40c10851';
let values = {}, asking = null;

function read(text) {
  let section = '';
  values = { ...USUAL };
  for (const l of text.split(/\r?\n/)) {
    const s = l.match(/^\[(.+)\]/), v = l.match(/^([^#=]+?)\s*=\s*(.*?)\s*$/);
    if (s) section = s[1]; else if (v) values[section + '|' + v[1]] = v[2];
  }
}
async function set(key, value) {
  values[key] = String(value);
  const answer = await fetch('/settings', { method: 'POST', body: key + '|' + value + '\n' }).catch(() => ({}));
  say(answer.ok ? 'تم الحفظ' : 'لم يُحفظ: تعذرت الكتابة على القرص', !answer.ok);
}
const changed = () => {}, drawAll = () => {};

/* ---- keys, by the names the window knows (SDL) ---- */

const SIGNS = { Minus: '-', Equal: '=', BracketLeft: '[', BracketRight: ']', Backslash: '\\', Semicolon: ';', Quote: "'", Backquote: '`', Comma: ',', Period: '.', Slash: '/', Enter: 'Return', NumpadEnter: 'Keypad Enter',
  NumpadAdd: 'Keypad +', NumpadSubtract: 'Keypad -', NumpadMultiply: 'Keypad *', NumpadDivide: 'Keypad /', NumpadDecimal: 'Keypad .' };
const keyName = code => SIGNS[code] ?? code.replace(/^(Key|Digit|Arrow)/, '').replace(/^Numpad/, 'Keypad ').replace(/^(Shift|Alt)(Left|Right)$/, '$2 $1').replace(/^Control(Left|Right)$/, '$1 Ctrl').replace(/^(Page)(Up|Down)$/, '$1$2');
addEventListener('keydown', async e => {
  if (!asking) return;
  e.preventDefault();
  const key = asking;
  asking = null;
  if (e.code !== 'Escape') await set(key, keyName(e.code));
  drawKeys();
}, true);
function drawKeys() {
  $('keys').replaceChildren(...[1, 2].map(n => {
    const source = `Input|Player${n}Source`, keys = values[source] === '1';
    return make('div', {}, make('h2', { textContent: 'اللاعب ' + n }), choice('يلعب بـ', [['1', 'لوحة المفاتيح'], ['2', 'يد تحكم'], ['0', 'لا أحد']], values[source], v => set(source, v).then(drawKeys)),
      ...(keys ? Object.entries(KEYS).map(([k, name]) => {
        const id = `Keyboard.Player${n}|${k}`, b = button(asking === id ? 'اضغط المفتاح…' : values[id] && values[id] !== 'None' ? values[id] : '—', '', () => { asking = id; b.blur(); drawKeys(); }, asking === id ? 'on' : '');
        b.dir = 'ltr';
        return make('label', { className: 'choice' }, make('span', { textContent: name }), b);
      }) : values[source] === '2' ? [make('small', { textContent: 'وصّلها فتعمل: A تمرير، وX تسديد.' })] : []));
  }));
}

async function sequel() {
  const there = (await fetch('/rom2')).ok;
  $('sequel').replaceChildren(there ? 'موجود: رؤوس لاعبيه وفرقه في صانع الفرق.' : 'إن كانت عندك لعبة Kunio-kun no Nekketsu Soccer League، تظهر رؤوس لاعبيها في صانع الفرق.', ...(there ? [] : [
    make('label', { className: 'file' }, 'اختر ملفها…', Object.assign(make('input', { type: 'file', accept: '.nes' }), { onchange: async e => {
      const b = await e.target.files[0].arrayBuffer(), sum = [...new Uint8Array(await crypto.subtle.digest('SHA-256', b))].map(v => v.toString(16).padStart(2, '0')).join('');
      if (sum !== SEQUEL) { say('ليس هذا الملف المطلوب', true); return; }
      say(await post('/rom2', b) === 'ok' ? 'تم الحفظ' : 'لم يُحفظ: تعذرت الكتابة على القرص');
      sequel();
    } }))]));
}
(async () => {
  read(await (await fetch('/settings')).text());
  $('picture').append(choice('عرض الصورة', [['wide', 'واسعة 16:9'], ['21:9', 'أوسع 21:9'], ['fit', 'بعرض النافذة'], ['narrow', 'كاللعبة الأصلية']], values['Kun-Z|View'], v => set('Kun-Z|View', v)),
    choice('الحركة', [['smooth', 'سلسة'], ['steps', 'كاللعبة الأصلية']], values['Kun-Z|Motion'], v => set('Kun-Z|Motion', v)),
    choice('النافذة', [['0', 'نافذة'], ['1', 'ملء الشاشة']], values['Display|Fullscreen'], v => set('Display|Fullscreen', v)));
  const volume = slider('مستوى الصوت', 0, 100, 5, +values['Audio|Volume'], () => {}, v => v + '%');
  volume.querySelector('input').onchange = e => set('Audio|Volume', e.target.value);
  $('sound').append(volume);
  drawKeys(); sequel();
})();
fetch('/stay');
