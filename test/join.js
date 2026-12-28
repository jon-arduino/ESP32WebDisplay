'use strict';
// A browser that joins halfway must end up like one that was there all along: the streams go
// through the real WebTransport (built by host/run.sh), then both are drawn by the page's renderer.
// Usage: node test/join.js <join_dump program> [numStreams=300]
const fs = require('fs');
const path = require('path');
const { spawnSync } = require('child_process');
const { OP, f16, concat, genFrames, runJS, rng } = require('./lib');

const prog = process.argv[2], N = parseInt(process.argv[3] || '300', 10);
const dir = fs.mkdtempSync(path.join(require('os').tmpdir(), 'join-'));
const inp = path.join(dir, 'in.bin'), outp = path.join(dir, 'out.bin');
const split = (bytes) => { const f = []; for (let at = 0; at < bytes.length;) { const n = 3 + (bytes[at + 1] | (bytes[at + 2] << 8)); f.push(bytes.subarray(at, at + n)); at += n; } return f; };
const STATE = ['W', 'H', 'rot', 'inv', 'cx', 'cy', 'fg', 'bg', 'tsx', 'wrap', 'cp437', 'fontId'];

let painted = 0, none = 0, failures = 0;
// Seeds past N: text carries on across clear screens without setCursor(), so the cursor the
// late joiner is given has to be the one the printing left behind.
function carried(seed) {
  const r = rng(seed * 13), out = [];
  let cursors = 0;
  for (const f of genFrames(seed)) {
    if (f[3] === OP.CURSOR && cursors++ > 0) continue;
    out.push(f);
    if (r() < 0.04) out.push(f16(OP.FILL_SCREEN, Math.floor(r() * 65536)));
  }
  return out;
}

for (let seed = 1; seed <= 2 * N && failures < 5; seed++) {
  const frames = seed <= N ? genFrames(seed) : carried(seed);
  const join = 1 + Math.floor(rng(seed * 11)() * (frames.length - 1));
  fs.writeFileSync(inp, concat(frames));
  const r = spawnSync(prog, [inp, outp, String(join)], { stdio: ['ignore', 'ignore', 'inherit'] });
  if (r.status === 2) { none++; continue; }
  if (r.status !== 0) throw new Error(`join_dump failed on seed ${seed}`);
  painted++;
  const a = runJS(frames, seed).rend, b = runJS(split(new Uint8Array(fs.readFileSync(outp))), seed).rend;
  const bad = STATE.filter((k) => a[k] !== b[k]).map((k) => `${k} ${a[k]} vs ${b[k]}`);
  let px = 0;
  if (a.fb.length === b.fb.length) for (let i = 0; i < a.fb.length; i++) px += a.fb[i] !== b.fb[i];
  if (px) bad.push(`${px} pixels`);
  if (bad.length) { failures++; console.log(`seed ${seed} join ${join}/${frames.length}: MISMATCH ${bad.join(', ')}`); }
}
fs.rmSync(dir, { recursive: true, force: true });
if (painted < N / 2) { failures++; console.log(`only ${painted} of ${2 * N} streams had a history`); }
console.log(failures ? 'FAILED: late joiner differs' : `OK: late joiner identical in ${painted} streams (${none} had no history that fits)`);
process.exit(failures ? 1 : 0);
