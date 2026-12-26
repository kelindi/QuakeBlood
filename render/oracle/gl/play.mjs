// Draws every scene that the demo wrote, through web/js/gl.js and a real driver, and leaves PNG files.
// Usage: node play.mjs OUT ANGLE   (run.sh does it all)
import { readFileSync, writeFileSync, readdirSync } from 'node:fs';
import { deflateSync, crc32 } from 'node:zlib';
import { connect } from './webgl.mjs';
import { createBackend } from '../../../web/js/gl.js';

const [out, angle, only] = process.argv.slice(2), WIDTH = 640, HEIGHT = 400;

function png(pixels, width, height) {
  const rows = Buffer.alloc((width * 3 + 1) * height);
  for (let y = 0; y < height; y++) for (let x = 0; x < width; x++) for (let k = 0; k < 3; k++) {
    rows[y * (width * 3 + 1) + 1 + x * 3 + k] = pixels[((height - 1 - y) * width + x) * 4 + k];
  }
  const chunk = (type, data) => {
    const b = Buffer.alloc(12 + data.length);
    b.writeUInt32BE(data.length); b.write(type, 4); data.copy(b, 8);
    b.writeUInt32BE(crc32(b.subarray(4, 8 + data.length)), 8 + data.length);
    return b;
  };
  const head = Buffer.alloc(13);
  head.writeUInt32BE(width); head.writeUInt32BE(height, 4); head[8] = 8; head[9] = 2;
  return Buffer.concat([Buffer.from([137, 80, 78, 71, 13, 10, 26, 10]), chunk('IHDR', head), chunk('IDAT', deflateSync(rows)), chunk('IEND', Buffer.alloc(0))]);
}

function load(path) {
  const file = readFileSync(path);
  let at = 0;
  const u32 = () => { at += 4; return file.readUInt32LE(at - 4); };
  const blob = () => { const n = u32(); at += n; return new Uint8Array(file.subarray(at - n, at)).slice(); };
  const words = () => new Uint32Array(blob().buffer);
  const planes = { vertices: words(), indices: words(), passes: words(), draws: words(), matrices: words(), uniforms: words(), views: words() };
  planes.matrices = new Float32Array(planes.matrices.buffer);
  planes.uniformsF = new Float32Array(planes.uniforms.buffer);
  planes.uniformsI = new Int32Array(planes.uniforms.buffer);
  planes.viewsF = new Float32Array(planes.views.buffer);
  const images = words(), buffers = words(), programs = new Map();
  for (const part of new TextDecoder().decode(blob()).split('@').slice(1)) {
    const line = part.indexOf('\n'), [key, name] = part.slice(0, line).split(' ');
    programs.set(+key, { name, defines: part.slice(line + 1) });
  }
  const uploads = [];
  for (let n = u32(); n; n--) {
    const [image, width, height, flags] = [u32(), u32(), u32(), u32()];
    uploads.push([image, width, height, blob(), { mipmap: !!(flags & 1), clamp: !!(flags & 2), half: !!(flags & 4) }]);
  }
  return { planes, images, buffers, programs, uploads };
}

let bad = 0;
for (const name of readdirSync(out + '/frames').filter(f => f.endsWith('.frame')).map(f => f.slice(0, -6))) {
  if (only && name !== only) continue;
  const scene = load(out + '/frames/' + name + '.frame'), driver = connect(out, angle, WIDTH, HEIGHT), problems = [];
  const canvas = { getContext: () => driver.gl, addEventListener() {} };
  const pictures = new Map(), answers = [];
  const back = createBackend(canvas, {
    programSource: (p, d) => scene.programs.get(p * 65536 + d), onProblem: text => problems.push(text),
    onPixels: (id, pixels, w, h) => pictures.set(id, [pixels, w, h]), onQuery: (id, seen) => answers.push(id + '=' + seen),
  });
  back.setTargets(scene.images, scene.buffers);
  for (const u of scene.uploads) back.upload(...u);
  back.draw(scene.planes);
  back.draw(scene.planes); // again, to see that no state is left over and to collect queries
  const [pixels, w, h] = pictures.get(1);
  writeFileSync(out + '/' + name + '.png', png(pixels, w, h));
  let sum = 0, note = '';
  for (let i = 0; i < pixels.length; i += 4) sum += pixels[i] + pixels[i + 1] + pixels[i + 2];
  if (pictures.has(2)) { let n = 0; const p = pictures.get(2)[0]; for (let i = 0; i < p.length; i += 4) n += p[i]; note = ' overdraw ' + (n / w / h).toFixed(2); }
  if (answers.length) note += ' queries ' + answers.join(' ');
  console.log(name.padEnd(12), 'mean', (sum / w / h / 3).toFixed(1), note, problems.length + driver.errors.length ? 'PROBLEMS' : 'ok');
  for (const p of [...problems, ...driver.errors]) { console.log('   ' + p); bad++; }
  driver.close();
}
process.exit(bad ? 1 : 0);
