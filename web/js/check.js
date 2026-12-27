// Compiles and links every GLSL program that some combination of settings can ask for, and says which fail.
// The result is also in window.result, for web/test/shaders.mjs.
import { loadEngine, SAY, textOf } from './engine.js';
import { createBackend } from './gl.js';

// PROGRAM_* of render/uniforms.blood, with how many permutation bits each has.
const BITS = [6, 7, 1, 2, 0, 0, 0, 0, 0, 1, 0, 0, 2, 0, 1];
// Stock values of the settings below.
const STOCK = {
  r_normalMapping: 1, r_specularMapping: 1, r_deluxeMapping: 1, r_deluxeSpecular: 0.3, r_pbr: 0, r_hdr: 1,
  r_parallaxMapping: 0, r_parallaxMapShadows: 0, r_parallaxMapOffset: 0, r_cubeMapping: 0, r_glossType: 1,
  r_sunlightMode: 1, r_shadowFilter: 1, r_shadowCascadeZFar: 1024, r_ssao: 0, r_shadowBlur: 0,
  r_drawSunRays: 0, r_ext_framebuffer_multisample: 0, r_dlightMode: 0,
};
// Settings that change the programs' text or the targets. Each line starts again from the stock values.
const VARIANTS = [
  {},
  { r_normalMapping: 0 }, { r_specularMapping: 0 }, { r_normalMapping: 0, r_specularMapping: 0 },
  { r_deluxeMapping: 0 }, { r_deluxeSpecular: 0 }, { r_pbr: 1 }, { r_hdr: 0 },
  { r_parallaxMapping: 1 }, { r_parallaxMapping: 2 }, { r_parallaxMapping: 1, r_parallaxMapShadows: 1 },
  { r_parallaxMapping: 2, r_parallaxMapShadows: 1, r_parallaxMapOffset: 0.5, r_pbr: 1 },
  { r_cubeMapping: 1 }, { r_cubeMapping: 2 }, { r_cubeMapping: 2, r_pbr: 1, r_glossType: 2 },
  { r_glossType: 0 }, { r_glossType: 2 }, { r_glossType: 3 },
  { r_sunlightMode: 0 }, { r_sunlightMode: 2 }, { r_sunlightMode: 2, r_pbr: 1, r_cubeMapping: 1 },
  { r_shadowFilter: 0 }, { r_shadowFilter: 2 }, { r_shadowCascadeZFar: 0 }, { r_ssao: 1, r_shadowBlur: 1, r_drawSunRays: 1 },
  { r_ext_framebuffer_multisample: 4 }, { r_dlightMode: 1 },
];

const state = document.getElementById('state'), list = document.getElementById('problems');
const problems = [];
function problem(text) {
  problems.push(text);
  list.append(Object.assign(document.createElement('pre'), { textContent: text }));
}

async function run() {
  const said = {};
  const engine = await loadEngine('quake.wasm', {
    onSay: (what, bytes) => { said[what] = bytes.slice(); },
    imports: () => ({ js_upload() {}, js_image_failed() {}, js_mesh() {}, js_frame() {}, js_sound() {}, js_packet() {}, js_ask() {},
      js_vm_address: () => 0, js_vm_enter: () => 3, js_vm_add: () => 0, js_vm_release() {} }), // nothing is drawn here
  });
  let setting = '';
  const back = createBackend(document.getElementById('canvas'), {
    programSource(program, defines) {
      engine.call('qb_program', program, defines);
      return { name: textOf(said[SAY.PROGRAM]), defines: textOf(said[SAY.DEFINES]) };
    },
    onProblem: text => problem(setting + '\n' + text),
  });
  // a check that finds nothing must be shown to be able to find something
  const heard = [], control = createBackend(document.createElement('canvas'), {
    programSource: () => ({ name: 'generic', defines: '#error broken on purpose\n' }), onProblem: text => heard.push(text),
  });
  if (control.warm(0, 0) || !heard[0]?.includes('broken on purpose')) problem('A broken program was not noticed: ' + heard.join());
  const gl = back.gl, info = gl.getExtension('WEBGL_debug_renderer_info');
  const renderer = info ? gl.getParameter(info.UNMASKED_RENDERER_WEBGL) : gl.getParameter(gl.RENDERER);
  const seen = new Set();
  let programs = 0, targets = 0;
  for (const variant of VARIANTS) {
    setting = JSON.stringify(variant);
    for (const [name, value] of Object.entries({ ...STOCK, ...variant })) engine.call('qb_set', name, String(value));
    engine.call('qb_video', 640, 480, back.gpu.floatTargets, back.gpu.maxSamples, back.gpu.maxSize, back.gpu.blocks, back.gpu.depthClamp);
    const words = what => new Uint32Array(said[what].buffer);
    back.setTargets(words(SAY.TARGET_IMAGES), words(SAY.TARGET_BUFFERS));
    for (let i = 0; i < BITS.length; i++) for (let defines = 0; defines < 1 << BITS[i]; defines++) {
      engine.call('qb_program', i, defines);
      const key = textOf(said[SAY.PROGRAM]) + textOf(said[SAY.DEFINES]);
      if (seen.has(key)) continue;
      seen.add(key);
      programs++;
      back.warm(i, defines);
    }
    targets += back.checkTargets();
    for (let error; (error = gl.getError());) problem(setting + ': WebGL error 0x' + error.toString(16));
    state.textContent = programs + ' programs so far, ' + problems.length + ' problems';
    await new Promise(done => setTimeout(done));
  }
  // every pixel format, and every kind of blocks this machine has
  const kinds = [0, 1, 2, 3, 4, 5, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21];
  const allowed = f => f < 8 || back.gpu.blocks & ([9, 11, 13].includes(f) ? 2 : f < 14 ? 1 : f < 18 ? 4 : 8);
  for (const f of kinds.filter(allowed)) for (const cube of [0, 8]) {
    const blocks = f < 8 ? 0 : [8, 9, 14, 15].includes(f) ? 8 : 16, sizes = blocks ? [4, 1, 1, 1].map(n => n * blocks) : [64, 16, 4, 1].map(n => n * (f === 1 ? 8 : 4));
    const bytes = new Uint8Array(sizes.reduce((a, b) => a + b) * (cube ? 6 : 1));
    back.receive(5000 + f + cube * 100, 8, 8, 1 | cube | 4 << 8 | f << 16, bytes);
    if (f < 6 && f !== 1 && f !== 3) back.receive(5000 + f + cube * 100, 8, 8, 1 | cube | 1 << 8 | f << 16, bytes);
    for (let error; (error = gl.getError());) problem('image format ' + f + ', cube ' + cube + ': WebGL error 0x' + error.toString(16));
  }
  return { renderer, version: gl.getParameter(gl.VERSION), gpu: back.gpu, programs, targets, problems };
}

run().then(result => {
  state.textContent = result.programs + ' programs and ' + result.targets + ' targets on ' + result.renderer + ': '
    + (problems.length ? problems.length + ' problems' : 'all work');
  window.result = result;
}, error => {
  problem(String(error.stack ?? error));
  state.textContent = 'Failed';
  window.result = { problems };
});
