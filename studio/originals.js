/* originals.js - the game's own stories, read from the player's cartridge.
 *
 * The game tells its stories with scripts in bank 4: who is there (a cast), then one command after another (motions,
 * waits, words, places, sounds). `play(id, game)` runs a script frame by frame as the game's scene routine does
 * (04:809E, 04:81B1, 04:84D1, 04:8439, the words 04:9814 / 04:9966) and returns what is on the screen in each frame.
 * Nothing here draws or plays: the story page turns the frames into an ordinary story (moments and steps), and
 * tests/story_library_check.py compares them with what the engine records of the game itself (KUNZ_STORY_RECORD).
 */
'use strict';

const STORY_IDS = 0x2C;                                                        /* 00-2B: the cast table at 04:86B0 has 44 */
const STORY_KIND = { 1: 4, 2: 4 };                                            /* the drawing kind ($B3) each starter sets */

class OriginalStories {
  constructor(art) { this.art = art; }
  rd(a) { return a < 0xA000 ? this.art.at(4, a) : this.art.at(5, a); }        /* banks 4 and 5 at $8000 and $A000 */
  word(a) { return this.rd(a) | this.rd(a + 1) << 8; }

  /* Which table group the motions use: $0446 >> 6, as the game's starters set $0446 (0F:E6B0 ... EF56). */
  static group(id) {
    if (id === 1 || id === 2 || (id >= 0x11 && id <= 0x1C)) return 0;
    if (id >= 3 && id <= 0x0E) return 1;
    if (id === 0x1D || id === 0x1E) return 2;
    return 3;
  }

  cast(id, game = {}) {
    const out = [], list = p => { for (; this.rd(p) && out.length < 16; p += 4) out.push({ seq: this.rd(p) & 0x7F, x: this.rd(p + 1) | this.rd(p + 2) << 8, y: this.rd(p + 3) }); };
    list(this.word(0x86B0 + 2 * id));
    if (id >= 3 && id <= 0x0E)                                                  /* half time (04:8030 -> 8121): two more, as the score stands */
      list(this.word(0x8B0D + 2 * this.rd(0x8AFD + id) + ((game.theirs ?? 0) < (game.mine ?? 0) ? 2 : 0)));
    return out;
  }

  /* The words of message n as the game's text routine reads them: runs of letters (byte codes, 7A-AB with a mark above),
     new lines, clearing, pauses of so many frames, and the end. */
  message(n) {
    const p = this.word(0x9A76 + 2 * n), out = [];
    for (let i = 0; i < 400;) {
      const c = this.rd(p + i++);
      if (c === 0) { const k = this.rd(p + i++); const s = []; for (let j = 0; j < k; j++) s.push(this.rd(p + i++)); out.push({ letters: s }); }
      else if (c === 1) out.push({ line: true });
      else if (c === 2) out.push({ clear: true });
      else if (c === 3) out.push({ pause: this.rd(p + i++) });
      else if (c === 4) out.push({ home: true });
      else if (c === 5) { out.push({ end: true }); break; }
      else if (c === 6) { const hi = this.rd(p + i++), lo = this.rd(p + i++), k = this.rd(p + i++); out.push({ at: hi << 8 | lo, count: k }); }
      else if (c === 7) out.push({ clearTop: true });
      else { out.push({ unknown: c }); break; }
    }
    return out;
  }

