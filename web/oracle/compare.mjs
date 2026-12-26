// node compare.mjs ours.tga stock-folder prefix out.png : finds the stock frame nearest to ours and measures the difference
import { readFile, readdir, writeFile } from 'node:fs/promises'; import { join } from 'node:path'; import { deflateSync, crc32 } from 'node:zlib';
const tga = b => ({ w: b.readUInt16LE(12), h: b.readUInt16LE(14), p: b.subarray(18 + b[0]), n: b[16] / 8 });
const [ours, folder, prefix, out, rect] = process.argv.slice(2), a = tga(await readFile(ours));
const only = rect ? rect.split(',').map(Number) : [0, 0, a.w, a.h];
function measure(b, step) { let sum = 0, n = 0, over8 = 0, over32 = 0, sa = 0, sb = 0; const [x0, y0, x1, y1] = only;
  for (let y = y0; y < y1; y += step) for (let x = x0; x < x1; x += step) { const i = ((a.h - 1 - y) * a.w + x); let most = 0; for (let c = 0; c < 3; c++) { const u = a.p[i * a.n + c], v = b.p[i * b.n + c], d = Math.abs(u - v); sum += d; sa += u; sb += v; if (d > most) most = d; } n++; if (most > 8) over8++; if (most > 32) over32++; }
  return { mean: +(sum / n / 3).toFixed(3), over8: +(100 * over8 / n).toFixed(2), over32: +(100 * over32 / n).toFixed(2), ours: +(sa / n / 3).toFixed(2), stock: +(sb / n / 3).toFixed(2) }; }
let best = null; const all = [];
for (const f of (await readdir(folder)).filter(f => f.startsWith(prefix) && f.endsWith('.tga')).sort()) { const b = tga(await readFile(join(folder, f))); if (b.w !== a.w || b.h !== a.h) { console.log(f, b.w, b.h, 'other size'); continue; } const m = measure(b, 4); all.push([f, m.mean]); if (!best || m.mean < best.m.mean) best = { f, m, b }; }
if (!best) { console.log('nothing to compare'); process.exit(1); }
const full = measure(best.b, 1), W = a.w, H = a.h;
console.log(JSON.stringify({ frame: best.f, size: [a.w, a.h], ...full, nearest: all.sort((x, y) => x[1] - y[1]).slice(0, 3) }));
// ours above, stock below, difference times eight at the bottom, at half size
const w = W >> 1, h = H >> 1, img = Buffer.alloc((w * 3 + 1) * h * 3); let o = 0;
for (let part = 0; part < 3; part++) for (let y = 0; y < h; y++) { img[o++] = 0; for (let x = 0; x < w; x++) for (let c = 2; c >= 0; c--) { const i = (H - 1 - y * 2) * W + x * 2, u = a.p[i * a.n + c], v = best.b.p[i * best.b.n + c]; img[o++] = part === 0 ? u : part === 1 ? v : Math.min(255, Math.abs(u - v) * 8); } }
const chunk = (t, d) => { const b = Buffer.alloc(12 + d.length); b.writeUInt32BE(d.length); b.write(t, 4, 'latin1'); d.copy(b, 8); b.writeUInt32BE(crc32(b.subarray(4, 8 + d.length)), 8 + d.length); return b; };
const head = Buffer.alloc(13); head.writeUInt32BE(w); head.writeUInt32BE(h * 3, 4); head[8] = 8; head[9] = 2;
await writeFile(out, Buffer.concat([Buffer.from('89504e470d0a1a0a', 'hex'), chunk('IHDR', head), chunk('IDAT', deflateSync(img)), chunk('IEND', Buffer.alloc(0))]));
