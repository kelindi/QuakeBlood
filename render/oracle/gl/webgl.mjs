// Two stand-ins for a browser's WebGL2 context, with just the calls that web/js/gl.js makes. Anything else
// throws, so a misspelt constant or method cannot pass unnoticed.
//   recorder()              remembers calls and answers with harmless values
//   connect(folder, angle)  passes them to a real driver through the angle program

import { openSync, readSync, writeSync } from 'node:fs';
import { spawn, execFileSync } from 'node:child_process';

export const CONSTANTS = {
  ZERO: 0, ONE: 1, SRC_COLOR: 0x300, ONE_MINUS_SRC_COLOR: 0x301, SRC_ALPHA: 0x302, ONE_MINUS_SRC_ALPHA: 0x303, DST_ALPHA: 0x304,
  ONE_MINUS_DST_ALPHA: 0x305, DST_COLOR: 0x306, ONE_MINUS_DST_COLOR: 0x307, SRC_ALPHA_SATURATE: 0x308,
  FUNC_ADD: 0x8006, FUNC_REVERSE_SUBTRACT: 0x800B, LINES: 1, TRIANGLES: 4,
  DEPTH_BUFFER_BIT: 0x100, STENCIL_BUFFER_BIT: 0x400, COLOR_BUFFER_BIT: 0x4000,
  EQUAL: 0x202, LEQUAL: 0x203, GREATER: 0x204, NOTEQUAL: 0x205, ALWAYS: 0x207, KEEP: 0x1E00, INCR: 0x1E02, DECR: 0x1E03,
  FRONT: 0x404, BACK: 0x405, CULL_FACE: 0xB44, DEPTH_TEST: 0xB71, STENCIL_TEST: 0xB90, BLEND: 0xBE2, SCISSOR_TEST: 0xC11, POLYGON_OFFSET_FILL: 0x8037,
  ARRAY_BUFFER: 0x8892, ELEMENT_ARRAY_BUFFER: 0x8893, STREAM_DRAW: 0x88E0, STATIC_DRAW: 0x88E4, DYNAMIC_DRAW: 0x88E8,
  BYTE: 0x1400, UNSIGNED_BYTE: 0x1401, SHORT: 0x1402, UNSIGNED_INT: 0x1405, INT: 0x1404, FLOAT: 0x1406, HALF_FLOAT: 0x140B, BOOL: 0x8B56,
  UNSIGNED_INT_24_8: 0x84FA, FLOAT_VEC2: 0x8B50, FLOAT_VEC3: 0x8B51, FLOAT_VEC4: 0x8B52, FLOAT_MAT4: 0x8B5C,
  SAMPLER_2D: 0x8B5E, SAMPLER_CUBE: 0x8B60, SAMPLER_2D_SHADOW: 0x8B62,
  RED: 0x1903, RGBA: 0x1908, RGBA8: 0x8058, SRGB8_ALPHA8: 0x8C43, RGBA8_SNORM: 0x8F97, RGB5_A1: 0x8057, RGBA4: 0x8056, TEXTURE_MAX_LEVEL: 0x813D, RGBA16F: 0x881A, R32F: 0x822E, DEPTH_COMPONENT: 0x1902, DEPTH_COMPONENT24: 0x81A6,
  DEPTH_STENCIL: 0x84F9, DEPTH24_STENCIL8: 0x88F0,
  TEXTURE_2D: 0xDE1, TEXTURE_CUBE_MAP: 0x8513, TEXTURE_CUBE_MAP_POSITIVE_X: 0x8515, TEXTURE0: 0x84C0, TEXTURE_MAG_FILTER: 0x2800,
  TEXTURE_MIN_FILTER: 0x2801, TEXTURE_WRAP_S: 0x2802, TEXTURE_WRAP_T: 0x2803, TEXTURE_COMPARE_MODE: 0x884C, TEXTURE_COMPARE_FUNC: 0x884D,
  COMPARE_REF_TO_TEXTURE: 0x884E, NEAREST: 0x2600, LINEAR: 0x2601, NEAREST_MIPMAP_NEAREST: 0x2700, LINEAR_MIPMAP_NEAREST: 0x2701,
  NEAREST_MIPMAP_LINEAR: 0x2702, LINEAR_MIPMAP_LINEAR: 0x2703, REPEAT: 0x2901, CLAMP_TO_EDGE: 0x812F,
  FRAMEBUFFER: 0x8D40, READ_FRAMEBUFFER: 0x8CA8, DRAW_FRAMEBUFFER: 0x8CA9, RENDERBUFFER: 0x8D41, COLOR_ATTACHMENT0: 0x8CE0,
  DEPTH_ATTACHMENT: 0x8D00, DEPTH_STENCIL_ATTACHMENT: 0x821A, FRAMEBUFFER_COMPLETE: 0x8CD5,
  VERTEX_SHADER: 0x8B31, FRAGMENT_SHADER: 0x8B30, LINK_STATUS: 0x8B82, ACTIVE_UNIFORMS: 0x8B86,
  MAX_SAMPLES: 0x8D57, MAX_TEXTURE_SIZE: 0xD33, UNPACK_ALIGNMENT: 0xCF5, PACK_ALIGNMENT: 0xD05,
  ANY_SAMPLES_PASSED: 0x8C2F, QUERY_RESULT: 0x8866, QUERY_RESULT_AVAILABLE: 0x8867,
};