  /* Where and how the game tells story `id`, as its starters set it (0F:E8EA, E990, E6B0, EC3F, EA00, EEBD, EF56): the room
     ($80 + n, 0E:CB06), the drawing kind of its people ($B3), its music, the sprite banks of the room (0F:EDB3) and their palette:
     the room's own (byte 4 of its record), which 0F:EDA1 puts over the one of 0F:EDB3. */
  setting(id, game = {}) {
    const f = a => this.art.at(15, a), opp = game.opponent ?? 0, round = game.round ?? 0;
    let room, kind, music = '';
    if (id === 1) [room, kind, music] = [0x85, 4, 0x01];
    else if (id === 2) [room, kind] = [0x86, 4];
    else if (id >= 0x11 && id <= 0x1C) [room, kind, music] = [f(0xE731 + id - 0x10), 7, f(0xE73E + id - 0x10)];
    else if (id >= 0x03 && id <= 0x0E) [room, kind, music] = [f(0xEC32 + id - 3), 5, id - 3 === 0x0B ? 0x1E : 0x17];
    else if (id === 0x1D || id === 0x1E) [room, kind, music] = [id === 0x1D ? 0x8C : 0x8B, 6, 0x19];
    else if (id === 0x0F || id === 0x10) [room, kind, music] = [0x8A, 8, 0x1A];
    else [room, kind, music] = [0xA7, 8, id === 0x1F ? 0x52 : 0];         /* the ending (0F:EF56): song 52 from 1F, on through 2B */
    const r = 0xEDB3 + 5 * (room & 0x7F);
    /* VS intros ($EE = 3, IRQ 0F:E399): the title above with banks 36/38, the room's picture with its own (F1B3), the rival's name
       from row 22 with 18/1A (F17C) */
    const vs = id >= 0x11 && id <= 0x1C, half = id >= 0x03 && id <= 0x0E, ahead = (game.mine ?? 0) > (game.theirs ?? 0);
    let split = vs ? [[0, 0x36, 0x38], [7], [22, 0x18, 0x1A]] : undefined, changes = [];
    /* the opening and the final's end ($EE = 4, 0F:E900, EA5E; IRQ 0F:E3B4): the whole room with its own banks, the words'
       banks 0/2 from row 24 (F146); all its rows, as the game shows them (the club room's name is on rows 3-4) */
    if (id === 1 || id === 0x1D || id === 0x1E || id >= 0x0F && id <= 0x10 || id >= 0x1F) split = [[0], [24, 0, 2]];   /* the ending too: 0F:EF23 */
    /* the club room ($EE = 7, 0F:E9B2; IRQ 0F:E3D8): the words' banks on top (its name on rows 3-4), the room's own from line
       2E (0F:E311[$EE]), the words' again 128 lines lower (F146) */
    if (id === 2) split = [[0, 0, 2], [6], [22, 0, 2]];
    if (half) {
      /* half time (0F:EC3F): our changing room on the left, a block of tiles as we lead or not (0F:FC1B, 06:8841, table 06:88A8),
         its colours (0F:F2ED 1, list 0F:F3DE); not leading, its tiles from bank 4C (0F:EC86) */
      const b = a => this.art.at(a < 0xA000 ? 6 : 7, a), q = b(0x88A8 + 2 * !ahead) | b(0x88A9 + 2 * !ahead) << 8, at = b(q) << 8 | b(q + 1);
      for (let y = 0; y < b(q + 3); y++) changes.push({ at: at + 32 * y, tiles: Array.from({ length: b(q + 2) }, (_, i) => b(q + 4 + y * b(q + 2) + i)) });
      for (let p = f(0xF338) | f(0xF339) << 8; (f(p) & 0xF0) === 0x20; p += 3 + f(p + 2))
        changes.push({ at: f(p) << 8 | f(p + 1), tiles: Array.from({ length: f(p + 2) }, (_, i) => f(p + 3 + i)) });
      split = [[0, 0, 2], [4, ahead ? undefined : 0x4C], [23, 0, 2]];
    }
    /* and the colours come up in the game's steps, whole `fade` frames after its script's first (measured: the same
       steps at the script's frames 3, 5, 7 for 01, 1E and every VS intro; 1D has 1E's starter, 0EA00) */
    const fade = vs || id === 1 || id === 0x1D || id === 0x1E || id === 0x1F ? 8 : 0;      /* 1F: set up again (0F:EF56 -> EEDF, $06D8 = 0 at EF08) */
    /* the colour of its words: colour 3 of the letters' tiles, in the sub-palette of row 25 (04:9966 writes there) */
    const rec = 0xCB06 + 8 * (room & 0x7F);
    this.art.room(room & 0x7F, 0, 0, ...changes);
    const sub = this.art.names[0x3C0 + 6 * 8] >> 2 & 3, inkOf = p => this.art.at(14, (this.art.at(14, 0xD3CF + 2 * p) | this.art.at(14, 0xD3D0 + 2 * p) << 8) + 4 * sub + 3) & 63;
    return { room, kind, music, banks: [f(r), f(r + 1), f(r + 2), f(r + 3)], palette: this.art.at(14, rec + 4), split, changes, fade, ink: inkOf(this.art.at(14, rec + 4)), inkOf,
      opponent: opp, round };
  }

