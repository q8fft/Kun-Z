/* art.js - the players' drawings, made from the player's own cartridge (tools/frame_guide.py is the same in Python).
 *
 * A player is a recipe, not a picture: whose head he has, his colours, and what was painted on him. Paint belongs
 * to a piece of the body, so a drawing on one pose is there in all 42. A pose can also be drawn from nothing, frame after
 * frame (`own`). The sheet for the game (`frames` in a .team file) is made from the recipe, so what is shared is only what a hand drew.
 *
 * Colour codes: 0 clear; 1 outline and hair, 2 white, 3 skin; 4-6 the same three with the kit's colour for 5; 7 + n: NES colour n. */
'use strict';
const CELL = 64, POSES = 42, SHEETS = 16, KIT = [null, 'line', 'second', 'skin', 'line', 'main', 'skin'];

const NES = Array.from({ length: 64 }, (_, value) => {                          /* as the engine shows them: tools/art/nes_palette.py */
  const hue = value & 15, level = hue > 13 ? 1 : value >> 4, LOW = [.35, .518, .962, 1.55], HIGH = [1.094, 1.506, 1.962, 1.962];
  let low = LOW[level], high = HIGH[level], y = 0, u = 0, v = 0;
  if (hue === 0) low = high;
  if (hue > 12) high = low;
  for (let p = 0; p < 12; p++) {
    const s = (((hue + p) % 12 < 6 ? high : low) - .518) / (1.962 - .518), a = Math.PI * (p - .5) / 6;
    y += s / 12; u += s * Math.cos(a) / 6; v -= s * Math.sin(a) / 6;
  }
  return [y + 1.14 * v, y - .395 * u - .581 * v, y + 2.032 * u].map(c => c <= 0 ? 0 : c >= 1 ? 255 : Math.floor(c * 255 + .5));
});
const USABLE = [...NES.keys()].filter(v => v === 15 || (v !== 13 && (v & 15) < 14));        /* one black is enough */

const KANA = 'ا ي و ي و كا كي كو كي كو سا شي سو سي سو تا تشي تسو تي تو نا ني نو ني نو ها هي فو هي هو ما مي مو مي مو يا يو يو را ري رو ري رو وا و ن'.split(' ');
const VOICED = { كا: 'غا', كي: 'غي', كو: 'غو', سا: 'زا', شي: 'جي', سو: 'زو', سي: 'زي', تا: 'دا', تشي: 'جي', تسو: 'زو', تي: 'دي', تو: 'دو', ها: 'با', هي: 'بي', فو: 'بو', هو: 'بو' };
const LATIN = 'a i u e o ka ki ku ke ko sa shi su se so ta chi tsu te to na ni nu ne no ha hi fu he ho ma mi mu me mo ya yu yo ra ri ru re ro wa wo n'.split(' ');
const SOFT = { k: 'g', s: 'z', sh: 'j', t: 'd', ch: 'j', ts: 'z', h: 'b', f: 'b' };

/* A drawn frame: a letter for each pixel's code, with how often it comes if more than once. */
const pack = px => Array.from(px, v => String.fromCharCode(0x100 + v)).join('').replace(/(.)\1+/g, (r, c) => c + r.length);
const unpack = s => Uint8Array.from(s.replace(/(\D)(\d+)/g, (_, c, n) => c.repeat(n)), c => c.charCodeAt(0) - 0x100);

class Art {
  constructor(rom, sequel) {
    this.prg = rom.subarray(16, 16 + 0x20000); this.chr = rom.subarray(16 + 0x20000);
    if (sequel) { this.prg2 = sequel.subarray(16); this.chr2 = sequel.subarray(16 + sequel[4] * 0x4000); }
    this.poses = Array.from({ length: POSES }, (_, f) => this.record(this.at(8, 0x8032 + 2 * f) | this.at(8, 0x8033 + 2 * f) << 8));
    this.tiles = new Map();
  }
  at(bank, a) { return this.prg[bank * 0x2000 + (a & 0x1FFF)]; }

