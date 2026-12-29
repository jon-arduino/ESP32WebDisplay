'use strict';
// Unit tests for the DOM-free core: parser, colour conversion, presentation, control opcodes.
const assert = require('assert');
const { core, OP, makeFrame, FrameParser, Renderer, f16, f8, concat, rng, genFrames, runJS, randomFont, fontFrames, queryFrame } = require('./lib');

let pass = 0, fail = 0;
function test(name, fn) {
  try { fn(); pass++; console.log('  ok   ' + name); }
  catch (e) { fail++; console.log('  FAIL ' + name + '\n       ' + (e && e.stack || e).toString().split('\n').slice(0, 4).join('\n       ')); }
}
const collect = () => { const got = []; return { got, parser: new FrameParser((c, p) => got.push([c, Array.from(p)])) }; };

console.log('Readback');
const { BC, crc32, CAPS } = core;
const rect = (id, x, y, w, h) => [id, x & 255, (x >> 8) & 255, y & 255, (y >> 8) & 255, w & 255, w >> 8, h & 255, h >> 8];
const ask = (r, cmd, p) => { const got = []; r.hd = { reply: (f) => got.push(f) }; r.exec(cmd, Uint8Array.from(p)); return got; };
test('the page says it can be read', () => assert.ok(CAPS & 0x100));
test('pixels follow rotation and inversion, and match what is shown', () => {
  for (let rot = 0; rot < 4; rot++) for (const inv of [0, 1]) {
    const r = new Renderer({});
    r.begin(30, 20);
    r.exec(OP.SET_ROTATION, Uint8Array.of(rot));
    r.exec(OP.INVERT, Uint8Array.of(inv));
    r.exec(OP.PIXEL, f16(OP.PIXEL, 3, 2, 0xF800).subarray(4));
    const w = r.w, px = r.readRect(0, 0, r.w, r.h);
    assert.strictEqual(px[2 * w + 3], inv ? 0x07FF : 0xF800);
    assert.strictEqual(px[0], inv ? 0xFFFF : 0);
    r.snapshot();
    const out = new Uint32Array(r.w * r.h), lut = core.makeLut();
    r.presentSnapshot(out);
    for (let i = 0; i < out.length; i++) assert.strictEqual(out[i], lut[px[i]]);
  }
});
test('READ_PIXELS answers in pieces of 240, in order; off the screen reads 0', () => {
  const r = new Renderer({});
  r.begin(30, 20);
  r.exec(OP.FILL_SCREEN, Uint8Array.of(0x34, 0x12));
  const got = ask(r, OP.READ_PIXELS, rect(7, -1, 0, 32, 20));
  let at = 0;
  for (const f of got) {
    assert.deepStrictEqual([f[0], f[3], f[4], f[5]], [0xA5, BC.PIXEL_DATA, 7, 0]);
    assert.strictEqual(f[1] | (f[2] << 8), f.length - 3);
    assert.strictEqual(f[6] | (f[7] << 8), at);
    at += (f.length - 10) / 2;
  }
  assert.strictEqual(at, 640);
  assert.deepStrictEqual(Array.from(got[0].subarray(10, 14)), [0, 0, 0x34, 0x12]);
});
test('READ_CHECKSUM is the CRC-32 of the pixel bytes', () => {
  const r = new Renderer({});
  r.begin(8, 8);
  r.exec(OP.FILL_SCREEN, Uint8Array.of(0x34, 0x12));
  const f = ask(r, OP.READ_CHECKSUM, rect(9, 0, 0, 2, 1))[0];
  assert.deepStrictEqual([f[3], f[4], f[5]], [BC.PIXEL_CHECKSUM, 9, 0]);
  assert.strictEqual(new DataView(f.buffer, f.byteOffset + 6, 4).getUint32(0, true), crc32(Uint8Array.of(0x34, 0x12, 0x34, 0x12)));
});
test('no screen yet, or a bad rectangle: one frame with the reason', () => {
  const r = new Renderer({});
  assert.strictEqual(ask(r, OP.READ_PIXELS, rect(1, 0, 0, 4, 4))[0][5], 1);
  r.begin(8, 8);
  const bad = ask(r, OP.READ_PIXELS, rect(2, 0, 0, 0, 4));
  assert.deepStrictEqual([bad.length, bad[0][5], bad[0].length], [1, 2, 10]);
});