  /* How many pictures the drawing kind has: its list (08:8020 + 2 kind) runs up to the first piece list after it. */
  pictures(kind) {
    const rd = a => this.art.prg[0x10000 + a - 0x8000], w = a => rd(a) | rd(a + 1) << 8, list = w(0x8020 + 2 * kind);
    let n = 0, end = 0x10000;
    while (list + 2 * n < end && n < 256) { const p = w(list + 2 * n); if (p >= list && p < end) end = p; n++; }
    return n;
  }

  /* The tiles the script puts on the background: a place's change list (0F:F451), or a face (05:A800) of the player
     picks[k] chooses. Each change: { at: PPU address, down: tiles below each other, tiles }. */
  changes(e, picks = [0, 1, 2, 3, 4, 5]) {
    const out = [];
    if (e.place !== undefined) {
      const f = a => this.art.at(15, a);
      for (let a = f(0xF451 + 2 * e.place) | f(0xF452 + 2 * e.place) << 8, guard = 0; f(a) && guard < 64; a += 4 + f(a + 3), guard++)
        out.push({ at: f(a) << 8 | f(a + 1), down: !!f(a + 2), tiles: Array.from({ length: f(a + 3) }, (_, i) => f(a + 4 + i)) });
      return out;
    }
    const v = a => this.art.at(5, a), w = a => v(a) | v(a + 1) << 8, rec = w(0xA8C5 + 2 * e.face), type = v(rec), table = w(0xA988 + 2 * type), down = v(rec + 1), count = v(rec + 2);
    for (let y = 3, guard = 0; v(rec + y) && guard < 32; guard++) {
      const at = v(rec + y) << 8 | v(rec + y + 1), tile = v(table + picks[v(rec + y + 2)] ?? 0);
      y += 3;
      out.push({ at, down: !!down, tiles: count >= 2 ? [tile, (tile + 1) & 0xFF] : [tile] });
      if (count >= 2 && type === 3) {
        out.push({ at: v(rec + y) << 8 | v(rec + y + 1), down: false, tiles: [v(rec + y + 2)] }, { at: v(rec + y + 3) << 8 | v(rec + y + 4), down: false, tiles: [0xC4, 0xC5] });
        break;
      }
    }
    return out;
  }

  /* A letter of the game's words (04:9966) as a character: kana 01-2E, small ones 2F-37, katakana 40 further, signs,
     ASCII at code + $A0 (small letters + $80), and 7A-AB a kana with its mark above (04:99AD, bases at 04:99F2). */
  static glyph(b, base = n => 0) {
    const hira = 'あいうえおかきくけこさしすせそたちつてとなにぬねのはひふへほまみむめもやゆよらりるれろわをん', small = 'ぁぃぅぇぉゃゅょっ';
    const sign = { 0: ' ', 0x78: '、', 0x3A: '。', 0x3B: '「', 0x3C: '」', 0x3F: '．', 0x40: '！', 0xDF: '？', 0x79: 'ー', 0xFF: '♥' };
    const kana = t => {
      const kata = t > 0x40 && t < 0x78, k = kata ? t - 0x40 : t, c = k >= 1 && k <= 0x2E ? hira[k - 1] : k >= 0x2F && k <= 0x37 ? small[k - 0x2F] : null;
      return c && (kata ? String.fromCharCode(c.charCodeAt(0) + 0x60) : c);
    };
    if (b >= 0x7A && b < 0xAC) {
      const s = b - 0x7A, k = b >= 0x93 ? s - 0x19 : s, t = base(k) + (s >= 0x19 ? 0x40 : 0), c = kana(t);
      return c ? (c + (k < 0x14 ? '\u3099' : '\u309A')).normalize('NFC') : '?';
    }
    if (sign[b] !== undefined) return sign[b];
    if (b >= 0xC1 && b <= 0xFA) return String.fromCharCode(b - 0xA0);
    return kana(b) ?? String.fromCharCode(0xF000 + b);                         /* the game's own tile (U+F000 + tile) */
  }