  record(p) {                                                                  /* the pieces of a pose */
    const rd = a => this.prg[8 * 0x2000 + a - 0x8000], w = a => rd(a) | rd(a + 1) << 8, s8 = v => v > 127 ? v - 256 : v, out = [];
    while (rd(p)) {
      let n = rd(p), ti, of, attr;
      if (n === 0xFF) { out.push(...this.record(w(p + 1))); p += 3; continue; }
      if (n === 0xFE) { n = rd(p + 1); const a = w(p + 2); ti = w(p + 4); of = w(p + 6); p += 8; attr = i => rd(a + i); }
      else { const a = rd(p + 1); ti = w(p + 2); of = w(p + 4); p += 6; attr = () => a; }
      for (let i = 0; i < n; i++) out.push({ tile: rd(ti + i), attr: attr(i), x: 28 + s8(rd(of + 2 * i)), y: 36 - s8(rd(of + 2 * i + 1)) });
    }
    return out;
  }

  /* The 64 pixels (0-3) of a body piece, as the player with this look has it. look: [game 1 or 2, team, member]. */
  piece(look, tile) {
    const id = look + '/' + tile;
    let t = this.tiles.get(id);
    if (t) return t;
    if (look[0] === 2 && !this.chr2) look = [1, 1 + look[1] % 12, look[2]];         /* a friend has the sequel, this player does not */
    const [game, team, m] = look, pattern = (chr, banks, n) => chr.subarray(banks[n >> 6] * 0x400 + (n & 63) * 16);
    let b;
    if (game === 2 && tile < 6)
      b = pattern(this.chr2, [8, this.prg2[5 * 0x4000 + 0x3DF7 + 2 * team]], this.prg2[4 * 0x4000 + 0x2C6 + 6 * (0x12 + m) + tile]);
    else {
      const side = game === 2 ? 3 : team, head = side ? 10 + m : m;
      let n = tile;                                                            /* 0E:DBB9, 0E:DD93 */
      if (tile < 2) n = head ? tile + 0xBE + 2 * head : tile;
      else if (tile === 2) n = head ? 0xDD + head : tile;
      else if (tile === 3 && [2, 4, 6, 7, 9, 11].includes(side) || tile > 3 && tile < 8 && [2, 6, 11].includes(side)) n = tile + 0xEA;
      b = pattern(this.chr, [0x60, 0x61, 0x62, this.at(14, 0xD273 + side)], n);
    }
    t = Uint8Array.from({ length: 64 }, (_, i) => b[i >> 3] >> 7 - (i & 7) & 1 | (b[8 + (i >> 3)] >> 7 - (i & 7) & 1) << 1);
    this.tiles.set(id, t);
    return t;
  }

  /* Colour one pixel of a piece as this player wears it. */
  worn(p, tile, t, i, second) {
    const v = t[i];
    if (!v) return 0;
    if (v === 3 && p.skin != null) return 7 + p.skin;
    if (v === 1 && p.hair != null && tile < 8) {                               /* hair is where the dark is two pixels thick; lines stay */
      const x = i & 7, y = i >> 3, dark = (a, b) => a >= 0 && a < 8 && b >= 0 && b < 8 && t[b * 8 + a] === 1;
      for (const [dx, dy] of [[0, 0], [-1, 0], [0, -1], [-1, -1]])
        if (dark(x + dx, y + dy) && dark(x + dx + 1, y + dy) && dark(x + dx, y + dy + 1) && dark(x + dx + 1, y + dy + 1)) return 7 + p.hair;
    }
    return v + (second ? 3 : 0);
  }