const EXTENSIONS = {
  EXT_color_buffer_float: ['GL_EXT_color_buffer_float'],
  OES_texture_float_linear: ['GL_OES_texture_float_linear'],
  EXT_texture_filter_anisotropic: ['GL_EXT_texture_filter_anisotropic'],
  EXT_depth_clamp: ['GL_EXT_depth_clamp'],
  WEBGL_compressed_texture_s3tc: ['GL_EXT_texture_compression_s3tc'],
  WEBGL_compressed_texture_s3tc_srgb: ['GL_EXT_texture_compression_s3tc_srgb'],
  EXT_texture_compression_rgtc: ['GL_EXT_texture_compression_rgtc'],
  EXT_texture_compression_bptc: ['GL_EXT_texture_compression_bptc'],
};
const EXTENSION_VALUES = {
  EXT_texture_filter_anisotropic: { TEXTURE_MAX_ANISOTROPY_EXT: 0x84FE, MAX_TEXTURE_MAX_ANISOTROPY_EXT: 0x84FF },
  EXT_depth_clamp: { DEPTH_CLAMP_EXT: 0x864F },
  WEBGL_compressed_texture_s3tc: { COMPRESSED_RGB_S3TC_DXT1_EXT: 0x83F0, COMPRESSED_RGBA_S3TC_DXT1_EXT: 0x83F1, COMPRESSED_RGBA_S3TC_DXT3_EXT: 0x83F2, COMPRESSED_RGBA_S3TC_DXT5_EXT: 0x83F3 },
  WEBGL_compressed_texture_s3tc_srgb: { COMPRESSED_SRGB_S3TC_DXT1_EXT: 0x8C4C, COMPRESSED_SRGB_ALPHA_S3TC_DXT1_EXT: 0x8C4D, COMPRESSED_SRGB_ALPHA_S3TC_DXT3_EXT: 0x8C4E, COMPRESSED_SRGB_ALPHA_S3TC_DXT5_EXT: 0x8C4F },
  EXT_texture_compression_rgtc: { COMPRESSED_RED_RGTC1_EXT: 0x8DBB, COMPRESSED_SIGNED_RED_RGTC1_EXT: 0x8DBC, COMPRESSED_RED_GREEN_RGTC2_EXT: 0x8DBD, COMPRESSED_SIGNED_RED_GREEN_RGTC2_EXT: 0x8DBE },
  EXT_texture_compression_bptc: { COMPRESSED_RGBA_BPTC_UNORM_EXT: 0x8E8C, COMPRESSED_SRGB_ALPHA_BPTC_UNORM_EXT: 0x8E8D, COMPRESSED_RGB_BPTC_SIGNED_FLOAT_EXT: 0x8E8E, COMPRESSED_RGB_BPTC_UNSIGNED_FLOAT_EXT: 0x8E8F },
};