  /* Story `id` as the stories page and the engine tell any story: one moment as long as the game's, the room and each change
     of it a picture from one frame to another, each person a picture (of `pictures(kind)`, side by side) that does one thing
     after another as the game moves him (`by`: n frames into a thing, n * num / den dots, whole), the words from the frames
     the game writes them, a letter every 3 frames, and the sounds at their frames. Positions are NES pixels: a picture's
     top left corner is x - 32, 201 - y (the drawing's point is 28, 36 in its 64 x 64). */
  tell(id, game = {}) {
    const rate = id >= 3 && id <= 0x0E ? 2 : 1;                                  /* half time runs its script every other frame (0F:FD31) */
    const run = this.play(id, { ...game, hold: game.length ? Math.ceil(game.length / rate) : game.hold }, game.length ? Math.ceil(game.length / rate) : undefined);
    const F = run.frames, { inkOf, ...set } = this.setting(id, game), base = k => this.rd(0x99F2 + k);
    if (id > 0x1F && id <= 0x2B) {                                              /* the ending goes on on the screen the story before left (0F:EF73) */
      const before = this.tell(id - 1, game), last = [...before.changes ?? [], ...before.places.at(-1).changes];
      set.changes = last;
      const room = last.filter(c => c.palette !== undefined).at(-1), people = before.looks.at(-1);
      if (room) set.ink = inkOf(room.palette);
      if (people) set.palette = people.palette;
    }
    const cast = this.cast(id, game), actors = cast.map((c, X) => ({ x: c.x - 32, y: 201 - c.y, steps: [] }));
    const speed = v => !v ? [0, 1] : v & 0x40 ? [(v & 0x80 ? -1 : 1) * (v & 0x3F), 1] : [v & 0x80 ? -1 : 1, (v & 0x7F) + 1];
    const go = (v, n, p) => { const [k, d] = speed(v); return Math.trunc((p + n) * k / d) - Math.trunc(p * k / d); };      /* dots after n frames, p gone before */
    /* the people's colours change: command 0B (04:8319) gives them palette 1, 13 n (04:8396) palette n; a step ends there */
    const looks = [];
    F.forEach((fr, f) => fr.events.forEach(e => { if (e.command === 0x0B || e.command === 0x13) looks.push({ from: f, palette: e.command === 0x0B ? 1 : e.arg }); }));
    const cuts = new Set(looks.map(l => l.from));
    for (const [X, man] of actors.entries()) {
      let s = null, was = { x: cast[X].x << 16 >> 16, y: cast[X].y << 16 >> 16 };
      const begin = (x0, y0, vx, vy, phase, pic, right) => { s = { frames: 0, x0, y0, vx, vy, phase, poses: [pic], holds: [0], right }; man.steps.push(s); };
      for (const [f, fr] of F.entries()) {
        const a = { ...fr.actors[X], x: fr.actors[X].x << 16 >> 16, y: fr.actors[X].y << 16 >> 16 }, pic = a.pic & 0x7F,   /* the game's word: left of 0 is minus */
          right = !!(a.pic & 0x80), n = s ? s.frames + 1 : 0;
        if (a.off) { man.until = f * rate; break; }                             /* command 11: no longer moved nor drawn */
        if (!s || (a.fresh && (speed(a.vx)[1] > 1 || speed(a.vy)[1] > 1)) || a.moved || a.vx !== s.vx || a.vy !== s.vy || s.x0 + go(s.vx, n, s.phase) !== a.x || s.y0 + go(s.vy, n, s.phase) !== a.y) {
          const x0 = a.moved ? a.x - go(a.vx, 1, 0) : was.x, y0 = a.moved ? a.y - go(a.vy, 1, 0) : was.y;
          if (x0 + go(a.vx, 1, 0) === a.x && y0 + go(a.vy, 1, 0) === a.y) begin(x0, y0, a.vx, a.vy, 0, pic, right);
          else begin(a.x, a.y, 0, 0, 0, pic, right);                                     /* not by the rule: he is simply there */
        } else if (cuts.has(f) || s.right !== right || (s.poses.at(-1) !== pic && s.poses.length === 64))
          begin(s.x0 + go(s.vx, s.frames, s.phase), s.y0 + go(s.vy, s.frames, s.phase), s.vx, s.vy, s.phase + s.frames, pic, right);
        else if (s.poses.at(-1) !== pic || s.holds.at(-1) === Math.floor(255 / rate)) { s.poses.push(pic); s.holds.push(0); }   /* a hold is a byte */
        s.holds[s.holds.length - 1]++;
        s.frames++;
        was = { x: a.x, y: a.y };
      }
      man.steps = man.steps.map(s => {
        const [nx, dx] = speed(s.vx), [ny, dy] = speed(s.vy);
        return { frames: s.frames * rate, x: s.x0 - 32, y: 201 - s.y0, by: s.vx || s.vy ? [nx, dx, -ny, dy] : null, after: s.phase, per: rate,
          poses: s.poses, holds: s.holds.map(h => h * rate), right: s.right };
      });
    }
    const words = [], cues = [], places = [{ from: 0, changes: [] }];
    let now = null, last = -1;
    for (const [f, fr] of F.entries()) for (const e of fr.events) {
      if (e.sound !== undefined) cues.push({ frame: f * rate, sound: e.sound });
      if (e.place !== undefined || e.face !== undefined) places.push({ from: f * rate, changes: [...places.at(-1).changes, ...this.changes(e, fr.picks)], split: places.at(-1).split });
      /* message 4B sets $ED = 89 (04:9947): from the next frame $EE = 9 (0F:E272), the words' banks from line 98 (E311[9], F146) */
      if (e.msg === 0x4B) places.push({ from: (f + 1) * rate, changes: places.at(-1).changes, split: [[0], [19, 0, 2]] });
      /* command 0B: $052A = 1, the room's palette too (0F:EDA1 reads it) */
      if (e.command === 0x0B) places.push({ from: f * rate, changes: [...places.at(-1).changes, { palette: 1 }], split: places.at(-1).split });
      if (e.msg !== undefined || e.clear) now = null;
      /* the box (or the line above) is cleared from here: the page and the engine let it go through the game's queue */
      if (e.clear && words.length && words.at(-1).text && !words.at(-1).text.startsWith('{wipe')) words.push({ frame: f * rate, text: e.clear === 'top' ? '{wipe top}' : '' });
      if (e.line && now) now.text += '{/}';
      if (e.at) { if (!now) { now = { frame: f * rate, text: '' }; words.push(now); now.lead = true; } now.text += `{@${e.at[0]},${e.at[1]}}`; }
      if (e.put !== undefined) {
        if (!now) { now = { frame: f * rate, text: '' }; words.push(now); }
        else if (now.lead) { delete now.lead; now.frame = f * rate; }        /* its first letter, after {@C,R} */
        else if ((f - last) * rate !== 3) now.text += `{${(f - last) * rate - 3}}`;
        now.text += OriginalStories.glyph(e.put, base);
        last = f;
      }
    }
    return { id, ...set, rate, frames: game.length ?? F.length * rate, end: run.end ? 'script' : run.halt ? 'music' : 'limit', actors, words, cues,
      looks: looks.map(l => ({ from: l.from * rate, palette: l.palette })),
      inks: F.flatMap((fr, f) => fr.events.some(e => e.command === 0x0B) ? [{ from: f * rate, ink: inkOf(1) }] : []),   /* the room's palette 1: its words too */
      places: places.filter((p, i) => i + 1 === places.length || places[i + 1].from !== p.from), pictures: this.pictures(set.kind) };
  }