  /* Draw pose f of player p into a picture of codes, w wide. `who`, if given, notes the piece each pixel came from. */
  draw(p, f, px, w = CELL, x0 = 0, y0 = 0, who, step = 0) {
    const drawn = p.own?.[f];
    if (drawn) {
      unpack(drawn[step % drawn.length]).forEach((v, i) => { if (v) px[(y0 + Math.floor(i / CELL)) * w + x0 + i % CELL] = v; });
      return px;
    }
    this.poses[f].forEach((c, n) => {
      const t = this.piece(p.look, c.tile), over = p.paint?.[c.tile];
      const put = (x, y, v, real) => {                                          /* x, y on the piece as it is drawn */
        const X = c.x + (c.attr & 0x40 ? 7 - x : x), Y = c.y + (c.attr & 0x80 ? 7 - y : y);
        if (X < 0 || X >= CELL || Y < 0 || Y >= CELL) return;
        if (v) px[(y0 + Y) * w + x0 + X] = v;
        if (who && (v || real && who[Y * CELL + X] === undefined)) who[Y * CELL + X] = [c.tile, x, y, n];
      };
      for (let i = 0; i < 64; i++) {
        const own = over?.[(i & 7) + ',' + (i >> 3)];
        put(i & 7, i >> 3, own ?? this.worn(p, c.tile, t, i, c.attr & 1), true);
      }
      for (const k in over ?? {}) { const [x, y] = k.split(',').map(Number); if (x < 0 || x > 7 || y < 0 || y > 7) put(x, y, over[k]); }
    });
    return px;
  }
  /* The piece a pixel of pose f belongs to: the one that shows there, or the nearest. */
  touch(p, f, x, y) {
    const who = [];
    this.draw(p, f, new Uint8Array(CELL * CELL), CELL, 0, 0, who);
    const hit = who[y * CELL + x];
    if (hit) return hit;
    let best, far = 1e9;
    this.poses[f].forEach((c, n) => {
      const d = Math.hypot(Math.max(c.x - x, 0, x - c.x - 7), Math.max(c.y - y, 0, y - c.y - 7));
      if (d < far) { far = d; best = [c.tile, c.attr & 0x40 ? 7 - x + c.x : x - c.x, c.attr & 0x80 ? 7 - y + c.y : y - c.y, n]; }
    });
    return far < 12 ? best : null;
  }
  sheet(p) {
    const counts = Object.values(p.own ?? {}).map(l => l.length);                 /* every pose has as many steps as fit all that were drawn */
    let steps = 1;
    while (steps < SHEETS && counts.some(n => steps % n)) steps++;
    const px = new Uint8Array(7 * CELL * 6 * CELL * steps);
    for (let s = 0; s < steps; s++) for (let f = 0; f < POSES; f++) this.draw(p, f, px, 7 * CELL, f % 7 * CELL, (6 * s + Math.floor(f / 7)) * CELL, undefined, s);
    return px;
  }

  /* His face in the status bar: the game's own, or himself if he is not the game's any more. 16 x 21 codes. */
  face(p) {
    const [game, team, m] = p.look, out = new Uint8Array(16 * 21);
    if (game === 1 && p.hair == null && p.skin == null && !Object.keys(p.paint ?? {}).length && !p.own?.[0]) {
      const who = 2 * (team ? 10 + m + 6 * (team - 1) : m) + 4;
      [0xB0, 0xB0, who, who + 1, 2, 3].forEach((n, i) => {
        const b = this.chr.subarray((0x38 + (n >> 6)) * 0x400 + (n & 63) * 16);
        for (let k = 0; k < 64; k++) {
          const y = (i >> 1) * 8 + (k >> 3) - 3;
          if (y >= 0) out[y * 16 + (i & 1) * 8 + (k & 7)] = [7 + 0x2A, 7 + 15, 7 + 0x30, 3][b[k >> 3] >> 7 - (k & 7) & 1 | (b[8 + (k >> 3)] >> 7 - (k & 7) & 1) << 1];
        }
      });
      return out;
    }
    const px = this.draw(p, 0, new Uint8Array(CELL * CELL));
    let x0 = CELL, y0 = CELL;
    px.forEach((v, i) => { if (v) { x0 = Math.min(x0, i % CELL); y0 = Math.min(y0, Math.floor(i / CELL)); } });
    for (let i = 0; i < 16 * 21; i++) {
      const y = i >> 4, v = y < 4 ? 0 : px[(y0 + y - 4) * CELL + x0 + i % 16];
      out[i] = y === 0 ? 7 + 15 : v || 7 + 0x2A;
    }
    return out;
  }

