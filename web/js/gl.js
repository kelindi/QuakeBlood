// Draws what the render package asks for, with WebGL2. It makes no decisions about looks: every number
// it follows is documented in render/drawlist.blood, render/targets.blood and render/uniforms.blood.
//
//   const back = createBackend(canvas, { programSource, onProblem, onQuery, onPixels, onLost, onRestored });
//   back.gpu                               what Targets.build should know about this machine
//   back.setTargets(images, buffers)       Targets.images and Targets.buffers, whenever version changes
//   back.receive(image, width, height, wire, pixels)     Images.uploads, "wire" being Upload.wire
//   back.upload(image, width, height, pixels, { mipmap, clamp, half })     the same for plain pixels
//   back.fail(image)                       a picture that could not be loaded shows image 0 instead
//   back.uploadMesh(mesh, vertices, indices), back.freeMesh(mesh)
//   back.draw(planes)                      one Frame; see framePlanes
//
// programSource(program, defines) returns { name, defines } from program_name and program_defines.

import { SHADERS } from './gl_shaders.js';

export const VERTEX_WORDS = 16, PASS_WORDS = 13, DRAW_WORDS = 9, VIEW_WORDS = 16, IMAGE_WORDS = 6, TARGET_WORDS = 8;
const NONE = 0xffffffff;

// uniform_t, in order, and how many words each value takes
export const UNIFORMS = [
  'u_DiffuseMap', 'u_LightMap', 'u_NormalMap', 'u_DeluxeMap', 'u_SpecularMap', 'u_TextureMap', 'u_LevelsMap',
  'u_CubeMap', 'u_ScreenImageMap', 'u_ScreenDepthMap', 'u_ShadowMap', 'u_ShadowMap2', 'u_ShadowMap3',
  'u_ShadowMap4', 'u_ShadowMvp', 'u_ShadowMvp2', 'u_ShadowMvp3', 'u_ShadowMvp4', 'u_EnableTextures',
  'u_DiffuseTexMatrix0', 'u_DiffuseTexMatrix1', 'u_DiffuseTexMatrix2', 'u_DiffuseTexMatrix3',
  'u_DiffuseTexMatrix4', 'u_DiffuseTexMatrix5', 'u_DiffuseTexMatrix6', 'u_DiffuseTexMatrix7', 'u_TCGen0',
  'u_TCGen0Vector0', 'u_TCGen0Vector1', 'u_DeformGen', 'u_DeformParams', 'u_ColorGen', 'u_AlphaGen', 'u_Color',
  'u_BaseColor', 'u_VertColor', 'u_DlightInfo', 'u_LightForward', 'u_LightUp', 'u_LightRight', 'u_LightOrigin',
  'u_ModelLightDir', 'u_LightRadius', 'u_AmbientLight', 'u_DirectedLight', 'u_PortalRange', 'u_FogDistance',
  'u_FogDepth', 'u_FogEyeT', 'u_FogColorMask', 'u_ModelMatrix', 'u_ModelViewProjectionMatrix', 'u_Time',
  'u_VertexLerp', 'u_NormalScale', 'u_SpecularScale', 'u_ViewInfo', 'u_ViewOrigin', 'u_LocalViewOrigin',
  'u_ViewForward', 'u_ViewLeft', 'u_ViewUp', 'u_InvTexRes', 'u_AutoExposureMinMax', 'u_ToneMinAvgMaxLinear',
  'u_PrimaryLightOrigin', 'u_PrimaryLightColor', 'u_PrimaryLightAmbient', 'u_PrimaryLightRadius', 'u_CubeMapInfo',
  'u_AlphaTest', 'u_BoneMatrix', 'u_Greyscale',
];
export const UNIFORM_WORDS = [
  1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 16, 16, 16, 16, 4, 4, 4, 4, 4, 4, 4, 4, 4, 1, 3, 3, 1, 5, 1, 1, 4, 4,
  4, 4, 3, 3, 3, 4, 3, 1, 3, 3, 1, 4, 4, 1, 4, 16, 16, 1, 1, 4, 4, 4, 3, 3, 3, 3, 3, 2, 2, 3, 4, 3, 3, 1, 4, 1, 0,
  1,
];

// The texture unit behind each sampler, and which word of a Pass names the image for a unit.
const UNITS = {
  u_DiffuseMap: 0, u_LightMap: 1, u_NormalMap: 2, u_DeluxeMap: 3, u_SpecularMap: 4, u_ShadowMap: 5, u_CubeMap: 6,
  u_TextureMap: 0, u_LevelsMap: 1, u_ScreenImageMap: 0, u_ScreenDepthMap: 0,
  u_ShadowMap2: 3, u_ShadowMap3: 1, u_ShadowMap4: 6,
};
const UNITS_OF = { pshadow: { u_ShadowMap: 0 }, depthblur: { u_ScreenDepthMap: 1 } };
const UNIT_WORD = [0, 7, 8, 9, 10, 11, 12];

const ATTRIBUTES = [
  ['attr_Position', 0], ['attr_TexCoord0', 1], ['attr_TexCoord1', 2], ['attr_Tangent', 3], ['attr_Normal', 4],
  ['attr_Color', 5], ['attr_ColorHigh', 5], ['attr_ColorLow', 6], ['attr_LightDirection', 7],
];

// GLS_*
const DEPTHMASK = 0x100, REVSUBTRACT = 0x200, LINE = 0x1000, NO_DEPTH_TEST = 0x10000, DEPTH_EQUAL = 0x20000, DEPTH_GREATER = 0x40000;
// DRAW_*
const HACK = 1, OFFSET = 2, SKY = 4, NEAREST = 8, LINES = 16, STENCIL_UP = 32, STENCIL_DOWN = 64, STENCIL_TEST = 128, COUNT = 256;
const STENCIL_BITS = STENCIL_UP | STENCIL_DOWN | STENCIL_TEST | COUNT | 0xff0000;
// VIEW_*
const CLEAR_DEPTH = 1, CLEAR_COLOR = 2, CLEAR_STENCIL = 8, COPY_COLOR = 16, COPY_DEPTH = 32, COPY_LINEAR = 64, KEEP_RED = 128,
  KEEP_GREEN = 256, KEEP_BLUE = 512, KEEP_ALPHA = 1024, DEPTH_CLAMP = 2048, MIPMAPS = 4096, QUERY_BEGIN = 8192, QUERY_END = 16384,
  READ = 32768, WHOLE = 65536;
