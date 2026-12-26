// web/js/gl.js against a recording stand-in for WebGL2. Run: node --test render/oracle/gl/gl.test.mjs
import test from 'node:test';
import assert from 'node:assert/strict';
import { recorder, CONSTANTS as GL } from './webgl.mjs';
import { createBackend, framePlanes, shaderText, UNIFORMS, UNIFORM_WORDS } from '../../../web/js/gl.js';
import { SHADERS } from '../../../web/js/gl_shaders.js';

const NONE = 0xffffffff, U = name => UNIFORMS.indexOf(name);
const PROGRAMS = ['generic', 'lightall', 'fogpass', 'dlight', 'texturecolor', 'shadowfill', 'pshadow', 'down4x', 'bokeh', 'tonemap', 'calclevels4x', 'shadowmask', 'ssao', 'depthblur', 'greyscale'];

// ---- a small GLSL preprocessor and reader, enough to see which declarations are live

function preprocess(text, defined) {
  const names = new Map(defined.map(d => [d, '1'])), out = [], stack = [];
  const live = () => stack.every(s => s.on);
  const holds = e => !!Function('return ' + e.replace(/\/\/.*/, '').replace(/defined\s*\(\s*(\w+)\s*\)|defined\s+(\w+)/g, (_, a, b) => names.has(a ?? b))
    .replace(/\b[A-Za-z_]\w*\b/g, w => w === 'true' || w === 'false' ? w : Number(names.get(w)) || 0))();
  for (const line of text.split('\n')) {
    const [, word, rest] = line.match(/^\s*#\s*(\w+)\s*(.*)$/) ?? [];
    if (word === 'if' || word === 'ifdef' || word === 'ifndef') {
      const yes = word === 'if' ? holds(rest) : names.has(rest.trim()) === (word === 'ifdef');
      stack.push({ on: yes, done: yes });
    } else if (word === 'elif') { const s = stack.at(-1); s.on = !s.done && holds(rest); s.done ||= s.on; }
    else if (word === 'else') { const s = stack.at(-1); s.on = !s.done; s.done = true; }
    else if (word === 'endif') { assert.ok(stack.pop(), 'stray #endif'); }
    else if (word === 'define') { if (live()) { const [, n, v] = rest.match(/^(\w+)\s*(.*)$/); names.set(n, v); } }
    else if (!word && live()) out.push(line.replace(/\/\/.*/, ''));
  }
  assert.equal(stack.length, 0, 'unclosed #if');
  return out.join('\n').replace(/\/\*[\s\S]*?\*\//g, '');
}

const TYPES = { int: GL.INT, float: GL.FLOAT, vec2: GL.FLOAT_VEC2, vec3: GL.FLOAT_VEC3, vec4: GL.FLOAT_VEC4, mat4: GL.FLOAT_MAT4, sampler2D: GL.SAMPLER_2D, samplerCube: GL.SAMPLER_CUBE, sampler2DShadow: GL.SAMPLER_2D_SHADOW };

function declared(code, kind) {
  const out = new Map();
  for (const m of code.matchAll(new RegExp('\\b' + kind + '\\s+(\\w+)\\s+(\\w+)(\\[[^\\]]+\\])?\\s*;', 'g'))) out.set(m[2], m[1] + (m[3] ? '[]' : ''));
  return out;
}

function reflect(sources) {
  const seen = new Map();
  for (const text of sources) {
    const code = preprocess(text, []);
    for (const [name, type] of declared(code, 'uniform')) {
      if (code.split(new RegExp('\\b' + name + '\\b')).length > 2) seen.set(name, type);
    }
  }
  return [...seen].map(([name, type]) => ({ name: type.endsWith('[]') ? name + '[0]' : name, type: TYPES[type.replace('[]', '')], size: 1 }));
}

test('all 30 files are there, and every pair of their switches agrees between the two halves', () => {
  assert.equal(Object.keys(SHADERS).length, 30);
  for (const name of PROGRAMS) {
    const halves = [SHADERS[name + '_vp'], SHADERS[name + '_fp']];
    const switches = [...new Set(halves.join('\n').match(/\b(USE_\w+|FIRST_PASS|SHADOWMAP_MODULATE|GLOSS_IS_\w+|r_\w+)\b/g) ?? [])];
    const sets = [[], switches, ...switches.map(s => [s]), ...switches.flatMap((a, i) => switches.slice(i + 1).map(b => [a, b]))];
    for (const set of sets) {
      const [vp, fp] = halves.map(h => preprocess(h, set)), written = declared(vp, 'varying'), read = declared(fp, 'varying');
      for (const [v, type] of read) if (fp.split(new RegExp('\\b' + v + '\\b')).length > 2) assert.equal(written.get(v), type, name + ' ' + v + ' with ' + set);
      for (const code of [vp, fp]) {
        assert.equal(code.split('{').length, code.split('}').length, name + ' braces with ' + set);
        for (const [u, type] of declared(code, 'uniform')) {
          assert.ok(U(u) >= 0, name + ' uses ' + u);
          assert.ok(TYPES[type.replace('[]', '')], u + ' has type ' + type);
          const words = { int: 1, float: 1, vec2: 2, vec3: 3, vec4: 4, mat4: 16 }[type];
          if (words) assert.equal(UNIFORM_WORDS[U(u)], words, u);
        }
      }
    }
  }
});

// ---- frames built by hand

class Scene {
  constructor() { Object.assign(this, { indices: [0, 1, 2, 0, 2, 3], passes: [], draws: [], matrices: Array(32).fill(0).map((_, i) => i), uniforms: [], views: [] }); }
  view(target, flags, more = {}) {
    const v = { x: 0, y: 0, w: 64, h: 32, r: 0, g: 0, b: 0, a: 1, source: 0, sx: 0, sy: 0, sw: 64, sh: 32, face: 0, ...more };
    this.views.push([v.x, v.y, v.w, v.h, flags, v.r, v.g, v.b, target, v.a, v.source, v.sx, v.sy, v.sw, v.sh, v.face]);
    return this;
  }
  draw(passes, { mesh = 0, first = 0, count = 6, matrix = 0, cull = 2, flags = 0 } = {}) {
    this.draws.push(mesh, first, count, this.passes.length / 13, passes.length, matrix, cull, flags, this.views.length - 1);
    for (const p of passes) {
      const at = this.uniforms.length;
      for (const [name, ...values] of p.set ?? []) this.uniforms.push(U(name), ...values);
      this.passes.push(p.image ?? NONE, p.state ?? 0, 0, p.program ?? 4, p.defines ?? 0, at, this.uniforms.length - at,
        p.lightmap ?? NONE, p.normal ?? NONE, p.deluxe ?? NONE, p.specular ?? NONE, p.shadow ?? NONE, p.cube ?? NONE);
    }
    return this;
  }
  // laid out in one buffer, as WebAssembly memory would hold it
  planes() {
    const buffer = new ArrayBuffer(65536), u = new Uint32Array(buffer), f = new Float32Array(buffer), real = new Set([0, 1, 2, 3, 5, 6, 7, 9, 11, 12, 13, 14]);
    const plane = (i, words, size, float) => {
      const at = 256 + i * 2048;
      words.forEach((x, k) => { if (float(k)) f[at + k] = x; else u[at + k] = x; });
      u[2 + i * 2] = at * 4;
      u[3 + i * 2] = words.length / size;
    };
    plane(0, Array(64).fill(1), 16, () => true);
    plane(1, this.indices, 1, () => false);
    plane(2, this.passes, 13, () => false);
    plane(3, this.draws, 9, () => false);
    plane(4, this.matrices, 1, () => true);
    let next = 0;
    plane(5, this.uniforms, 1, k => { if (k === next) { next += 1 + UNIFORM_WORDS[this.uniforms[k]]; return false; } return true; });
    plane(6, this.views.flat(), 16, k => real.has(k % 16));
    return framePlanes(buffer, 8);
  }
}

const IMAGES = new Uint32Array([100, 2, 64, 32, 0, 0, 101, 5, 64, 32, 0, 0, 102, 4, 256, 256, 4, 0, 103, 1, 16, 16, 3, 0, 104, 1, 1, 1, 8, 0xffff7200]);
const TARGETS = new Uint32Array([
  0, 0, 0, 0, 0, 0, 0, 0, // the canvas
  100, 101, 0, 0, 64, 32, 0, 0,
  NONE, NONE, 2, 5, 64, 32, 4, 0, // multisampled
  NONE, 102, 0, 0, 256, 256, 0, 0, // a shadow map
  NONE, NONE, 0, 4, 16, 16, 0, 0, // cube sides
]);

function setup(options = {}, hooks = {}) {
  const r = recorder({ uniforms: p => reflect(p.sources), ...options }), listeners = {}, problems = [], answers = [], reads = [], asked = [];
  const canvas = { getContext: (kind, wanted) => { assert.equal(kind, 'webgl2'); assert.equal(wanted.alpha, false); return r.gl; }, addEventListener: (n, f) => { listeners[n] = f; } };
  const back = createBackend(canvas, {
    programSource: (p, d) => { asked.push([p, d]); return { name: PROGRAMS[p], defines: options.defines ?? '' }; },
    onProblem: t => problems.push(t), onQuery: (...a) => answers.push(a), onPixels: (...a) => reads.push(a), ...hooks,
  });
  back.setTargets(IMAGES, TARGETS);
  r.calls.length = 0;
  const run = scene => { r.calls.length = 0; back.draw(scene.planes()); return r.calls.slice(); };
  return { ...r, back, listeners, problems, answers, reads, asked, run };
}

const named = (calls, name) => calls.filter(c => c[0] === name);

test('one picture in one target: viewport, clears, texture, uniforms, draw', () => {
  const s = setup();
  s.back.upload(7, 2, 2, new Uint8Array(16).fill(9), { mipmap: true });
  assert.deepEqual(named(s.calls, 'texImage2D')[0].slice(1, 9), [GL.TEXTURE_2D, 0, GL.RGBA8, 2, 2, 0, GL.RGBA, GL.UNSIGNED_BYTE]);
  assert.equal(named(s.calls, 'generateMipmap').length, 1);
  const texture = named(s.calls, 'createTexture')[0][1];
  const calls = s.run(new Scene().view(1, 1 | 2 | 65536, { x: 4, y: 8, w: 32, h: 16, r: 0.5 }).draw([{ image: 7, set: [['u_Color', 1, 0.5, 0.25, 1]] }], { matrix: 1, first: 3, count: 3, cull: 0 }));
  assert.deepEqual(s.problems, []);
  assert.deepEqual(named(calls, 'viewport')[0], ['viewport', 4, 8, 32, 16]);
  assert.deepEqual(named(calls, 'clearColor')[0], ['clearColor', 0.5, 0, 0, 1]);
  assert.equal(named(calls, 'clear')[0][1], GL.COLOR_BUFFER_BIT | GL.DEPTH_BUFFER_BIT);
  // clearing depth needs the depth mask, and a whole target no scissor
  const order = calls.map(c => c[0] + (c[0] === 'depthMask' || /able$/.test(c[0]) ? ' ' + c[1] : ''));
  assert.ok(order.includes('depthMask true') && order.indexOf('depthMask true') < order.indexOf('clear'));
  assert.equal(order[order.indexOf('clear') - 1], 'disable ' + GL.SCISSOR_TEST);
  assert.ok(calls.some(c => c[0] === 'bindTexture' && c[2] === texture));
  const [, , data, from, size] = named(calls, 'uniform4fv')[0];
  assert.deepEqual([...data.slice(from, from + size)], [1, 0.5, 0.25, 1]);
  assert.equal(named(calls, 'uniformMatrix4fv')[0][4], 16);
  assert.deepEqual(named(calls, 'drawElements')[0], ['drawElements', GL.TRIANGLES, 3, GL.UNSIGNED_INT, 12]);
  assert.deepEqual(named(calls, 'cullFace')[0], ['cullFace', GL.FRONT]);
  // the program is asked for once
  s.run(new Scene().view(1, 0).draw([{ image: 7 }]));
  assert.deepEqual(s.asked, [[4, 0]]);
});

test('pictures that are late, failed or missing', () => {
  const s = setup(), bound = () => named(s.run(new Scene().view(1, 0).draw([{ image: NONE }]).draw([{ image: 7 }])), 'bindTexture').map(c => c[2].id);
  bound(); // the first frame also makes the target's images
  assert.equal(new Set(bound()).size, 2);
  s.calls.length = 0;
  s.back.upload(0, 1, 1, new Uint8Array(4));
  s.back.fail(7);
  const box = named(s.calls, 'createTexture').at(-1)[1].id;
  assert.equal(bound().at(-1), box);
  // new pixels of the same size go into the same texture
  s.back.upload(8, 2, 2, new Uint8Array(16));
  s.calls.length = 0;
  s.back.upload(8, 2, 2, new Uint8Array(16));
  assert.equal(named(s.calls, 'texSubImage2D').length, 1);
  assert.equal(named(s.calls, 'createTexture').length, 0);
  s.back.upload(8, 2, 2, new Uint8Array(32), { half: true });
  const half = named(s.calls, 'texImage2D')[0];
  assert.ok(half[3] === GL.RGBA16F && half[8] === GL.HALF_FLOAT && half[9] instanceof Uint16Array && half[9].length === 16);
});

test('blending and depth: every GLS bit', () => {
  const s = setup();
  const src = ['', 'ZERO', 'ONE', 'DST_COLOR', 'ONE_MINUS_DST_COLOR', 'SRC_ALPHA', 'ONE_MINUS_SRC_ALPHA', 'DST_ALPHA', 'ONE_MINUS_DST_ALPHA', 'SRC_ALPHA_SATURATE'];
  const dst = ['', 'ZERO', 'ONE', 'SRC_COLOR', 'ONE_MINUS_SRC_COLOR', 'SRC_ALPHA', 'ONE_MINUS_SRC_ALPHA', 'DST_ALPHA', 'ONE_MINUS_DST_ALPHA'];
  for (let a = 1; a < 10; a++) for (let b = 1; b < 9; b++) {
    const calls = s.run(new Scene().view(1, 0).draw([{ state: 0x100 }, { state: a | b << 4 }]));
    assert.deepEqual(named(calls, 'blendFunc').at(-1), ['blendFunc', GL[src[a]], GL[dst[b]]]);
  }
  const calls = s.run(new Scene().view(1, 0).draw([{ state: 0x100 }, { state: 0x10322 }, { state: 0x20000 }, { state: 0x40000 }, { state: 0 }]));
  assert.ok(calls.some(c => c[0] === 'blendEquation' && c[1] === GL.FUNC_REVERSE_SUBTRACT));
  assert.ok(calls.some(c => c[0] === 'disable' && c[1] === GL.DEPTH_TEST));
  assert.deepEqual(named(calls, 'depthFunc').map(c => c[1]).slice(-3), [GL.EQUAL, GL.GREATER, GL.LEQUAL]);
  assert.throws(() => s.run(new Scene().view(1, 0).draw([{ state: 0xa }])), /invalid blend/);
});

test('depth ranges, polygon offset, lines and wireframe', () => {
  const s = setup();
  const calls = s.run(new Scene().view(1, 0).draw([{}], { flags: 1 }).draw([{}], { flags: 4 }).draw([{}], { flags: 8 | 16 }).draw([{}], { flags: 2 }).draw([{ state: 0x1000 }], { first: 3, count: 3 }));
  assert.deepEqual(named(calls, 'depthRange').map(c => c.slice(1)), [[0, 0.3], [1, 1], [0, 0], [0, 1]]);
  const kinds = named(calls, 'drawElements');
  assert.deepEqual(kinds.map(c => c[1]), [GL.TRIANGLES, GL.TRIANGLES, GL.LINES, GL.TRIANGLES, GL.LINES]);
  // triangle 0 2 3 as three edges, at twice its place
  assert.deepEqual(kinds[4].slice(2), [6, GL.UNSIGNED_INT, 24]);
  assert.deepEqual([...named(calls, 'bufferData').at(-1)[2].slice(6)], [0, 2, 2, 3, 3, 0]);
  const offset = calls.filter(c => /able$/.test(c[0]) && c[1] === GL.POLYGON_OFFSET_FILL).map(c => c[0]);
  assert.deepEqual(offset.slice(-2), ['enable', 'disable']);
});

test('stencil shadows and overdraw', () => {
  const s = setup();
  const calls = s.run(new Scene().view(1, 8).draw([{}], { flags: 32 }).draw([{}], { flags: 64 }).draw([{}], { flags: 128 }).draw([{}], { flags: 128 | 0x40000 }).draw([{}], { flags: 256 }).draw([{}]));
  assert.equal(named(calls, 'clear')[0][1], GL.STENCIL_BUFFER_BIT);
  assert.deepEqual(named(calls, 'stencilOp').map(c => c[3]), [GL.INCR, GL.DECR, GL.KEEP, GL.KEEP, GL.INCR]);
  assert.deepEqual(named(calls, 'stencilFunc').slice(2, 4).map(c => c.slice(1)), [[GL.NOTEQUAL, 0, 255], [GL.NOTEQUAL, 0, 4]]);
  // the volumes themselves are not seen
  assert.deepEqual(named(calls, 'colorMask').map(c => c[1]), [true, false, true, false, true]);
  assert.ok(calls.some(c => c[0] === 'disable' && c[1] === GL.STENCIL_TEST));
});

test('copies, multisampling, cube sides, reading back', () => {
  const s = setup();
  const calls = s.run(new Scene()
    .view(2, 1).view(1, 16 | 32, { source: 2 }).view(0, 16 | 64, { source: 1, y: 32, h: -32 })
    .view(4, 2, { w: 16, h: 16, face: 103 * 8 + 3 }).draw([{}]).view(4, 4096, { face: 103 * 8 + 3 })
    .view(0, 32768, { source: 5, w: 2, h: 2 }));
  assert.deepEqual(s.problems, []);
  assert.equal(named(calls, 'renderbufferStorageMultisample').length, 2);
  const [resolve, present] = named(calls, 'blitFramebuffer');
  assert.deepEqual(resolve.slice(9), [GL.COLOR_BUFFER_BIT | GL.DEPTH_BUFFER_BIT, GL.NEAREST]);
  assert.deepEqual(present.slice(1), [0, 0, 64, 32, 0, 32, 64, 0, GL.COLOR_BUFFER_BIT, GL.LINEAR]);
  const side = calls.find(c => c[0] === 'framebufferTexture2D' && c[3] === GL.TEXTURE_CUBE_MAP_POSITIVE_X + 3);
  assert.deepEqual(named(calls, 'generateMipmap')[0], ['generateMipmap', GL.TEXTURE_CUBE_MAP]);
  assert.ok(s.reads.length === 1 && s.reads[0][0] === 5 && s.reads[0][1].length === 16);
  // a cube image keeps its picture when targets are made again, others do not
  s.calls.length = 0;
  s.back.setTargets(IMAGES, TARGETS);
  const gone = named(s.calls, 'deleteTexture').map(c => c[1]);
  assert.ok(gone.length > 0 && !gone.includes(side[4]));
});

test('shadow maps and cubemaps get samplers of their own kind', () => {
  const s = setup({ defines: '#define USE_SHADOW_CASCADE\n#define r_shadowMapSize 1024.0\n' });
  const calls = s.run(new Scene().view(1, 0).draw([{ program: 11, image: 101, shadow: 102 }]));
  assert.deepEqual(s.problems, []);
  assert.deepEqual(named(calls, 'uniform1i').map(c => [c[1].name, c[2]]), [['u_ScreenDepthMap', 0], ['u_ShadowMap', 5], ['u_ShadowMap2', 3], ['u_ShadowMap3', 1], ['u_ShadowMap4', 6]]);
  assert.ok(calls.some(c => c[0] === 'texParameteri' && c[2] === GL.TEXTURE_COMPARE_MODE));
  const cube = setup({ defines: '#define USE_LIGHT\n#define USE_LIGHTMAP\n#define USE_CUBEMAP\n#define ROUGHNESS_MIPS float(4)\n' });
  const seen = cube.run(new Scene().view(1, 0).draw([{ program: 1, lightmap: 3 }]));
  assert.ok(seen.some(c => c[0] === 'bindTexture' && c[1] === GL.TEXTURE_CUBE_MAP));
  assert.deepEqual(cube.problems, []);
});

test('occlusion queries answer in a later frame', () => {
  const s = setup();
  const calls = s.run(new Scene().view(1, 0).view(1, 8192 | 1920, { source: 41 }).draw([{}]).view(1, 16384));
  const query = named(calls, 'beginQuery')[0][2];
  assert.deepEqual(named(calls, 'colorMask')[1].slice(1), [false, false, false, false]);
  assert.equal(named(calls, 'endQuery').length, 1);
  s.run(new Scene().view(1, 0));
  assert.deepEqual(s.answers, []);
  Object.assign(query, { ready: true, result: 1 });
  s.run(new Scene().view(1, 0));
  assert.deepEqual(s.answers, [[41, true]]);
  // the object is used again, and a frame never leaves one open
  const again = s.run(new Scene().view(1, 8192, { source: 42 }).draw([{}]));
  assert.equal(named(again, 'beginQuery')[0][2], query);
  assert.equal(named(again, 'endQuery').length, 1);
});

test('meshes, and what a bad draw list does', () => {
  const s = setup();
  s.back.uploadMesh(3, new Float32Array(64), new Uint32Array([0, 1, 2]));
  const good = s.run(new Scene().view(1, 0).draw([{}], { mesh: 3, count: 3 }));
  assert.equal(named(good, 'drawElements').length, 1);
  assert.equal(named(s.run(new Scene().view(1, 0).draw([{}], { mesh: 3, count: 6 }).draw([{}], { mesh: 4 })), 'drawElements').length, 0);
  assert.equal(s.problems.length, 2);
  s.back.freeMesh(3);
  s.run(new Scene().view(1, 0).draw([{}], { mesh: 3, count: 3 }));
  assert.equal(s.problems.length, 3);
  s.run(new Scene().view(3, 0).view(9, 0).draw([{}]));
  assert.match(s.problems[3], /target 9/);
});

test('a program that does not compile is reported once and left out', () => {
  const s = setup({ linkFails: () => true });
  for (let i = 0; i < 2; i++) assert.equal(named(s.run(new Scene().view(1, 0).draw([{}])), 'drawElements').length, 0);
  assert.equal(s.problems.length, 1);
  assert.match(s.problems[0], /texturecolor[\s\S]*no such luck/);
});

test('a lost context', () => {
  const told = [], s = setup({}, { onLost: () => told.push('lost'), onRestored: () => told.push('restored') });
  s.back.upload(7, 1, 1, new Uint8Array(4));
  let prevented = false;
  s.listeners.webglcontextlost({ preventDefault: () => { prevented = true; } });
  s.setLost(true);
  assert.ok(prevented && s.back.isLost());
  // everything is quietly ignored
  s.calls.length = 0;
  s.back.upload(7, 1, 1, new Uint8Array(4));
  s.back.uploadMesh(3, new Float32Array(64), new Uint32Array(3));
  s.run(new Scene().view(1, 0).draw([{}]));
  assert.equal(s.calls.length, 0);
  s.setLost(false);
  s.listeners.webglcontextrestored();
  assert.deepEqual(told, ['lost', 'restored']);
  s.back.setTargets(IMAGES, TARGETS);
  s.back.upload(7, 1, 1, new Uint8Array(4));
  assert.equal(named(s.run(new Scene().view(1, 0).draw([{ image: 7 }])), 'drawElements').length, 1);
  assert.deepEqual(s.problems, []);
});

test('texture filters', () => {
  const s = setup();
  s.back.upload(7, 4, 4, new Uint8Array(64), { mipmap: true });
  s.calls.length = 0;
  assert.equal(s.back.setTextureMode('GL_NICE'), false);
  assert.ok(s.back.setTextureMode('GL_NEAREST_MIPMAP_LINEAR', 64));
  assert.deepEqual(named(s.calls, 'texParameteri').map(c => c[3]), [GL.NEAREST_MIPMAP_LINEAR, GL.NEAREST]);
  assert.equal(named(s.calls, 'texParameterf')[0][3], 16);
});

test('every kind of Upload', () => {
  const s = setup(), wire = (format, levels, bits) => bits | levels << 8 | format << 16;
  assert.equal(s.back.gpu.blocks, 15);
  // three levels of 8 by 4 in DXT5, 16 bytes a block
  const data = new Uint8Array(80).map((_, i) => i);
  s.back.receive(7, 8, 4, wire(12, 4, 1 | 2), data);
  const levels = named(s.calls, 'compressedTexImage2D');
  assert.deepEqual(levels.map(c => c.slice(2, 7)), [[0, 0x83F3, 8, 4, 0], [1, 0x83F3, 4, 2, 0], [2, 0x83F3, 2, 1, 0], [3, 0x83F3, 1, 1, 0]]);
  assert.deepEqual(levels.map(c => [c[7][0], c[7].length]), [[0, 32], [32, 16], [48, 16], [64, 16]]);
  assert.equal(named(s.calls, 'generateMipmap').length, 0);
  assert.ok(named(s.calls, 'texParameteri').some(c => c[2] === GL.TEXTURE_MAX_LEVEL && c[3] === 3));
  for (let format = 8; format < 22; format++) s.back.receive(7, 4, 4, wire(format, 1, 0), new Uint8Array(16));
  assert.equal(new Set(named(s.calls, 'compressedTexImage2D').slice(4).map(c => c[3])).size, 14);
  // plain formats
  s.calls.length = 0;
  for (let format = 0; format < 6; format++) s.back.receive(8, 1, 1, wire(format, 1, 0), new Uint8Array(format === 1 ? 8 : 4));
  assert.deepEqual(named(s.calls, 'texImage2D').map(c => [c[3], c[8], c[9].constructor.name]), [
    [GL.RGBA8, GL.UNSIGNED_BYTE, 'Uint8Array'], [GL.RGBA16F, GL.HALF_FLOAT, 'Uint16Array'], [GL.SRGB8_ALPHA8, GL.UNSIGNED_BYTE, 'Uint8Array'],
    [GL.RGBA8_SNORM, GL.BYTE, 'Int8Array'], [GL.RGB5_A1, GL.UNSIGNED_BYTE, 'Uint8Array'], [GL.RGBA4, GL.UNSIGNED_BYTE, 'Uint8Array']]);
  // a cube from a file, bound where a cube belongs; anywhere else it would be an error
  s.calls.length = 0;
  s.back.receive(9, 2, 2, wire(0, 1, 1 | 8), new Uint8Array(96).map((_, i) => i));
  assert.deepEqual(named(s.calls, 'texImage2D').map(c => [c[1], c[9][0]]), [0, 1, 2, 3, 4, 5].map(i => [GL.TEXTURE_CUBE_MAP_POSITIVE_X + i, i * 16]));
  assert.deepEqual(named(s.calls, 'generateMipmap'), [['generateMipmap', GL.TEXTURE_CUBE_MAP]]);
  const poor = setup({ extensions: [] });
  assert.equal(poor.back.gpu.blocks, 0);
  assert.throws(() => poor.back.receive(7, 4, 4, wire(12, 1, 0), new Uint8Array(16)), /does not allow/);
});

test('what is changed in the programs', () => {
  const high = shaderText(true, 'lightall', '');
  assert.ok(!/attribute vec4 attr_Color;/.test(high) && /#define attr_Color \(attr_ColorHigh/.test(high));
  assert.match(preprocess(shaderText(true, 'dlight', '#define LIGHT_BACKS\n'), []), /dlightmod = FACES_LIGHT/);
  assert.match(preprocess(shaderText(false, 'greyscale', '#define DISPLAY_GAMMA\n'), []), /uniform vec4 u_Color;[\s\S]*pow\(shown/);
  assert.doesNotMatch(preprocess(shaderText(false, 'greyscale', ''), []), /pow/);
});

test('the text in front of a program', () => {
  const text = shaderText(false, 'shadowmask', '#define A\n');
  assert.ok(text.startsWith('#version 300 es\n#define A\n'));
  for (const old of ['gl_FragColor', 'texture2D', 'shadow2D', 'varying']) assert.match(text, new RegExp('#define ' + old + ' '));
  assert.throws(() => shaderText(false, 'nothing', ''), /no GLSL program/);
});