  /* ---- the grounds: 1024 x 480 codes, 4 x sub-palette + value (recomp/extras/stadium_art.c has the same) ---- */
  ground(g) {
    const px = new Uint8Array(1024 * 480), E = 0x1C000 - 0xC000, rd = a => this.prg[a], w = (b, a) => rd(b + a) | rd(b + a + 1) << 8, list = E + w(E, 0xC8FC + 2 * g);
    for (let s = 0; s < 8; s++) {
      const r = E + 0xC986 + 8 * (rd(list + s) & 0x7F), b = rd(r + 7) * 0x4000 - 0x8000, rows = w(r, 0), attrs = b + w(r, 2);
      for (let y = 0; y < 240; y++) for (let x = 0, row = b + w(b, rows + (y >> 3) * 2); x < 256; x++) {
        const t = rd(row + (x >> 3)), c = rd(r + (t < 128 ? 5 : 6)) * 0x400 + (t & 127) * 16 + (y & 7);
        const v = this.chr[c] >> 7 - (x & 7) & 1 | (this.chr[c + 8] >> 7 - (x & 7) & 1) << 1, a = rd(attrs + (y >> 5) * 8 + (x >> 5)) >> (y >> 4 & 1) * 4 + (x >> 4 & 1) * 2 & 3;
        px[((s < 4 ? 240 : 0) + y) * 1024 + (s & 3) * 256 + x] = v ? 4 * a + v : 0;
      }
    }
    return px;
  }
  /* ---- the places and people of the game's own story ---- */
  room(n, from, to, ...changes) {                                                          /* its picture as NES colours, from one row of tiles to another: 0E:CC46 */
    const r = 0xCB06 + 8 * n, two = (b, a) => this.at(b, a) | this.at(b, a + 1) << 8, bank = this.at(14, r + 7);
    let pal = two(14, 0xD3CF + 2 * this.at(14, r + 4));                         /* its palette ($052A), unless a change gives another */
    /* byte 7 under 6 is the 16K bank of the stream; else the stream is in the pictures' memory: 1K banks `bank` on at PPU $0000,
       read through $2007 (0E:CC62, CDC6) */
    const names = new Uint8Array(0x800), out = new Uint8Array(256 * 240).fill(15), get = a => bank < 6 ? this.prg[bank * 0x4000 - 0x8000 + a] : a < 0x8000 ? this.chr[bank * 0x400 + (a & 0xFFF)] : this.at(a >> 13 & 1 | 14, a);
    let to_ = 0;
    const put = v => { names[to_++ & 0x7FF] = v; }, run = a => {
      for (;;) {
        const c = get(a++), many = (c & 63) || 256;
        if (!c) {
          const d = get(a++);
          if (!d) return;
          const e = get(a++);
          if (d >> 4 === 2) to_ = d << 8 | e; else run(d << 8 | e);
        } else if (c < 64) { const v = get(a++); for (let i = 0; i < c; i++) put(v); }
        else if (c < 128) for (let i = 0; i < many; i++) put(get(a++));
        else {
          const times = get(a++) || 256;
          for (let k = 0; k < times; k++) for (let i = 0; i < many; i++) put(get(c < 192 ? a : a + i));
          a += c < 192 ? 1 : many;
        }
      }
    };
    run(two(14, r));
    let split = [[0]];                                                          /* [[row, 2K bank under 128, from 128], ...]: the banks a screen changes on its way down */
    for (let a of changes) {
      if (a?.split) { split = a.split; continue; }
      if (a?.palette !== undefined) { pal = two(14, 0xD3CF + 2 * a.palette); continue; }
      if (typeof a === 'object') { a.tiles.forEach((t, i) => { names[a.at + (a.down ? 32 : 1) * i & 0x7FF] = t; }); continue; }       /* { at, down, tiles } */
      for (; this.at(15, a); a += 4 + this.at(15, a + 3)) {                     /* tiles beside or below each other: where, how, how many, which */
        to_ = this.at(15, a) << 8 | this.at(15, a + 1);
        for (let i = 0; i < this.at(15, a + 3); i++) names[to_ + (this.at(15, a + 2) ? 32 : 1) * i & 0x7FF] = this.at(15, a + 4 + i);
      }
    }
    this.names = names;                                                       /* (for checks: the nametable as drawn) */
    for (let y = 8 * from; y < 8 * to; y++) for (let x = 0; x < 256; x++) {
      const band = split.findLast(b => b[0] <= y >> 3) ?? [0], lo = band[1] ?? this.at(14, r + 5), hi = band[2] ?? this.at(14, r + 6);
      const t = names[(y >> 3) * 32 + (x >> 3)], a = names[0x3C0 + (y >> 5) * 8 + (x >> 5)] >> (y >> 4 & 1) * 4 + (x >> 4 & 1) * 2 & 3, c = (t < 128 ? lo : hi) * 0x400 + (t & 127) * 16 + (y & 7);
      const v = this.chr[c] >> 7 - (x & 7) & 1 | (this.chr[c + 8] >> 7 - (x & 7) & 1) << 1;
      out[y * 256 + x] = this.at(14, pal + (v ? 4 * a + v : 0)) & 63;
    }
    return out;
  }
  /* A picture of the game's story people, as NES colours + 1: of drawing kind `kind` ($B3, list at 08:8020 + 2 kind), with the
     sprite banks and palette (0E:D431 + 2i) of its room (0F:EDB3). Kind 4 in the school. */
  storyPose(f, look = { kind: 4, banks: [0x5A, 0x5B, 0x5C, 0x5D], palette: 6 }) {
    const rd = a => this.prg[0x10000 + a - 0x8000], list = rd(0x8020 + 2 * look.kind) | rd(0x8021 + 2 * look.kind) << 8;
    const pal = this.at(14, 0xD431 + 2 * look.palette) | this.at(14, 0xD432 + 2 * look.palette) << 8, out = new Uint8Array(CELL * CELL);
    for (const c of this.record(rd(list + 2 * f) | rd(list + 2 * f + 1) << 8)) {
      const b = look.banks[c.tile >> 6] * 0x400 + (c.tile & 63) * 16;
      for (let i = 0; i < 64; i++) {
        const v = this.chr[b + (i >> 3)] >> 7 - (i & 7) & 1 | (this.chr[b + 8 + (i >> 3)] >> 7 - (i & 7) & 1) << 1, x = c.x + (c.attr & 0x40 ? 7 - (i & 7) : i & 7), y = c.y + (c.attr & 0x80 ? 7 - (i >> 3) : i >> 3);
        if (v && x >= 0 && x < CELL && y >= 0 && y < CELL && !out[y * CELL + x]) out[y * CELL + x] = 1 + (this.at(14, pal + 4 * (c.attr & 3) + v) & 63);
      }
    }
    return out;
  }
  letter(tile, x, y) { const b = tile * 16 + y; return (this.chr[b] | this.chr[b + 8]) >> 7 - x & 1; }       /* the game's own letters */
  groundColours(g) { const p = this.at(14, 0xCFE2 + 2 * g) | this.at(14, 0xCFE3 + 2 * g) << 8; return Array.from({ length: 8 }, (_, i) => this.at(14, p + i)); }
  stones() {                                                                   /* 05:B4A8: the fifth ground's */
    const out = [];
    for (let a = 0xB4A8; this.at(5, a) !== 0xFF; a += 4) out.push({ wide: this.at(5, a) > 127, x: (this.at(5, a) & 127) << 8 | this.at(5, a + 1), y: this.at(5, a + 2) << 8 | this.at(5, a + 3) });
    return out;
  }
  stone(wide) {                                                                /* one as it is drawn there */
    const g = this.stony ??= this.ground(5), s = this.stones().find(s => s.wide === wide), w = wide ? 16 : 8;
    return Uint8Array.from({ length: w * 8 }, (_, i) => g[(472 - s.y + Math.floor(i / w)) * 1024 + s.x + i % w]);
  }

