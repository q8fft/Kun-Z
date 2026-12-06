/* shot.js - a .shot file (content/shots/README.md) as an object, and back.
 * Nothing is lost on the way: what the page has no control for stays as the file had it. */
'use strict';
const hex = n => (n < 0 ? '-' : '') + Math.abs(Math.round(n)).toString(16).toUpperCase().padStart(2, '0');
const num = s => parseInt(s, 16);
const newMove = () => ({ sprite: null, start: {}, forward: false, flip: null, move: true, ops: [], count: 0, until: 'never', value: 0, then: {} });

function readShot(text) {
  const s = { key: '', title: '', base: null, speed: null, sprite: null, sound: '', moves: [], hit: {}, keeper: {} };
  let at = null, sec = '';
  const order = {};
  for (let line of text.split(/\r?\n/)) {
    line = line.replace(/#.*/, '').trim();
    if (!line) continue;
    const head = line.match(/^\[(\w+)\s*(\w*)\]$/);
    if (head) {
      sec = head[1]; at = null;
      if (sec === 'phase') order[num(head[2])] = at = newMove();
      continue;
    }
    const i = line.indexOf('='), k = line.slice(0, i).trim(), v = line.slice(i + 1).trim(), w = v.split(/\s+/);
    if (sec === 'hit' || sec === 'keeper') { s[sec][k] = v; continue; }
    if (!at) { s[k] = ['base', 'speed', 'sprite'].includes(k) ? num(v) : v; continue; }
    if (k === 'sprite') at.sprite = num(v);
    else if (k === 'flip') at.flip = num(v);
    else if (k === 'dir') at.forward = true;
    else if (k === 'move') at.move = v === 'yes';
    else if (k === 'count') at.count = { up: 1, down: -1, keep: 0 }[v];
    else if (k === 'start') for (let j = 0; j < w.length; j += 2) at.start[w[j]] = num(w[j + 1]);
    else if (k === 'until') { at.until = w[0]; at.value = w[1] ? num(w[1]) : 0; }
    else if (k === 'then') for (let j = 0; j < w.length; j++) {
      if (['hold', 'move'].includes(w[j])) at.then[w[j]] = true;
      else if (w[j] === 'aim_goal') at.then.aim = 'goal';
      else if (w[j] === 'aim') at.then.aim = w[++j];                             /* goal, mate, foe or keeper */
      else { at.then[w[j]] = num(w[j + 1]); j++; }
    }
    else at.ops.push(k === 'wave' ? { k, f: w[0], shift: num(w[1]), v: num(w[2]) } : w.length > 1 ? { k, f: w[0], v: num(w[1]) } : { k });
  }
  const list = Object.keys(order).map(Number).sort((a, b) => a - b);
  s.moves = list.map(n => order[n]);
  for (const m of s.moves) if (m.then.phase) m.then.phase = order[m.then.phase];      /* the move itself: moves get moved */
  return s;
}

function writeShot(s, key) {
  const out = ['key = ' + (key || s.key), 'title = ' + s.title.replace(/[#\r\n]/g, ' ')];
  if (s.base) out.push('base = ' + hex(s.base));
  for (const k of ['speed', 'sprite']) if (s[k] !== null) out.push(k + ' = ' + hex(s[k]));
  if (s.sound) out.push('sound = ' + s.sound);
  s.moves.forEach((m, i) => {
    out.push('', '[phase ' + (i + 1) + ']');
    if (m.sprite !== null) out.push('sprite = ' + hex(m.sprite));
    const start = Object.entries(m.start).map(([k, v]) => k + ' ' + hex(v));
    if (start.length) out.push('start = ' + start.join(' '));
    if (m.forward) out.push('dir = forward');
    if (m.flip !== null) out.push('flip = ' + hex(m.flip));
    if (!m.move) out.push('move = no');
    for (const o of m.ops) out.push(o.k + ' = ' + (o.f ? [o.f, ...(o.k === 'wave' ? [hex(o.shift)] : []), hex(o.v)].join(' ') : 'yes'));
    if (m.count) out.push('count = ' + (m.count > 0 ? 'up' : 'down'));
    if (m.until === 'never') return;
    out.push('until = ' + m.until + (['count', 'z_above'].includes(m.until) ? ' ' + hex(m.value) : ''));
    const then = Object.entries(m.then).filter(([, v]) => v !== false)
      .map(([k, v]) => v === true ? k : k === 'aim' ? (v === 'goal' ? 'aim_goal' : 'aim ' + v) : k + ' ' + (k === 'phase' ? s.moves.indexOf(v) + 1 : hex(v)));
    if (then.length) out.push('then = ' + then.join(' '));
  });
  for (const sec of ['hit', 'keeper']) {
    const e = Object.entries(s[sec]);
    if (e.length) out.push('', '[' + sec + ']', ...e.map(([k, v]) => k + ' = ' + v));
  }
  return out.join('\n') + '\n';
}
if (typeof module !== 'undefined') module.exports = { readShot, writeShot, newMove };