console.log('FrameParser');
test('parses a frame delivered one byte at a time', () => {
  const { got, parser } = collect();
  const bytes = concat([f16(OP.PIXEL, 1, 2, 3), makeFrame(OP.FLUSH), f8(OP.TEXT_SIZE, 2)]);
  for (const b of bytes) parser.feed(Uint8Array.of(b));
  assert.deepStrictEqual(got.map(g => g[0]), [OP.PIXEL, OP.FLUSH, OP.TEXT_SIZE]);
  assert.deepStrictEqual(got[0][1], [1, 0, 2, 0, 3, 0]);
});
test('frames may straddle arbitrary message boundaries (random chunking, 200 streams)', () => {
  for (let seed = 1; seed <= 200; seed++) {
    const frames = genFrames(seed);
    const whole = collect();
    whole.parser.feed(concat(frames));
    const split = collect();
    const all = concat(frames), r = rng(seed);
    for (let o = 0; o < all.length;) { const n = 1 + Math.floor(r() * 50); split.parser.feed(all.subarray(o, o + n)); o += n; }
    assert.strictEqual(split.got.length, frames.length);
    assert.deepStrictEqual(split.got, whole.got);
  }
});
test('resynchronises after garbage, zero length and oversized length', () => {
  const { got, parser } = collect();
  parser.feed(concat([
    Uint8Array.of(0x00, 0x13, 0x37),                 // junk
    Uint8Array.of(0xA5, 0x00, 0x00),                 // len 0 is invalid
    Uint8Array.of(0xA5, 0xFF, 0xFF),                 // len 65535 > limit
    f16(OP.PIXEL, 5, 6, 7)
  ]));
  assert.strictEqual(got.length, 1);
  assert.strictEqual(got[0][0], OP.PIXEL);
  assert.ok(parser.stats.syncErrors > 0 && parser.stats.invalid > 0);
});
test('grows its buffer for a large frame and keeps working', () => {
  const { got, parser } = collect();
  const big = new Uint8Array(12000).fill(0x5A);
  parser.feed(makeFrame(OP.BITMAP, big));
  parser.feed(f8(OP.TEXT_SIZE, 3));
  assert.strictEqual(got.length, 2);
  assert.strictEqual(got[0][1].length, 12000);
});

console.log('Colour conversion');
test('RGB565 -> RGBA matches the iPhone app formula for all 65536 values', () => {
  const lut = core.makeLut();
  const le = new Uint8Array(new Uint32Array([1]).buffer)[0] === 1;
  assert.ok(le, 'test assumes a little-endian host');
  for (let v = 0; v < 65536; v++) {
    const r = Math.trunc(((v >> 11) & 0x1F) * 255 / 31), g = Math.trunc(((v >> 5) & 0x3F) * 255 / 63), b = Math.trunc((v & 0x1F) * 255 / 31);
    const want = (255 << 24 | b << 16 | g << 8 | r) >>> 0;
    if (lut[v] !== want) assert.fail(`0x${v.toString(16)}: got ${lut[v].toString(16)} want ${want.toString(16)}`);
  }
  assert.strictEqual(lut[0xFFFF], 0xFFFFFFFF);
  assert.strictEqual(lut[0x0000], 0xFF000000);
  assert.strictEqual(lut[0xF800] & 0xFFFFFF, 0x0000FF);          // red -> r=255 (ABGR)
});