const KEEP_ALL = KEEP_RED | KEEP_GREEN | KEEP_BLUE | KEEP_ALPHA;
// TARGET_IMAGE_*
const CUBE = 1, MIPMAP = 2, COMPARE = 4, FILL = 8;

// A Frame as typed arrays over WebAssembly memory. "pointer" is the address of seven (address, length) pairs
// of u32, for vertices, indices, passes, draws, matrices, uniforms and views in that order.
export function framePlanes(buffer, pointer) {
  const h = new Uint32Array(buffer, pointer, 14), words = [VERTEX_WORDS, 1, PASS_WORDS, DRAW_WORDS, 1, 1, VIEW_WORDS];
  const plane = i => new Uint32Array(buffer, h[i * 2], h[i * 2 + 1] * words[i]);
  const f32 = p => new Float32Array(p.buffer, p.byteOffset, p.length);
  const views = plane(6), uniforms = plane(5);
  return {
    vertices: plane(0), indices: plane(1), passes: plane(2), draws: plane(3), matrices: f32(plane(4)),
    uniforms, uniformsF: f32(uniforms), uniformsI: new Int32Array(uniforms.buffer, uniforms.byteOffset, uniforms.length),
    views, viewsF: f32(views),
  };
}

export function createBackend(canvas, hooks = {}) {
  // Everything is drawn into targets and copied to the canvas at the end, so it needs no depth of its own.
  const gl = canvas.getContext('webgl2', {
    alpha: false, depth: false, stencil: false, antialias: false, preserveDrawingBuffer: false, powerPreference: 'high-performance',
  });
  if (!gl) throw new Error('This browser has no WebGL2');
  const problem = hooks.onProblem ?? (text => console.error(text));

  // What survives a lost context, and what does not.
  const images = new Map(); // number -> { texture, target, width, height, mipmap, clamp, ready }
  const meshes = new Map();
  let targetImages = [], buffers = [], filter = { min: 'GL_LINEAR_MIPMAP_LINEAR', anisotropy: 1 };
  let lost = false, live;

  // ---- setting up

  function start() {
    const floats = !!gl.getExtension('EXT_color_buffer_float');
    live = {
      programs: new Map(), dynamic: null, queries: new Map(), idle: [], query: null, state: {}, bound: [], framebuffers: [],
      floatLinear: !!gl.getExtension('OES_texture_float_linear'),
      anisotropic: gl.getExtension('EXT_texture_filter_anisotropic'),
      clamp: gl.getExtension('EXT_depth_clamp'),
      blocks: ['WEBGL_compressed_texture_s3tc', 'WEBGL_compressed_texture_s3tc_srgb', 'EXT_texture_compression_rgtc', 'EXT_texture_compression_bptc']
        .map(name => gl.getExtension(name)),
      clear: solidTexture(gl.TEXTURE_2D, [0, 0, 0, 0]),
      white: solidTexture(gl.TEXTURE_2D, [255, 255, 255, 255]),
      blackCube: solidTexture(gl.TEXTURE_CUBE_MAP, [0, 0, 0, 255]),
      noShadow: shadowStandIn(),
    };
    live.dynamic = makeMesh();
    back.gpu = {
      floatTargets: floats,
      maxSamples: gl.getParameter(gl.MAX_SAMPLES),
      maxSize: gl.getParameter(gl.MAX_TEXTURE_SIZE),
      depthClamp: !!live.clamp,
      // Images.blocks: the BLOCKS_* bits
      blocks: live.blocks.reduce((bits, e, i) => bits | (e ? 1 << i : 0), 0),
      maxAnisotropy: live.anisotropic ? gl.getParameter(live.anisotropic.MAX_TEXTURE_MAX_ANISOTROPY_EXT) : 1,
    };
    gl.pixelStorei(gl.UNPACK_ALIGNMENT, 1);
    gl.polygonOffset(back.offsetFactor, back.offsetUnits);
    gl.depthFunc(gl.LEQUAL);
    gl.enable(gl.DEPTH_TEST);
  }

  function solidTexture(target, rgba) {
    const texture = gl.createTexture(), data = new Uint8Array(rgba);
    gl.activeTexture(gl.TEXTURE0);
    gl.bindTexture(target, texture);
    const faces = target === gl.TEXTURE_CUBE_MAP ? 6 : 1;
    for (let i = 0; i < faces; i++) {
      gl.texImage2D(faces === 6 ? gl.TEXTURE_CUBE_MAP_POSITIVE_X + i : target, 0, gl.RGBA8, 1, 1, 0, gl.RGBA, gl.UNSIGNED_BYTE, data);
    }
    gl.texParameteri(target, gl.TEXTURE_MIN_FILTER, gl.NEAREST);
    gl.texParameteri(target, gl.TEXTURE_MAG_FILTER, gl.NEAREST);
    return texture;
  }

  // sampler2DShadow must never be given an ordinary texture
  function shadowStandIn() {
    const texture = gl.createTexture();
    gl.bindTexture(gl.TEXTURE_2D, texture);
    gl.texImage2D(gl.TEXTURE_2D, 0, gl.DEPTH_COMPONENT24, 1, 1, 0, gl.DEPTH_COMPONENT, gl.UNSIGNED_INT, new Uint32Array([NONE]));
    compare(gl.TEXTURE_2D);
    return texture;
  }

  function compare(target) {
    gl.texParameteri(target, gl.TEXTURE_COMPARE_MODE, gl.COMPARE_REF_TO_TEXTURE);
    gl.texParameteri(target, gl.TEXTURE_COMPARE_FUNC, gl.LEQUAL);
    gl.texParameteri(target, gl.TEXTURE_MIN_FILTER, gl.LINEAR);
    gl.texParameteri(target, gl.TEXTURE_MAG_FILTER, gl.LINEAR);
    gl.texParameteri(target, gl.TEXTURE_WRAP_S, gl.CLAMP_TO_EDGE);
    gl.texParameteri(target, gl.TEXTURE_WRAP_T, gl.CLAMP_TO_EDGE);
  }

  canvas.addEventListener('webglcontextlost', event => {
    event.preventDefault(); // or it never comes back
    lost = true;
    images.clear();
    meshes.clear();
    hooks.onLost?.();
  });
  // The engine then calls Images.restore, sends its meshes again and rebuilds its targets.
  canvas.addEventListener('webglcontextrestored', () => {
    lost = false;
    start();
    hooks.onRestored?.();
  });

  // ---- images

  function textureUnit(unit) {
    if (live.state.unit !== unit) { gl.activeTexture(gl.TEXTURE0 + unit); live.state.unit = unit; }
  }

  function bind(unit, target, texture) {
    if (live.bound[unit] === texture) return;
    textureUnit(unit);
    gl.bindTexture(target, texture);
    live.bound[unit] = texture;
  }

  function edit(im) {
    live.bound[0] = undefined;
    bind(0, im.target, im.texture);
  }

  // GL_TextureMode: the filters of a mipmapped picture
  function setFilter(im) {
    const min = im.mipmap ? filter.min : 'GL_LINEAR', mag = min.startsWith('GL_LINEAR') ? 'GL_LINEAR' : 'GL_NEAREST';
    gl.texParameteri(im.target, gl.TEXTURE_MIN_FILTER, gl[min.slice(3)]);
    gl.texParameteri(im.target, gl.TEXTURE_MAG_FILTER, gl[mag.slice(3)]);
    const a = live.anisotropic;
    if (a && im.mipmap) gl.texParameterf(im.target, a.TEXTURE_MAX_ANISOTROPY_EXT, Math.min(filter.anisotropy, back.gpu.maxAnisotropy));
  }

  function setWrap(target, clamp) {
    const wrap = clamp ? gl.CLAMP_TO_EDGE : gl.REPEAT;
    gl.texParameteri(target, gl.TEXTURE_WRAP_S, wrap);
    gl.texParameteri(target, gl.TEXTURE_WRAP_T, wrap);
  }

  function upload(number, width, height, pixels, { mipmap = false, clamp = false, half = false } = {}) {
    receive(number, width, height, (mipmap ? 1 : 0) | (clamp ? 2 : 0) | 1 << 8 | (half ? 1 : 0) << 16, pixels);
  }

  // The formats of Upload.wire: how GL keeps each, and how its pixels are laid out.
  function pixelFormat(format) {
    switch (format) {
      case 0: return [gl.RGBA8, gl.UNSIGNED_BYTE];
      case 1: return [gl.RGBA16F, gl.HALF_FLOAT];
      case 2: return [gl.SRGB8_ALPHA8, gl.UNSIGNED_BYTE];
      case 3: return [gl.RGBA8_SNORM, gl.BYTE];
      case 4: return [gl.RGB5_A1, gl.UNSIGNED_BYTE];
      case 5: return [gl.RGBA4, gl.UNSIGNED_BYTE];
    }
    throw new Error('unknown pixel format ' + format);
  }

  // Compressed ones: the constant, and the bytes of a block of 4 by 4 pixels.
  function blockFormat(format) {
    const [s3tc, srgb, rgtc, bptc] = live.blocks;
    switch (format) {
      case 8: return [s3tc?.COMPRESSED_RGB_S3TC_DXT1_EXT, 8];
      case 9: return [srgb?.COMPRESSED_SRGB_S3TC_DXT1_EXT, 8];
      case 10: return [s3tc?.COMPRESSED_RGBA_S3TC_DXT3_EXT, 16];
      case 11: return [srgb?.COMPRESSED_SRGB_ALPHA_S3TC_DXT3_EXT, 16];
      case 12: return [s3tc?.COMPRESSED_RGBA_S3TC_DXT5_EXT, 16];
      case 13: return [srgb?.COMPRESSED_SRGB_ALPHA_S3TC_DXT5_EXT, 16];
      case 14: return [rgtc?.COMPRESSED_RED_RGTC1_EXT, 8];
      case 15: return [rgtc?.COMPRESSED_SIGNED_RED_RGTC1_EXT, 8];
      case 16: return [rgtc?.COMPRESSED_RED_GREEN_RGTC2_EXT, 16];
      case 17: return [rgtc?.COMPRESSED_SIGNED_RED_GREEN_RGTC2_EXT, 16];
      case 18: return [bptc?.COMPRESSED_RGB_BPTC_UNSIGNED_FLOAT_EXT, 16];
      case 19: return [bptc?.COMPRESSED_RGB_BPTC_SIGNED_FLOAT_EXT, 16];
      case 20: return [bptc?.COMPRESSED_RGBA_BPTC_UNORM_EXT, 16];
      case 21: return [bptc?.COMPRESSED_SRGB_ALPHA_BPTC_UNORM_EXT, 16];
    }
    throw new Error('unknown block format ' + format);
  }

  // R_CreateImage2's half of the work: takes one Upload. "wire" is its Upload.wire.
  function receive(number, width, height, wire, pixels) {
    if (lost) return;
    const mipmap = !!(wire & 1), clamp = !!(wire & 2), cube = !!(wire & 8), levels = Math.max(1, wire >>> 8 & 255), format = wire >>> 16;
    let im = images.get(number);
    const same = im && !im.fromTargets && im.width === width && im.height === height && im.wire === wire && levels === 1 && !cube && format < 8;
    if (!same) {
      if (im?.texture) gl.deleteTexture(im.texture);
      im = { texture: gl.createTexture(), target: cube ? gl.TEXTURE_CUBE_MAP : gl.TEXTURE_2D, width, height, mipmap, clamp, wire };
      images.set(number, im);
    }
    edit(im);
    const [internal, detail] = format < 8 ? pixelFormat(format) : blockFormat(format);
    if (!internal) throw new Error('image ' + number + ' has a compressed format that Images.blocks does not allow');
    let at = 0;
    for (let face = 0; face < (cube ? 6 : 1); face++) for (let level = 0; level < levels; level++) {
      const w = Math.max(1, width >> level), h = Math.max(1, height >> level), side = cube ? gl.TEXTURE_CUBE_MAP_POSITIVE_X + face : im.target;
      const size = format < 8 ? w * h * (format === 1 ? 8 : 4) : Math.ceil(w / 4) * Math.ceil(h / 4) * detail;
      let data = levels === 1 && !cube ? pixels : pixels.subarray(at, at + size);
      at += size;
      if (format >= 8) { gl.compressedTexImage2D(side, level, internal, w, h, 0, data); continue; }
      if (format === 1) data = new Uint16Array(data.buffer, data.byteOffset, data.byteLength >> 1);
      if (format === 3) data = new Int8Array(data.buffer, data.byteOffset, data.byteLength);
      if (same) gl.texSubImage2D(side, level, 0, 0, w, h, gl.RGBA, detail, data);
      else gl.texImage2D(side, level, internal, w, h, 0, gl.RGBA, detail, data);
    }
    if (!same) {
      setFilter(im);
      setWrap(im.target, clamp);
      if (levels > 1) gl.texParameteri(im.target, gl.TEXTURE_MAX_LEVEL, levels - 1);
    }
    if (mipmap && levels === 1) gl.generateMipmap(im.target);
  }

  function fail(number) {
    const im = images.get(number);
    if (im?.texture) gl.deleteTexture(im.texture);
    images.set(number, { failed: true });
  }

  function free(number) {
    const im = images.get(number);
    if (im?.texture) gl.deleteTexture(im.texture);
    images.delete(number);
  }

  // The texture to bind for an image number and a kind of sampler.
  function lookup(number, kind) {
    if (kind === 'cube') {
      const im = images.get(number);
      return (im?.target === gl.TEXTURE_CUBE_MAP ? im.texture : targetTexture(number)) ?? live.blackCube;
    }
    if (kind === 'shadow') return images.get(number)?.texture ?? targetTexture(number) ?? live.noShadow;
    if (number === NONE) return live.white;
    let im = images.get(number);
    if (im?.failed) im = images.get(0);
    // still on its way: draw nothing much
    return im?.texture ?? targetTexture(number) ?? live.clear;
  }

  // ---- render targets

  function formats(format) {
    switch (format) {
      case 1: return [gl.RGBA8, gl.RGBA, gl.UNSIGNED_BYTE];
      case 2: return [gl.RGBA16F, gl.RGBA, gl.HALF_FLOAT];
      case 3: return [gl.R32F, gl.RED, gl.FLOAT];
      case 4: return [gl.DEPTH_COMPONENT24, gl.DEPTH_COMPONENT, gl.UNSIGNED_INT];
      case 5: return [gl.DEPTH24_STENCIL8, gl.DEPTH_STENCIL, gl.UNSIGNED_INT_24_8];
    }
    throw new Error('unknown target format ' + format);
  }

  function setTargets(imageWords, bufferWords) {
    if (lost) return;
    for (const f of live.framebuffers) if (f) {
      gl.deleteFramebuffer(f.id);
      if (f.color) gl.deleteRenderbuffer(f.color);
      if (f.depth) gl.deleteRenderbuffer(f.depth);
    }
    const old = targetImages;
    live.framebuffers = [];
    live.state.framebuffer = undefined;
    live.programs.forEach(p => p && gl.deleteProgram(p.id));
    live.programs.clear(); // their text depends on the settings and the canvas's size
    live.state.program = undefined;
    targetImages = [];
    buffers = [];
    for (let i = 0; i < imageWords.length; i += IMAGE_WORDS) targetImages[imageWords[i]] = Array.from(imageWords.subarray(i + 1, i + IMAGE_WORDS));
    // a cubemap that was drawn earlier keeps its picture
    old.forEach((spec, number) => { if (String(spec) !== String(targetImages[number]) || !(spec[3] & MIPMAP)) free(number); });
    for (let i = 0; i < bufferWords.length; i += TARGET_WORDS) buffers.push(Array.from(bufferWords.subarray(i, i + TARGET_WORDS)));
  }

  // Makes a target's image when it is first needed.
  function targetTexture(number) {
    const spec = targetImages[number];
    if (!spec) return undefined;
    const [format, width, height, flags, fill] = spec, [internal, layout, type] = formats(format);
    const target = flags & CUBE ? gl.TEXTURE_CUBE_MAP : gl.TEXTURE_2D;
    const im = { texture: gl.createTexture(), target, width, height, mipmap: !!(flags & MIPMAP), fromTargets: true };
    images.set(number, im);
    const unit = live.state.unit;
    edit(im);
    gl.texStorage2D(target, im.mipmap ? 1 + Math.floor(Math.log2(Math.max(width, height))) : 1, internal, width, height);
    if (flags & FILL) {
      const bytes = [fill & 255, fill >> 8 & 255, fill >> 16 & 255, fill >>> 24];
      const data = new Uint8Array(width * height * 4).map((_, i) => bytes[i & 3]);
      if (format === 1) gl.texSubImage2D(target, 0, 0, 0, width, height, layout, type, data);
      else gl.texSubImage2D(target, 0, 0, 0, width, height, layout, gl.FLOAT, Float32Array.from(data, b => b / 255));
    }
    const smooth = format <= 2 || format === 3 && live.floatLinear;
    gl.texParameteri(target, gl.TEXTURE_MIN_FILTER, im.mipmap ? gl.LINEAR_MIPMAP_LINEAR : smooth ? gl.LINEAR : gl.NEAREST);
    gl.texParameteri(target, gl.TEXTURE_MAG_FILTER, smooth ? gl.LINEAR : gl.NEAREST);
    setWrap(target, true);
    if (flags & COMPARE) compare(target);
    if (unit !== undefined) textureUnit(unit);
    return im.texture;
  }

  function framebuffer(number) {
    if (number === 0) return null;
    const known = live.framebuffers[number];
    if (known) return known.id;
    const spec = buffers[number];
    if (!spec || !spec[4]) { problem('draw list names target ' + number + ', which these settings do not have'); return undefined; }
    const [color, depth, colorFormat, depthFormat, width, height, samples] = spec;
    const f = live.framebuffers[number] = { id: gl.createFramebuffer(), cube: false };
    const attach = (point, image, format) => {
      if (image !== NONE) {
        const texture = images.get(image)?.texture ?? targetTexture(image);
        gl.bindFramebuffer(gl.FRAMEBUFFER, f.id);
        gl.framebufferTexture2D(gl.FRAMEBUFFER, point, gl.TEXTURE_2D, texture, 0);
        return null;
      }
      const buffer = gl.createRenderbuffer();
      gl.bindRenderbuffer(gl.RENDERBUFFER, buffer);
      if (samples) gl.renderbufferStorageMultisample(gl.RENDERBUFFER, samples, formats(format)[0], width, height);
      else gl.renderbufferStorage(gl.RENDERBUFFER, formats(format)[0], width, height);
      gl.framebufferRenderbuffer(gl.FRAMEBUFFER, point, gl.RENDERBUFFER, buffer);
      return buffer;
    };
    gl.bindFramebuffer(gl.FRAMEBUFFER, f.id);
    live.state.framebuffer = f.id;
    if (color !== NONE || colorFormat) f.color = attach(gl.COLOR_ATTACHMENT0, color, colorFormat);
    else f.cube = true;
    if (depth !== NONE || depthFormat) {
      const format = depth !== NONE ? targetImages[depth][0] : depthFormat;
      f.depth = attach(format === 5 ? gl.DEPTH_STENCIL_ATTACHMENT : gl.DEPTH_ATTACHMENT, depth, depthFormat);
    }
    if (!f.cube) checkFramebuffer(number);
    return f.id;
  }

  function checkFramebuffer(number) {
    const status = gl.checkFramebufferStatus(gl.FRAMEBUFFER);
    if (status !== gl.FRAMEBUFFER_COMPLETE && !gl.isContextLost()) problem('target ' + number + ' is incomplete: 0x' + status.toString(16));
  }

  function useTarget(number, face) {
    const id = framebuffer(number);
    if (id === undefined) return false;
    if (live.state.framebuffer !== id) { gl.bindFramebuffer(gl.FRAMEBUFFER, id); live.state.framebuffer = id; }
    const f = live.framebuffers[number];
    if (number && f.cube && f.face !== face) {
      const image = face >>> 3, texture = images.get(image)?.texture ?? targetTexture(image);
      gl.framebufferTexture2D(gl.FRAMEBUFFER, gl.COLOR_ATTACHMENT0, gl.TEXTURE_CUBE_MAP_POSITIVE_X + (face & 7), texture, 0);
      f.face = face;
      checkFramebuffer(number);
    }
    return true;
  }

  // ---- geometry

  function makeMesh() {
    const m = { vao: gl.createVertexArray(), vertices: gl.createBuffer(), indices: gl.createBuffer(), lines: null, count: 0 };
    gl.bindVertexArray(m.vao);
    gl.bindBuffer(gl.ARRAY_BUFFER, m.vertices);
    gl.bindBuffer(gl.ELEMENT_ARRAY_BUFFER, m.indices);
    const stride = VERTEX_WORDS * 4;
    const at = (index, size, type, normalized, offset) => {
      gl.enableVertexAttribArray(index);
      gl.vertexAttribPointer(index, size, type, normalized, stride, offset);
    };
    at(0, 3, gl.FLOAT, false, 0);
    at(4, 3, gl.FLOAT, false, 12);
    at(1, 2, gl.FLOAT, false, 24);
    at(2, 2, gl.FLOAT, false, 32);
    at(5, 4, gl.UNSIGNED_BYTE, true, 40);
    at(3, 4, gl.SHORT, true, 44);
    at(7, 4, gl.SHORT, true, 52);
    at(6, 4, gl.UNSIGNED_BYTE, true, 60);
    gl.bindVertexArray(null);
    return m;
  }

  function fillMesh(m, vertices, indices, usage) {
    gl.bindVertexArray(m.vao);
    live.state.mesh = undefined;
    gl.bindBuffer(gl.ARRAY_BUFFER, m.vertices);
    gl.bufferData(gl.ARRAY_BUFFER, vertices, usage);
    gl.bindBuffer(gl.ELEMENT_ARRAY_BUFFER, m.indices);
    gl.bufferData(gl.ELEMENT_ARRAY_BUFFER, indices, usage);
    m.count = indices.length;
    m.lined = false;
  }

  // Number 0 is the frame's own geometry. "vertices" is any typed array of whole Vertex records.
  function uploadMesh(number, vertices, indices) {
    if (lost) return;
    if (number === 0) throw new Error('mesh 0 is the dynamic buffer');
    let m = meshes.get(number);
    if (!m) meshes.set(number, m = makeMesh());
    fillMesh(m, vertices, indices, gl.STATIC_DRAW);
  }

  function freeMesh(number) {
    const m = meshes.get(number);
    if (!m) return;
    gl.deleteVertexArray(m.vao);
    for (const b of [m.vertices, m.indices, m.lines]) if (b) gl.deleteBuffer(b);
    meshes.delete(number);
  }

  // GL_LINE polygon mode: the three edges of each triangle, at twice the triangle's place in the index buffer.
  function useLines(m) {
    if (!m.lines) m.lines = gl.createBuffer();
    if (!m.lined) {
      const tri = m.source ?? new Uint32Array(m.count), out = new Uint32Array(m.count * 2);
      if (!m.source) gl.getBufferSubData(gl.ELEMENT_ARRAY_BUFFER, 0, tri);
      for (let i = 0; i + 2 < m.count; i += 3) {
        const [a, b, c] = [tri[i], tri[i + 1], tri[i + 2]], o = i * 2;
        out[o] = a; out[o + 1] = b; out[o + 2] = b; out[o + 3] = c; out[o + 4] = c; out[o + 5] = a;
      }
      gl.bindBuffer(gl.ELEMENT_ARRAY_BUFFER, m.lines);
      gl.bufferData(gl.ELEMENT_ARRAY_BUFFER, out, gl.DYNAMIC_DRAW);
      m.lined = true;
    } else gl.bindBuffer(gl.ELEMENT_ARRAY_BUFFER, m.lines);
  }

  // ---- programs

  function compile(type, name, defines) {
    const vertex = type === gl.VERTEX_SHADER, shader = gl.createShader(type);
    gl.shaderSource(shader, shaderText(vertex, name, defines));
    gl.compileShader(shader);
    return shader;
  }

  function getProgram(program, defines) {
    const key = program * 65536 + defines;
    let p = live.programs.get(key);
    if (p !== undefined) return p;
    const { name, defines: text } = hooks.programSource(program, defines);
    const id = gl.createProgram(), shaders = [compile(gl.VERTEX_SHADER, name, text), compile(gl.FRAGMENT_SHADER, name, text)];
    for (const s of shaders) gl.attachShader(id, s);
    for (const [attribute, index] of ATTRIBUTES) gl.bindAttribLocation(id, index, attribute);
    gl.linkProgram(id);
    if (!gl.getProgramParameter(id, gl.LINK_STATUS)) {
      if (!gl.isContextLost()) {
        const logs = shaders.map(s => gl.getShaderInfoLog(s)).concat(gl.getProgramInfoLog(id)).filter(Boolean).join('\n');
        problem('GLSL program ' + name + ' (' + defines + ') does not work:\n' + logs);
      }
      live.programs.set(key, null); // say so once, then leave its passes out
      return null;
    }
    for (const s of shaders) gl.deleteShader(s);
    p = { id, samplers: [], set: [], mvp: null, matrix: -1 };
    gl.useProgram(id);
    live.state.program = p;
    for (let i = 0, n = gl.getProgramParameter(id, gl.ACTIVE_UNIFORMS); i < n; i++) {
      const info = gl.getActiveUniform(id, i), base = info.name.replace('[0]', ''), at = gl.getUniformLocation(id, info.name);
      const kind = { [gl.SAMPLER_2D]: 'flat', [gl.SAMPLER_CUBE]: 'cube', [gl.SAMPLER_2D_SHADOW]: 'shadow' }[info.type];
      if (kind) {
        const unit = UNITS_OF[name]?.[base] ?? UNITS[base];
        if (unit === undefined) { problem(name + ' has an unknown sampler ' + base); continue; }
        gl.uniform1i(at, unit);
        p.samplers.push({ unit, word: UNIT_WORD[unit], kind, target: kind === 'cube' ? gl.TEXTURE_CUBE_MAP : gl.TEXTURE_2D });
      } else if (base === 'u_ModelViewProjectionMatrix') p.mvp = at;
      else {
        const number = UNIFORMS.indexOf(base);
        if (number < 0) problem(name + ' has an unknown uniform ' + base);
        else p.set[number] = { at, type: info.type };
      }
    }
    live.programs.set(key, p);
    return p;
  }

  function setUniforms(p, planes, from, words) {
    const { uniforms, uniformsF, uniformsI } = planes, end = from + words;
    for (let i = from; i < end;) {
      const number = uniforms[i++], size = UNIFORM_WORDS[number], u = p.set[number];
      if (size === undefined) throw new Error('bad uniform stream');
      // a program that does not use a value has no place for it
      if (u) switch (u.type) {
        case gl.INT: case gl.BOOL: gl.uniform1i(u.at, uniformsI[i]); break;
        case gl.FLOAT: gl.uniform1fv(u.at, uniformsF, i, size); break;
        case gl.FLOAT_VEC2: gl.uniform2fv(u.at, uniformsF, i, 2); break;
        case gl.FLOAT_VEC3: gl.uniform3fv(u.at, uniformsF, i, 3); break;
        case gl.FLOAT_VEC4: gl.uniform4fv(u.at, uniformsF, i, 4); break;
        case gl.FLOAT_MAT4: gl.uniformMatrix4fv(u.at, false, uniformsF, i, 16); break;
        default: throw new Error('uniform ' + UNIFORMS[number] + ' has an unexpected type');
      }
      i += size;
    }
  }

  // ---- state

  function toggle(cap, on) { if (on) gl.enable(cap); else gl.disable(cap); }

  // GL_State
  function setState(bits) {
    const s = live.state, diff = s.gls === undefined ? -1 : bits ^ s.gls;
    if (!diff) return;
    if (diff & (DEPTH_EQUAL | DEPTH_GREATER)) gl.depthFunc(bits & DEPTH_EQUAL ? gl.EQUAL : bits & DEPTH_GREATER ? gl.GREATER : gl.LEQUAL);
    if (diff & 0xff) {
      toggle(gl.BLEND, bits & 0xff);
      if (bits & 0xff) {
        const src = [gl.ONE, gl.ZERO, gl.ONE, gl.DST_COLOR, gl.ONE_MINUS_DST_COLOR, gl.SRC_ALPHA, gl.ONE_MINUS_SRC_ALPHA, gl.DST_ALPHA, gl.ONE_MINUS_DST_ALPHA, gl.SRC_ALPHA_SATURATE][bits & 15];
        const dst = [gl.ONE, gl.ZERO, gl.ONE, gl.SRC_COLOR, gl.ONE_MINUS_SRC_COLOR, gl.SRC_ALPHA, gl.ONE_MINUS_SRC_ALPHA, gl.DST_ALPHA, gl.ONE_MINUS_DST_ALPHA][bits >> 4 & 15];
        if (src === undefined || dst === undefined) throw new Error('GL_State: invalid blend state bits');
        gl.blendFunc(src, dst);
      }
    }
    if (diff & REVSUBTRACT) gl.blendEquation(bits & REVSUBTRACT ? gl.FUNC_REVERSE_SUBTRACT : gl.FUNC_ADD);
    if (diff & DEPTHMASK) gl.depthMask(!!(bits & DEPTHMASK));
    if (diff & NO_DEPTH_TEST) toggle(gl.DEPTH_TEST, !(bits & NO_DEPTH_TEST));
    s.gls = bits;
  }

  function setMask(keep) {
    if (live.state.keep === keep) return;
    gl.colorMask(!(keep & KEEP_RED), !(keep & KEEP_GREEN), !(keep & KEEP_BLUE), !(keep & KEEP_ALPHA));
    live.state.keep = keep;
  }

  // GL_Cull. Quake winds its triangles clockwise, so what it calls the front is GL's back.
  function setCull(cull) {
    if (live.state.cull === cull) return;
    toggle(gl.CULL_FACE, cull !== 2);
    if (cull !== 2) gl.cullFace(cull === 0 ? gl.FRONT : gl.BACK);
    live.state.cull = cull;
  }

  function setStencil(flags) {
    const bits = flags & STENCIL_BITS;
    if (live.state.stencil === bits) return;
    live.state.stencil = bits;
    toggle(gl.STENCIL_TEST, bits);
    if (bits & STENCIL_TEST) {
      gl.stencilFunc(gl.NOTEQUAL, 0, bits >>> 16 & 255 || 255);
      gl.stencilOp(gl.KEEP, gl.KEEP, gl.KEEP);
    } else if (bits & COUNT) {
      gl.stencilFunc(gl.ALWAYS, 0, 255);
      gl.stencilOp(gl.KEEP, gl.INCR, gl.INCR);
    } else if (bits) {
      gl.stencilFunc(gl.ALWAYS, 1, 255);
      gl.stencilOp(gl.KEEP, gl.KEEP, bits & STENCIL_UP ? gl.INCR : gl.DECR);
    }
  }

  function setDrawFlags(flags) {
    const s = live.state, range = flags & (HACK | SKY | NEAREST), offset = flags & OFFSET;
    if (s.range !== range) {
      gl.depthRange(range & SKY ? 1 : 0, range & SKY ? 1 : range & NEAREST ? 0 : range & HACK ? 0.3 : 1);
      s.range = range;
    }
    if (s.offset !== offset) { toggle(gl.POLYGON_OFFSET_FILL, offset); s.offset = offset; }
    setStencil(flags);
  }

  // ---- occlusion queries

  function endQuery() {
    if (live.query) gl.endQuery(gl.ANY_SAMPLES_PASSED);
    live.query = null;
  }

  function beginQuery(number) {
    endQuery();
    live.query = live.idle.pop() ?? gl.createQuery();
    gl.beginQuery(gl.ANY_SAMPLES_PASSED, live.query);
    live.queries.set(number, live.query);
  }

  function collectQueries() {
    for (const [number, query] of live.queries) {
      if (!gl.getQueryParameter(query, gl.QUERY_RESULT_AVAILABLE)) continue;
      const seen = !!gl.getQueryParameter(query, gl.QUERY_RESULT);
      live.queries.delete(number);
      live.idle.push(query);
      hooks.onQuery?.(number, seen);
    }
  }

  // ---- drawing

  function beginView(planes, view) {
    const at = view * VIEW_WORDS, u = planes.views, f = planes.viewsF;
    const [x, y, width, height] = [f[at], f[at + 1], f[at + 2], f[at + 3]], flags = u[at + 4], source = u[at + 10], face = u[at + 15];
    if (flags & QUERY_END) endQuery();
    if (flags & (COPY_COLOR | COPY_DEPTH)) return copy(flags, u[at + 8], source, x, y, width, height, f, at + 11);
    if (!useTarget(u[at + 8], face)) return false;
    if (flags & READ) return read(source, x, y, width, height);
    if (flags & MIPMAPS) {
      const im = images.get(face >>> 3);
      if (im?.mipmap) { edit(im); gl.generateMipmap(im.target); }
    }
    gl.viewport(x, y, width, height);
    if (live.state.scissor !== true) { gl.enable(gl.SCISSOR_TEST); live.state.scissor = true; }
    gl.scissor(x, y, width, height);
    setMask(flags & KEEP_ALL);
    if (live.clamp) toggle(live.clamp.DEPTH_CLAMP_EXT, flags & DEPTH_CLAMP);
    let clear = 0;
    if (flags & CLEAR_COLOR) { gl.clearColor(f[at + 5], f[at + 6], f[at + 7], f[at + 9]); clear |= gl.COLOR_BUFFER_BIT; }
    if (flags & CLEAR_DEPTH) { setState((live.state.gls ?? 0) | DEPTHMASK); clear |= gl.DEPTH_BUFFER_BIT; }
    if (flags & CLEAR_STENCIL) clear |= gl.STENCIL_BUFFER_BIT;
    if (clear) {
      if (flags & WHOLE) gl.disable(gl.SCISSOR_TEST);
      gl.clear(clear);
      if (flags & WHOLE) gl.enable(gl.SCISSOR_TEST);
    }
    if (flags & QUERY_BEGIN) beginQuery(source);
    return true;
  }

  // glBlitFramebuffer
  function copy(flags, to, from, x, y, width, height, f, at) {
    const read = framebuffer(from), draw = framebuffer(to);
    if (read === undefined || draw === undefined) return false;
    if (buffers[to]?.[6]) { problem('a copy into target ' + to + ', which is multisampled: browsers cannot do that'); return false; }
    gl.bindFramebuffer(gl.READ_FRAMEBUFFER, read);
    gl.bindFramebuffer(gl.DRAW_FRAMEBUFFER, draw);
    live.state.framebuffer = undefined;
    gl.disable(gl.SCISSOR_TEST);
    live.state.scissor = false;
    const bits = (flags & COPY_COLOR ? gl.COLOR_BUFFER_BIT : 0) | (flags & COPY_DEPTH ? gl.DEPTH_BUFFER_BIT : 0);
    const [sx, sy, sw, sh] = [f[at], f[at + 1], f[at + 2], f[at + 3]];
    gl.blitFramebuffer(sx, sy, sx + sw, sy + sh, x, y, x + width, y + height, bits, flags & COPY_LINEAR ? gl.LINEAR : gl.NEAREST);
    return false; // nothing can be drawn into a copy
  }

  function read(number, x, y, width, height) {
    const pixels = new Uint8Array(width * height * 4);
    gl.pixelStorei(gl.PACK_ALIGNMENT, 1);
    gl.readPixels(x, y, width, height, gl.RGBA, gl.UNSIGNED_BYTE, pixels);
    hooks.onPixels?.(number, pixels, width, height);
    return false;
  }

  function drawOne(planes, at) {
    const { draws, passes, matrices } = planes;
    const mesh = draws[at], first = draws[at + 1], count = draws[at + 2], firstPass = draws[at + 3], matrix = draws[at + 5], flags = draws[at + 7];
    const m = mesh === 0 ? live.dynamic : meshes.get(mesh);
    if (!m) { problem('draw list names mesh ' + mesh + ', which was never uploaded'); return; }
    if (first + count > m.count) { problem('draw list reads past the end of mesh ' + mesh + ': ' + first + ' + ' + count + ' of ' + m.count); return; }
    if (live.state.mesh !== m) { gl.bindVertexArray(m.vao); live.state.mesh = m; }
    setCull(draws[at + 6]);
    setDrawFlags(flags);
    const blind = flags & (STENCIL_UP | STENCIL_DOWN), keep = live.state.keep;
    if (blind) setMask(KEEP_ALL);
    for (let i = firstPass, end = firstPass + draws[at + 4]; i < end; i++) {
      const o = i * PASS_WORDS, p = getProgram(passes[o + 3], passes[o + 4]);
      if (!p) continue;
      if (live.state.program !== p) { gl.useProgram(p.id); live.state.program = p; }
      if (p.mvp && (p.matrix !== matrix || p.frame !== live.frame)) {
        gl.uniformMatrix4fv(p.mvp, false, matrices, matrix * 16, 16);
        p.matrix = matrix;
        p.frame = live.frame;
      }
      setUniforms(p, planes, passes[o + 5], passes[o + 6]);
      // finding a texture can mean making it, which uses unit 0, so find them all first
      for (const s of p.samplers) s.texture = lookup(passes[o + s.word], s.kind);
      for (const s of p.samplers) bind(s.unit, s.target, s.texture);
      setState(passes[o + 1]);
      if (passes[o + 1] & LINE) {
        useLines(m);
        gl.drawElements(gl.LINES, count * 2, gl.UNSIGNED_INT, first * 8);
        gl.bindBuffer(gl.ELEMENT_ARRAY_BUFFER, m.indices);
      } else gl.drawElements(flags & LINES ? gl.LINES : gl.TRIANGLES, count, gl.UNSIGNED_INT, first * 4);
    }
    if (blind) setMask(keep);
  }

  function draw(planes) {
    if (lost || gl.isContextLost()) return;
    live.frame = (live.frame ?? 0) + 1;
    collectQueries();
    fillMesh(live.dynamic, planes.vertices, planes.indices, gl.STREAM_DRAW);
    live.dynamic.source = planes.indices;
    const views = planes.views.length / VIEW_WORDS;
    let at = 0;
    for (let view = 0; view < views; view++) {
      const visible = beginView(planes, view);
      for (; at < planes.draws.length && planes.draws[at + 8] === view; at += DRAW_WORDS) if (visible) drawOne(planes, at);
    }
    if (at < planes.draws.length) problem('draw list has draws outside its views');
    endQuery();
    gl.bindVertexArray(null);
    live.state.mesh = undefined;
  }

  const back = {
    gl, gpu: null,
    // r_offsetfactor and r_offsetunits, read when the context starts
    offsetFactor: hooks.offsetFactor ?? -1, offsetUnits: hooks.offsetUnits ?? -2,
    setTargets, upload, receive, fail, free, uploadMesh, freeMesh, draw,
    // Compiles a permutation ahead of time.
    warm: (program, defines) => !lost && !!getProgram(program, defines),
    // r_textureMode, and r_ext_max_anisotropy where r_ext_texture_filter_anisotropic is on. False for a name GL does not have.
    setTextureMode(min, anisotropy = 1) {
      if (!['GL_NEAREST', 'GL_LINEAR', 'GL_NEAREST_MIPMAP_NEAREST', 'GL_LINEAR_MIPMAP_NEAREST', 'GL_NEAREST_MIPMAP_LINEAR', 'GL_LINEAR_MIPMAP_LINEAR'].includes(min)) return false;
      filter = { min, anisotropy: Math.max(1, anisotropy) };
      if (!lost) for (const im of images.values()) if (im.mipmap && !im.fromTargets) { edit(im); setFilter(im); }
      return true;
    },
    isLost: () => lost,
    // Makes every target these settings have, reporting any the browser refuses. Gives their number.
    checkTargets() {
      let made = 0;
      buffers.forEach((spec, number) => { if (number && spec[4]) { framebuffer(number); made++; } });
      return made;
    },
  };
  start();
  return back;
}