function strict(methods) {
  return new Proxy(methods, {
    get(o, name) {
      if (name in o) return o[name];
      if (name in CONSTANTS) return CONSTANTS[name];
      if (typeof name === 'symbol' || name === 'then') return undefined;
      throw new Error('gl.' + name + ' is not known here');
    },
  });
}

// "uniforms" says what getActiveUniform reports for a program, from its shader sources.
export function recorder({ extensions = Object.keys(EXTENSIONS), uniforms = () => [], linkFails = () => false } = {}) {
  const calls = [], methods = {};
  let serial = 1, isLost = false;
  const note = (name, args) => calls.push([name, ...args.map(a => ArrayBuffer.isView(a) ? a.slice() : a)]);
  const plain = name => (...args) => { note(name, args); };
  for (const name of ('activeTexture bindTexture texImage2D texSubImage2D compressedTexImage2D texStorage2D texParameteri texParameterf generateMipmap deleteTexture '
    + 'pixelStorei polygonOffset depthFunc enable disable blendFunc blendEquation depthMask depthRange colorMask cullFace stencilFunc stencilOp '
    + 'bindVertexArray deleteVertexArray bindBuffer bufferData deleteBuffer enableVertexAttribArray vertexAttribPointer getBufferSubData drawElements '
    + 'compileShader attachShader deleteShader deleteProgram bindAttribLocation linkProgram useProgram uniform1i uniform1fv uniform2fv uniform3fv uniform4fv '
    + 'uniformMatrix4fv bindFramebuffer deleteFramebuffer framebufferTexture2D framebufferRenderbuffer bindRenderbuffer deleteRenderbuffer renderbufferStorage '
    + 'renderbufferStorageMultisample blitFramebuffer viewport scissor clearColor clear readPixels beginQuery endQuery').split(' ')) methods[name] = plain(name);
  for (const name of 'Texture VertexArray Buffer Program Framebuffer Renderbuffer Query'.split(' ')) {
    methods['create' + name] = () => { const o = { kind: name, id: serial++, sources: [] }; calls.push(['create' + name, o]); return o; };
  }
  Object.assign(methods, {
    createShader: type => ({ kind: 'Shader', id: serial++, type }),
    shaderSource: (shader, text) => { shader.text = text; },
    attachShader: (program, shader) => { program.sources.push(shader.text); },
    getExtension: name => extensions.includes(name) ? EXTENSION_VALUES[name] ?? {} : null,
    getParameter: what => what === CONSTANTS.MAX_SAMPLES ? 4 : what === CONSTANTS.MAX_TEXTURE_SIZE ? 4096 : 16,
    getProgramParameter: (p, what) => what === CONSTANTS.LINK_STATUS ? !linkFails(p) : uniforms(p).length,
    getActiveUniform: (p, i) => uniforms(p)[i],
    getUniformLocation: (p, name) => ({ program: p.id, name }),
    getShaderInfoLog: () => 'no such luck',
    getProgramInfoLog: () => '',
    checkFramebufferStatus: () => CONSTANTS.FRAMEBUFFER_COMPLETE,
    getQueryParameter: (q, what) => what === CONSTANTS.QUERY_RESULT_AVAILABLE ? !!q.ready : q.result,
    isContextLost: () => isLost,
  });
  return { gl: strict(methods), calls, setLost(x) { isLost = x; } };
}