  /* ---- the game's own numbers ---- */
  kit(team) { const a = this.at(14, 0xD032 + 2 * team) | this.at(14, 0xD033 + 2 * team) << 8; return { second: this.at(14, a + 1), skin: this.at(14, a + 2), main: this.at(14, a + 4) }; }
  player(team, m) {
    const cls = team ? team + 9 : m, s8 = v => v > 127 ? v - 256 : v;
    return { name: this.name(team, m), look: [1, team, m], stamina: this.at(5, 0xB17A + cls), speed: s8(this.at(12, 0x9FBD + cls)) };
  }
  shotOf(team) { return this.at(13, 0xB37C + (team ? team + 9 : 0)); }
  name(team, m) {
    if (team > 11) return 'لاعب ' + (m + 1);
    const at = this.at(6, 0x9F4B + 2 * team) | this.at(6, 0x9F4C + 2 * team) << 8, rd = a => this.prg[6 * 0x2000 + a - 0x8000];
    let s = '';
    for (let i = 0; i < 5; i++) {
      const mark = rd(at + 10 * m + i), t = rd(at + 10 * m + 5 + i) & 0x3F;
      if (t < 1 || t > 46) continue;
      if (typeof ENGLISH !== 'undefined' && ENGLISH) {
        s += LATIN[t - 1].replace(/^[^aeiou]+/, c => mark === 0x39 ? 'p' : mark === 0x38 ? SOFT[c] ?? c : c);
        continue;
      }
      const k = s ? KANA[t - 1] : ['أ', 'إي', 'أو', 'إي', 'أو'][t - 1] ?? KANA[t - 1];
      s += mark === 0x39 ? k.replace(/^[هف]/, 'ب') : mark === 0x38 ? VOICED[k] ?? k : k;
    }
    if (/^[a-z]/.test(s)) return s[0].toUpperCase() + s.slice(1);
    return s.replace(/([اوي])\1+/g, '$1') || 'لاعب ' + (m + 1);
  }
}