console.log('Presentation');
function present(rend) {
  rend.snapshot();
  const s = rend.snapSize(), out = new Uint32Array(s.w * s.h);
  rend.presentSnapshot(out);
  return { out, w: s.w, h: s.h };
}
test('every rotation presents the logical view upright (each logical pixel lands at (x,y))', () => {
  const lut = core.makeLut();
  for (let rot = 0; rot < 4; rot++) {
    const r = new Renderer();
    r.exec(OP.BEGIN, Uint8Array.from([5, 0, 3, 0]));                 // 5x3 physical
    r.exec(OP.SET_ROTATION, Uint8Array.of(rot));
    const lw = r.lw, lh = r.lh;
    assert.deepStrictEqual([lw, lh], rot & 1 ? [3, 5] : [5, 3]);
    for (let y = 0; y < lh; y++) for (let x = 0; x < lw; x++) r.px(x, y, 1 + y * lw + x);   // unique colour per logical pixel
    const { out, w, h } = present(r);
    assert.deepStrictEqual([w, h], [lw, lh]);
    for (let y = 0; y < lh; y++) for (let x = 0; x < lw; x++)
      assert.strictEqual(out[y * lw + x], lut[1 + y * lw + x], `rot ${rot} (${x},${y})`);
  }
});
test('invert flips the presented colours (XOR 0xFFFF) without altering the framebuffer', () => {
  const lut = core.makeLut();
  const r = new Renderer();
  r.exec(OP.BEGIN, Uint8Array.from([4, 0, 4, 0]));
  r.exec(OP.FILL_SCREEN, Uint8Array.from([0x34, 0x12]));
  r.exec(OP.INVERT, Uint8Array.of(1));
  const a = present(r);
  assert.strictEqual(a.out[0], lut[0x1234 ^ 0xFFFF]);
  assert.strictEqual(r.fb[0], 0x1234);
  r.exec(OP.INVERT, Uint8Array.of(0));
  assert.strictEqual(present(r).out[0], lut[0x1234]);
});
test('a FLUSH freezes the frame: later drawing does not leak into the snapshot', () => {
  const lut = core.makeLut();
  const r = new Renderer();
  r.exec(OP.BEGIN, Uint8Array.from([4, 0, 4, 0]));
  r.exec(OP.FILL_SCREEN, Uint8Array.from([0xE0, 0x07]));           // green
  r.exec(OP.FLUSH, new Uint8Array(0));
  r.exec(OP.FILL_SCREEN, Uint8Array.from([0x1F, 0x00]));           // blue, not flushed yet
  const out = new Uint32Array(16);
  r.presentSnapshot(out);
  assert.strictEqual(out[0], lut[0x07E0]);
  assert.ok(r.dirty, 'unflushed drawing should leave the renderer dirty (idle auto-present)');
});