// What the engine's GLSL leaves to other parts of it. Each line: the file, what it says, what it says here.
const CHANGES = [
  // 16 bits a channel, as two attributes of 8 (Vertex.rgba and rgba_low)
  [/^(generic|lightall)_vp$/, 'attribute vec4 attr_Color;',
    'attribute vec4 attr_ColorHigh;\nattribute vec4 attr_ColorLow;\n#define attr_Color (attr_ColorHigh + attr_ColorLow * 0.00390625)'],
  // Settings.dlight_backs
  [/^dlight_vp$/, 'step(0.0, dot(dist, normal))', 'FACES_LIGHT', '#if defined(LIGHT_BACKS)\n#define FACES_LIGHT 1.0\n#else\n#define FACES_LIGHT step(0.0, dot(dist, normal))\n#endif\n'],
  // GLimp_SetGamma's table, after the picture has been rounded to the 8 bits of a display
  [/^greyscale_fp$/, 'gl_FragColor = color;', `#if defined(DISPLAY_GAMMA)
    vec3 shown = floor(clamp(color.rgb, 0.0, 1.0) * 255.0 + 0.5) / 255.0;
    color.rgb = floor(pow(shown, vec3(u_Color.r)) * 255.0 + 0.5) / 255.0;
#endif
    gl_FragColor = color;`, '#if defined(DISPLAY_GAMMA)\nuniform vec4 u_Color;\n#endif\n'],
];

// The whole text of one shader: GLSL_GetShaderHeader's OpenGL ES 3 case, then the engine's file.
export function shaderText(vertex, name, defines) {
  const file = name + (vertex ? '_vp' : '_fp');
  let source = SHADERS[file];
  if (source === undefined) throw new Error('there is no GLSL program called ' + name);
  for (const [files, old, text, before = ''] of CHANGES) {
    if (!files.test(file)) continue;
    if (source.split(old).length !== 2) throw new Error(file + ' no longer says ' + old);
    source = before + source.replace(old, () => text);
  }
  // The engine asks for mediump, which phones take at its word; positions and depths need more.
  return '#version 300 es\n' + defines + 'precision highp float;\nprecision highp int;\nprecision highp sampler2DShadow;\n'
    + (vertex ? '#define attribute in\n#define varying out\n'
      : '#define varying in\nout vec4 out_Color;\n#define gl_FragColor out_Color\n#define texture2D texture\n#define textureCubeLod textureLod\n#define shadow2D texture\n')
    + source;
}