/* A colour code as [r, g, b]; kit: { main, second, skin } as NES colours. */
const colourOf = (code, kit) => NES[code >= 7 ? code - 7 : KIT[code] === 'line' ? 15 : kit[KIT[code]]];
function paintOn(ctx, px, w, kit, x0 = 0, y0 = 0) {
  const im = ctx.createImageData(w, px.length / w);
  px.forEach((v, i) => { if (v) im.data.set([...colourOf(v, kit), 255], 4 * i); });
  ctx.putImageData(im, x0, y0);
}

/* A picture of codes as an indexed PNG: the engine reads entries 1-6 as the kit's colours. */
const MARKS = [[0, 0, 0], [12, 12, 12], [90, 140, 250], [245, 150, 90], [24, 24, 24], [250, 250, 250], [230, 120, 60]];
async function png(px, w, marks = MARKS) {
  const h = px.length / w, raw = new Uint8Array((w + 1) * h), table = png.table ??= Uint32Array.from({ length: 256 }, (_, n) => { for (let k = 0; k < 8; k++) n = n & 1 ? 0xEDB88320 ^ n >>> 1 : n >>> 1; return n >>> 0; });
  for (let y = 0; y < h; y++) raw.set(px.subarray(y * w, (y + 1) * w), y * (w + 1) + 1);
  const data = new Uint8Array(await new Response(new Blob([raw]).stream().pipeThrough(new CompressionStream('deflate'))).arrayBuffer());
  const chunk = (type, body) => {
    const c = new Uint8Array(12 + body.length), v = new DataView(c.buffer);
    v.setUint32(0, body.length); [...type].forEach((x, i) => { c[4 + i] = x.charCodeAt(0); }); c.set(body, 8);
    let crc = 0xFFFFFFFF;
    for (let i = 4; i < 8 + body.length; i++) crc = table[(crc ^ c[i]) & 255] ^ crc >>> 8;
    v.setUint32(8 + body.length, ~crc >>> 0);
    return c;
  };
  const head = new Uint8Array(13), v = new DataView(head.buffer);
  v.setUint32(0, w); v.setUint32(4, h); head.set([8, 3, 0, 0, 0], 8);
  return new Blob([Uint8Array.of(137, 80, 78, 71, 13, 10, 26, 10), chunk('IHDR', head), chunk('PLTE', Uint8Array.from([...marks, ...NES].flat())), chunk('tRNS', Uint8Array.of(0)), chunk('IDAT', data), chunk('IEND', new Uint8Array(0))]);
}
if (typeof module !== 'undefined') module.exports = { Art, NES, png, colourOf };