console.log('Control opcodes');
function withEvents() {
  const ev = [];
  // record events; _emit() always passes two args, so drop trailing undefineds
  const r = new Renderer(new Proxy({}, { get: (_, name) => (...a) => { while (a.length && a[a.length - 1] === undefined) a.pop(); ev.push([name, ...a]); } }));
  return { r, ev };
}
test('BEGIN is a full reset (state, rotation, cursor, text attributes)', () => {
  const { r } = withEvents();
  r.exec(OP.BEGIN, Uint8Array.from([20, 0, 10, 0]));
  r.exec(OP.SET_ROTATION, Uint8Array.of(1));
  r.exec(OP.TEXT_SIZE, Uint8Array.of(3));
  r.exec(OP.TEXT_WRAP, Uint8Array.of(0));
  r.exec(OP.CP437, Uint8Array.of(1));
  r.exec(OP.TEXT_COLOR_BG, Uint8Array.from([1, 0, 2, 0]));
  r.exec(OP.CURSOR, Uint8Array.from([7, 0, 9, 0]));
  r.exec(OP.FILL_SCREEN, Uint8Array.from([9, 0]));
  r.exec(OP.BEGIN, Uint8Array.from([20, 0, 10, 0]));
  assert.deepStrictEqual([r.rot, r.tsx, r.tsy, r.wrap, r.cp437, r.fg, r.bg, r.cx, r.cy], [0, 1, 1, true, false, 0xFFFF, 0xFFFF, 0, 0]);
  assert.ok(r.fb.every(v => v === 0), 'surface is cleared to black');
  assert.deepStrictEqual([r.lw, r.lh], [20, 10]);
});
test('setTextColor(c) sets both foreground and background (Adafruit semantics)', () => {
  const { r } = withEvents();
  r.exec(OP.BEGIN, Uint8Array.from([8, 0, 8, 0]));
  r.exec(OP.TEXT_COLOR_BG, Uint8Array.from([1, 0, 2, 0]));
  r.exec(OP.TEXT_COLOR, Uint8Array.from([0x34, 0x12]));
  assert.deepStrictEqual([r.fg, r.bg], [0x1234, 0x1234]);
});
test('text size 0 behaves as 1', () => {
  const { r } = withEvents();
  r.exec(OP.TEXT_SIZE, Uint8Array.of(0));
  assert.deepStrictEqual([r.tsx, r.tsy], [1, 1]);
});
test('title, buttons, touch control, ping and close are delivered as events', () => {
  const { r, ev } = withEvents();
  r.exec(OP.TITLE, new TextEncoder().encode('Héllo'));
  r.exec(OP.ADD_BUTTON, Uint8Array.from([0xF2, 3, 0x4F, 0x4B, 0x21]));
  r.exec(OP.CLEAR_BUTTONS, new Uint8Array(0));
  r.exec(OP.TOUCH_BEGIN, Uint8Array.from([0, 0x64, 0x00]));
  r.exec(OP.TOUCH_BEGIN, new Uint8Array(0));                       // payload omitted -> defaults
  r.exec(OP.TOUCH_DELAY, Uint8Array.from([0x2C, 0x01]));
  r.exec(OP.TOUCH_END, new Uint8Array(0));
  r.exec(OP.PING, new Uint8Array(0));
  const names = ev.map(e => e[0]);
  assert.deepStrictEqual(names, ['title', 'addButton', 'clearButtons', 'touchBegin', 'touchBegin', 'touchDelay', 'touchEnd', 'ping']);
  assert.strictEqual(ev[0][1], 'Héllo');
  assert.deepStrictEqual(ev[1].slice(1), [0xF2, 'OK!']);
  assert.deepStrictEqual(ev[3].slice(1), [0, 100]);
  assert.deepStrictEqual(ev[4].slice(1), [0, 50]);
  assert.deepStrictEqual(ev[5].slice(1), [300]);
});
test('short payloads and unknown opcodes are counted, never thrown', () => {
  const { r } = withEvents();
  r.exec(OP.BEGIN, Uint8Array.from([8, 0, 8, 0]));
  for (const op of [OP.PIXEL, OP.LINE, OP.FILL_RECT, OP.CIRCLE, OP.FILL_TRI, OP.BITMAP, OP.CURSOR, OP.ADD_BUTTON]) r.exec(op, Uint8Array.of(1));
  r.exec(0x7E, new Uint8Array(0));
  assert.strictEqual(r.stats.bad, 8);
  assert.strictEqual(r.stats.unknown, 1);
});
test('BEGIN with absurd dimensions is rejected and the old surface is kept', () => {
  const { r } = withEvents();
  r.exec(OP.BEGIN, Uint8Array.from([8, 0, 8, 0]));
  r.exec(OP.BEGIN, Uint8Array.from([0xFF, 0xFF, 0xFF, 0xFF]));
  r.exec(OP.BEGIN, Uint8Array.from([0, 0, 5, 0]));
  assert.deepStrictEqual([r.W, r.H], [8, 8]);
  assert.strictEqual(r.stats.bad, 2);
});
test('CLOSE_DISPLAY clears the screen and notifies', () => {
  const { r, ev } = withEvents();
  r.exec(OP.BEGIN, Uint8Array.from([4, 0, 4, 0]));
  r.exec(OP.FILL_SCREEN, Uint8Array.from([0xFF, 0xFF]));
  r.exec(OP.CLOSE, new Uint8Array(0));
  assert.ok(r.fb.every(v => v === 0));
  assert.ok(ev.some(e => e[0] === 'close'));
});