export function connect(folder, angle, width, height) {
  const ask = folder + '/ask', answer = folder + '/answer';
  execFileSync('rm', ['-f', ask, answer]);
  execFileSync('mkfifo', [ask, answer]);
  const child = spawn(folder + '/angle', [angle, String(width), String(height), ask, answer], { stdio: 'inherit' });
  const to = openSync(ask, 'w'), from = openSync(answer, 'r');
  const errors = [];

  const read = n => {
    const b = Buffer.alloc(n);
    for (let at = 0; at < n;) { const got = readSync(from, b, at, n - at); if (!got) throw new Error('the driver went away'); at += got; }
    return b;
  };
  const F = x => ({ f: x }), OUT = n => ({ out: n });
  const call = (name, ...args) => {
    const parts = [], u32 = x => { const b = Buffer.alloc(4); b.writeUInt32LE(x); parts.push(b); };
    u32(name.length); parts.push(Buffer.from(name)); u32(args.length);
    for (const a of args) {
      if (typeof a === 'object' && a !== null && 'f' in a) { u32(1); const b = Buffer.alloc(4); b.writeFloatLE(a.f); parts.push(b); }
      else if (typeof a === 'object' && a !== null && 'out' in a) { u32(3); u32(a.out); }
      else if (typeof a === 'string') { const b = Buffer.from(a + '\0'); u32(2); u32(b.length); parts.push(b); }
      else if (ArrayBuffer.isView(a)) { u32(2); u32(a.byteLength); parts.push(Buffer.from(a.buffer, a.byteOffset, a.byteLength)); }
      else { u32(0); const b = Buffer.alloc(8); b.writeBigInt64LE(BigInt(Math.trunc(Number(a ?? 0)))); parts.push(b); }
    }
    const message = Buffer.concat(parts);
    for (let at = 0; at < message.length;) at += writeSync(to, message, at);
    const head = read(16), error = head.readUInt32LE(8), size = head.readUInt32LE(12);
    const out = size ? read(size) : null;
    if (error) {
      const text = name + '(' + args.map(a => typeof a === 'string' ? '...' : ArrayBuffer.isView(a) ? 'data' : JSON.stringify(a)).join(', ') + ') gave GL error 0x' + error.toString(16);
      if (!errors.includes(text)) errors.push(text);
    }
    return { value: Number(head.readBigInt64LE(0) & 0xffffffffn), out };
  };

  const methods = {}, id = o => o ? o.id : 0;
  const ints = names => { for (const n of names.split(' ')) methods[n] = (...a) => { call(n[0].toUpperCase() + n.slice(1), ...a.map(x => typeof x === 'boolean' ? +x : x)); }; };
  ints('activeTexture generateMipmap pixelStorei depthFunc enable disable blendFunc blendEquation depthMask colorMask cullFace stencilFunc stencilOp '
    + 'enableVertexAttribArray drawElements blitFramebuffer viewport scissor clear endQuery texParameteri texStorage2D vertexAttribPointer renderbufferStorage renderbufferStorageMultisample');
  const floats = names => { for (const n of names.split(' ')) methods[n] = (...a) => { call(n[0].toUpperCase() + n.slice(1), ...a.map(F)); }; };
  floats('polygonOffset clearColor');
  for (const [name, gen] of Object.entries({ Texture: 'GenTextures', VertexArray: 'GenVertexArrays', Buffer: 'GenBuffers', Framebuffer: 'GenFramebuffers', Renderbuffer: 'GenRenderbuffers', Query: 'GenQueries' })) {
    methods['create' + name] = () => ({ id: call(gen, 1, OUT(4)).out.readUInt32LE(0) });
    methods['delete' + name] = o => { if (o) call(gen.replace('Gen', 'Delete'), 1, new Uint32Array([o.id])); };
  }
  const slice = (a, from, n) => a.subarray(from, from + n);
  const log = (what, o) => call(what, o.id, 8000, OUT(4), OUT(8000)).out.subarray(8).toString().replace(/\0[\s\S]*/, '');
  Object.assign(methods, {
    depthRange: (a, b) => call('DepthRangef', F(a), F(b)),
    texParameterf: (t, p, x) => call('TexParameterf', t, p, F(x)),
    bindTexture: (t, o) => call('BindTexture', t, id(o)),
    texImage2D: (t, l, i, w, h, b, f, y, data) => call('TexImage2D', t, l, i, w, h, b, f, y, data),
    texSubImage2D: (t, l, x, y, w, h, f, ty, data) => call('TexSubImage2D', t, l, x, y, w, h, f, ty, data),
    bindVertexArray: o => call('BindVertexArray', id(o)),
    bindBuffer: (t, o) => call('BindBuffer', t, id(o)),
    bufferData: (t, data, usage) => { call('BufferData', t, data.byteLength, data, usage); },
    // GL ES has no such call. gl.js only reads back the index buffer of an uploaded mesh, which the demo does not do.
    getBufferSubData: () => { throw new Error('getBufferSubData is not available here'); },
    createShader: type => ({ id: call('CreateShader', type).value }),
    shaderSource: (s, text) => call('ShaderSource', s.id, text),
    compileShader: s => call('CompileShader', s.id),
    deleteShader: s => call('DeleteShader', s.id),
    createProgram: () => ({ id: call('CreateProgram').value }),
    deleteProgram: p => call('DeleteProgram', p.id),
    attachShader: (p, s) => call('AttachShader', p.id, s.id),
    bindAttribLocation: (p, i, name) => call('BindAttribLocation', p.id, i, name),
    linkProgram: p => call('LinkProgram', p.id),
    useProgram: p => call('UseProgram', p.id),
    getProgramParameter: (p, what) => { const v = call('GetProgramiv', p.id, what, OUT(4)).out.readInt32LE(0); return what === CONSTANTS.LINK_STATUS ? !!v : v; },
    getActiveUniform: (p, i) => {
      const b = call('GetActiveUniform', p.id, i, 200, OUT(4), OUT(4), OUT(4), OUT(200)).out;
      return { size: b.readInt32LE(8), type: b.readUInt32LE(16), name: b.subarray(24).toString().replace(/\0[\s\S]*/, '') };
    },
    getUniformLocation: (p, name) => ({ at: call('GetUniformLocation', p.id, name).value }),
    getShaderInfoLog: s => log('GetShaderInfoLog', s),
    getProgramInfoLog: p => log('GetProgramInfoLog', p),
    uniform1i: (u, x) => call('Uniform1i', u.at, x),
    uniform1fv: (u, a, at, n) => call('Uniform1fv', u.at, n, slice(a, at, n)),
    uniform2fv: (u, a, at, n) => call('Uniform2fv', u.at, n / 2, slice(a, at, n)),
    uniform3fv: (u, a, at, n) => call('Uniform3fv', u.at, n / 3, slice(a, at, n)),
    uniform4fv: (u, a, at, n) => call('Uniform4fv', u.at, n / 4, slice(a, at, n)),
    uniformMatrix4fv: (u, t, a, at, n) => call('UniformMatrix4fv', u.at, n / 16, +t, slice(a, at, n)),
    bindFramebuffer: (t, o) => call('BindFramebuffer', t, id(o)),
    framebufferTexture2D: (t, p, k, o, l) => call('FramebufferTexture2D', t, p, k, id(o), l),
    bindRenderbuffer: (t, o) => call('BindRenderbuffer', t, id(o)),
    framebufferRenderbuffer: (t, p, k, o) => call('FramebufferRenderbuffer', t, p, k, id(o)),
    checkFramebufferStatus: t => call('CheckFramebufferStatus', t).value,
    readPixels: (x, y, w, h, f, t, to) => { to.set(call('ReadPixels', x, y, w, h, f, t, OUT(w * h * 4)).out.subarray(0, w * h * 4)); },
    beginQuery: (t, q) => call('BeginQuery', t, q.id),
    getQueryParameter: (q, what) => call('GetQueryObjectuiv', q.id, what, OUT(4)).out.readUInt32LE(0),
    getParameter: what => call('GetIntegerv', what, OUT(16)).out.readInt32LE(0),
    getExtension: name => {
      if (!EXTENSIONS[name]) throw new Error('unknown extension ' + name);
      const list = call('GetStringi', 0x1F03, 0); void list;
      call('RequestExtensionANGLE', EXTENSIONS[name][0]);
      const bad = errors.findIndex(e => e.startsWith('RequestExtensionANGLE'));
      if (bad >= 0) { errors.splice(bad, 1); return null; }
      return EXTENSION_VALUES[name] ?? {};
    },
    isContextLost: () => false,
  });
  return { gl: strict(methods), errors, close: () => child.kill() };
}