  /* Run story `id` frame by frame. game: { round, opponent, mine, theirs, de, dd } for the scripts that ask (commands 05-0E,
     11, 17). Returns { frames: [{ actors: [{ pic, x, y, seq }], ... events }], end } where an event is one of
     msg (a message begins), place, face, sound, xhi, music. Frames count from the first the script runs. */
  play(id, game = {}, limit = 20000) {
    const g = OriginalStories.group(id), rd = a => this.rd(a), word = a => this.word(a);
    const seqTable = word(0x8764 + 2 * g), animTable = word(0x876C + 2 * g), script = word(0x870A + 2 * id);
    const A = this.cast(id, game).map(c => ({ seq: c.seq, cur: 0, si: 0, anim: 0, ai: 0, timer: 0, mir: 0, vx: 0, vy: 0, cx: 0, cy: 0,
      x: c.x, y: c.y, pic: 0 }));
    let count = A.length;                                                       /* $0439: the people moved and drawn */
    const s = { i: 0, wait: 0, flags: 0, next: rd(0x8774 + id), end: false };
    const text = { say: 0, msg: 0, p: 0, idx: 0, delay: 0, count: 0, pause: 0, letters: 0 };
    const frames = [], picks = [...(game.picks ?? [0, 1, 2, 3, 4, 5])];
    let ev;
    const event = e => ev.push(e);
    const showMessage = n => {                                                  /* 04:9814 */
      Object.assign(text, { say: 0x80, msg: n, p: word(0x9A76 + 2 * n), idx: 0, delay: 0, letters: 0 });
      if (n === 0x4B || n === 0x1C) event({ sound: n === 0x4B ? 0x01 : 0x1C });   /* 04:9943: two messages ask for a tune */
      event({ msg: n });
      parse();
    };
    const parse = () => {                                                       /* 04:9841: the next code */
      for (let guard = 0; guard < 64; guard++) {
        const c = rd(text.p + text.idx++);
        if (c === 0) { text.count = rd(text.p + text.idx++); return; }
        if (c === 1) { event({ line: true }); continue; }
        if (c === 2 || c === 7) { event({ clear: c === 2 ? 'box' : 'top' }); continue; }   /* 04:98A3 the box, 9904 the line above */
        if (c === 3) { text.pause = rd(text.p + text.idx++); text.say |= 0x41; return; }
        if (c === 4) return;
        if (c === 5) { text.say = 0; return; }
        if (c === 6) { const a = (rd(text.p + text.idx) << 8 | rd(text.p + text.idx + 1)) - 0x2000; event({ at: [a & 31, a >> 5] }); text.idx += 2; text.count = rd(text.p + text.idx++); return; }   /* $06FB/$06FA (04:98EB) */
        text.say = 0; return;
      }
    };
    const printer = () => {                                                     /* 04:9966, once a frame */
      if (!(text.say & 0x80)) return;
      if (text.say & 0x40) { if (--text.pause & 0xFF) return; text.say &= 0xBF; parse(); return; }
      if (text.delay) { text.delay--; return; }
      event({ put: rd(text.p + text.idx) });
      text.delay = 2; text.idx++; text.letters++;
      if (!--text.count) parse();
    };
    const sign = v => v > 127 ? v - 256 : v;
    const seqNext = (X, a) => {                                                 /* 04:8439 */
      for (let guard = 0; guard < 8; guard++) {
        const b = rd(word(seqTable + 2 * a.cur) + a.si);
        a.mir = b & 0x80; a.anim = b & 0x7F;
        if (!a.anim) { a.cur = a.seq; a.si = 0; continue; }
        a.si++; a.timer = 0; a.ai = 0; a.cx = 0; a.cy = 0; a.fresh = true;
        const p = word(animTable + 2 * a.anim);
        a.vx = rd(p); a.vy = rd(p + 1); a.ai = 2;
        return true;
      }
      return false;
    };
    const animate = (X, a) => {                                                 /* 04:84D1 */
      if (!a.timer) {
        for (let guard = 0; guard < 32; guard++) {
          const p = word(animTable + 2 * a.anim), b = rd(p + a.ai);
          if (!b) { if (!seqNext(X, a)) break; continue; }
          if (b === 0xFE) { event({ sound: rd(p + a.ai + 1), actor: X }); a.ai += 2; continue; }
          if (b === 0xFD) { a.ai++; A[0].x = (A[0].x & 0xFF00) | ((A[0].x - 2) & 0xFF); A[0].y = (A[0].y & 0xFF00) | ((A[0].y - 2) & 0xFF); A[0].moved = true; continue; }
          a.timer = b; a.pic = rd(p + a.ai + 1) ^ a.mir; a.ai += 2;
          break;
        }
      }
      if (a.timer !== 0xFF) a.timer = (a.timer - 1) & 0xFF;
      const move = (v, key, c) => {
        if (!v) return;
        if (v & 0x40) a[key] = (a[key] + (v & 0x80 ? -(v & 0x3F) : v & 0x3F)) & 0xFFFF;
        else if ((v & 0x7F) !== a[c]) a[c]++;
        else { a[c] = 0; a[key] = (a[key] + (v & 0x80 ? -1 : 1)) & 0xFFFF; }
      };
      move(a.vx, 'x', 'cx'); move(a.vy, 'y', 'cy');
    };
    const command = (c, b) => {                                                 /* 04:823A */
      const gm = k => game[k] ?? 0;
      switch (c) {
        case 0x00: event({ place: b }); break;
        case 0x01: if (A[b]) { A[b].x &= 0xFF; A[b].moved = true; } break;
        case 0x02: if (A[b]) { A[b].x = (A[b].x + 0x100) & 0xFFFF; A[b].moved = true; } break;
        case 0x03: event({ face: b }); break;
        case 0x04: s.i -= 2; event({ halt: true }); break;
        case 0x05: if (A[b]) A[b].pic = (rd(0x8421 + gm('round')) - 0x13) & 0xFF; break;
        case 0x06: { const x = gm('mine'); s.next = x >= 0x11 ? 0x1F : rd(0x8407 + x); s.flags = 0x80; break; }
        case 0x07: if (!rd(0x8421 + gm('round'))) s.i += 0x22; break;
        case 0x08: { const v = rd(0x8421 + gm('round')); if (v) { s.next = v; s.flags = 0x80; } break; }
        case 0x09: s.next = rd(0x842D + gm('round')); s.flags = 0x80; break;
        case 0x0C: if (A[b & 15]) A[b & 15].pic = ((b >> 4) + 0x67) & 0xFF; break;
        case 0x0D: if (A[0]) A[0].pic = (gm('opponent') - 1) & 0xFF; break;
        case 0x0E: if (gm('mine') === gm('theirs')) showMessage(0x2B); break;
        case 0x0F: s.next = b; break;
        case 0x10: event({ sound: b }); break;
        case 0x11: if (gm('dd') & 0x40) { s.i += b; event({ place: 0x17 }); } else count = Math.max(0, count - 2); break;   /* 04:835B: $0439 - 2, or on */
        case 0x12: if (A[b & 1]) { A[b & 1].x = rd(0x841B + b); A[b & 1].y = 0x68; A[b & 1].moved = true; } break;
        case 0x14: event({ banks: [0x32, 0x33, 0x34, 0x0F] }); break;
        case 0x15: s.i += b; break;
        case 0x16: showMessage(b); break;
        case 0x17: showMessage((picks[b] + 0x33) & 0xFF); break;
        case 0x19: picks[6] = picks[0]; picks[7] = picks[1]; event({ command: c, arg: b }); break;   /* 04:83DB: $0457/$0458, read by 17 as 6 and 7 */
        case 0x1A: picks[0] = picks[b]; break;
        case 0x1B: picks[1] = picks[b]; break;
        default: event({ command: c, arg: b });
      }
    };
    const reader = () => {                                                      /* 04:81B1 */
      if ((s.flags & 0x40) && text.say && !(text.say & 1)) return;
      text.say &= 0xFE; s.flags = 0;
      for (let guard = 0; guard < 256; guard++) {
        const a = rd(script + s.i);
        if (!a) { s.end = true; return; }
        if (a & 0x80) { s.wait = (a << 1) & 0xFF; s.i++; return; }
        const b = rd(script + s.i + 1); s.i += 2;
        if (!(a & 0x40)) {
          const X = b & 0x3F;
          if (A[X]) A[X].seq = a;
          event({ motion: a, actor: X });
          if (b & 0xC0) { s.flags = b & 0xC0; return; }
          continue;
        }
        command(a & 0x1F, b);
        return;
      }
    };
    let halted = -1;
    for (let f = 0; f < limit && !s.end; f++) {
      ev = [];
      printer();                                                                /* the words first: 04:8009 runs before 04:8000 */
      if (!s.wait) reader(); else if (s.wait !== 0xFE) s.wait--;
      if (!s.end) {
        A.forEach((a, X) => { if (X < count) animate(X, a); });
        if (s.flags & 0x80) { s.flags &= 0x7F; showMessage(s.next); s.next = (s.next + 1) & 0xFF; }
      }
      frames.push({ i: s.i, wait: s.wait, say: text.say, msg: text.msg, letters: text.letters,
        actors: A.map((a, X) => ({ pic: a.pic, x: a.x, y: a.y, seq: a.seq, vx: a.vx, vy: a.vy, fresh: !!a.fresh, moved: !!a.moved, off: X >= count })), events: ev, picks: [...picks] });
      A.forEach(a => { a.fresh = a.moved = false; });
      if (ev.some(e => e.halt) || s.wait === 0xFE) { if (halted < 0) halted = f; } else if (!s.wait) halted = -1;
      if (halted >= 0 && f >= halted + (game.hold ?? 0)) break;                /* it waits for its music, or a button */
    }
    return { frames, end: s.end, halt: !s.end && halted >= 0 };
  }
}
if (typeof module !== 'undefined') module.exports = { OriginalStories, STORY_IDS, STORY_KIND };