console.log('Fonts sent by the ESP');
const seeded = (seed) => { const r = rng(seed); return (lo, hi) => lo + Math.floor(r() * (hi - lo + 1)); };
const feed = (r, frames) => { const p = new FrameParser((c, d) => r.exec(c, d)); p.feed(concat(frames)); };
const withFonts = (store) => { const have = []; const r = new Renderer({ fontHave: (id, bits) => have.push([id, bits]) }, store); feed(r, [f16(OP.BEGIN, 64, 64)]); return { r, have }; };
const fontA = randomFont(seeded(1)), fontB = randomFont(seeded(2));
test('crc32 is the zlib CRC-32', () => assert.strictEqual(core.crc32(Buffer.from('123456789')), 0xCBF43926));
test('a font is used only when every byte has arrived and the fingerprint matches', () => {
  const { r } = withFonts(), frames = fontFrames(fontA, 3, 300);
  feed(r, frames.slice(0, -1));
  assert.strictEqual(r.slots[3], null);
  feed(r, frames.slice(-1));
  assert.ok(r.slots[3]);
  const bad = { bytes: fontB.bytes, fp: fontB.fp ^ 1 };
  feed(r, fontFrames(bad, 3));
  assert.strictEqual(r.slots[3], null);
  assert.strictEqual(r.stats.bad, 1);
});
test('a missing chunk drops the transfer; sending the font again works', () => {
  const { r } = withFonts(), frames = fontFrames(fontB, 1, 100);
  feed(r, [...frames.slice(0, 2), ...frames.slice(3)]);
  assert.strictEqual(r.slots[1], null);
  feed(r, frames);
  assert.ok(r.slots[1]);
});
test('FONT_QUERY answers which fonts are kept, fills their slots and empties the others', () => {
  const { r, have } = withFonts();
  feed(r, [queryFrame(7, [[1, fontA.fp], [2, fontB.fp]])]);
  feed(r, [...fontFrames(fontB, 5), queryFrame(8, [[1, fontA.fp], [2, fontB.fp]]), queryFrame(9, [[2, fontA.fp]])]);
  assert.deepStrictEqual(have, [[7, 0], [8, 2], [9, 0]]);
  assert.strictEqual(r.slots[1], null);
  assert.strictEqual(r.slots[2], null);
  assert.ok(r.slots[5]);
});
test('a kept font that is damaged is not used', () => {
  const b = fontA.bytes.slice(); b[20] ^= 1;
  const { r, have } = withFonts(new Map([[fontA.fp, b]]));
  feed(r, [queryFrame(1, [[1, fontA.fp]])]);
  assert.deepStrictEqual(have, [[1, 0]]);
});
test('setFont moves the baseline by 6 like Adafruit_GFX, except with the restore bit', () => {
  const { r } = withFonts();
  feed(r, [...fontFrames(fontA, 1), f16(OP.CURSOR, 0, 20), f16(OP.FONT, 1)]);
  assert.strictEqual(r.cy, 26);
  feed(r, [f16(OP.FONT, 1)]); assert.strictEqual(r.cy, 26);
  feed(r, [f16(OP.FONT, 0)]); assert.strictEqual(r.cy, 20);
  feed(r, [f16(OP.FONT, 0x8001)]); assert.strictEqual(r.cy, 20);
});
test('a selected font that never arrived falls back to the classic font', () => {
  const { r } = withFonts();
  feed(r, [f16(OP.FONT, 4), f16(OP.CURSOR, 0, 0), f8(OP.WRITE_CHAR, 65)]);
  assert.strictEqual(r.cx, 6);
});
test('bad slots and sizes are counted, never thrown', () => {
  const { r } = withFonts();
  feed(r, [f16(OP.FONT, 9), ...fontFrames(fontA, 9).slice(0, 1), ...fontFrames(fontA, 0).slice(0, 1), makeFrame(OP.FONT_QUERY, [1, 5]),
    makeFrame(OP.FONT_DEFINE, [1, 0, 0, 0, 0, 32, 0, 126, 0, 10, 95, 0, 255, 255, 255, 255])]);
  assert.strictEqual(r.stats.bad, 5);
});

console.log(`\n${pass} passed, ${fail} failed`);
process.exit(fail ? 1 : 0);
