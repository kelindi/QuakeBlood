// Joins the engine's drawing (web/video.blood) to the WebGL2 back end.
//
//   const video = createVideo(canvas, { onProblem, onPixels });
//   const engine = await loadEngine(url, { onSay: (what, bytes) => video.say(what, bytes), imports: video.imports });
//   const gpu = video.open(engine);           makes the WebGL context and gives the canvas its size
//   video.resize();                           before a frame: true if the canvas's size has changed
import { SAY, textOf } from './engine.js';
import { createBackend, framePlanes, VERTEX_WORDS } from './gl.js';

// r_vidModes in tr_init.c
const MODES = [[320, 240], [400, 300], [512, 384], [640, 480], [800, 600], [960, 720], [1024, 768], [1152, 864], [1280, 1024], [1600, 1200], [2048, 1536], [856, 480]];

// With followsMode the picture has the size of r_mode, and the page stretches it.
export function createVideo(canvas, { onProblem, onPixels, onRestored, followsMode = false } = {}) {
  let engine, back, exports, planesAt = 0, targetImages, limit = 8192;
  const program = {}, queries = [], sent = new Set(), meshes = new Set();
  const said = {
    [SAY.PROGRAM]: b => { program.name = textOf(b); },
    [SAY.DEFINES]: b => { program.defines = textOf(b); },
    [SAY.FORGET]: () => {
      for (const image of sent) back.free(image);
      for (const mesh of meshes) back.freeMesh(mesh);
      sent.clear();
      meshes.clear();
    },
    [SAY.TARGET_IMAGES]: b => { targetImages = new Uint32Array(b.slice().buffer); },
    [SAY.TARGET_BUFFERS]: b => back.setTargets(targetImages, new Uint32Array(b.slice().buffer)),
  };
  const words = (at, count) => new Uint32Array(exports().memory.buffer, at >>> 0, count);

  // The size r_mode asks for, or the canvas's own in real pixels, within what the graphics card can draw.
  function wanted() {
    const ratio = globalThis.devicePixelRatio || 1, box = canvas.getBoundingClientRect(), mode = followsMode ? +engine.cvar('r_mode') : -2;
    const own = [box.width * ratio, box.height * ratio];
    const size = mode === -1 ? [+engine.cvar('r_customwidth'), +engine.cvar('r_customheight')] : MODES[mode] ?? own;
    return size.map(n => Math.max(1, Math.min(limit, Math.round(n))));
  }
  // Gives the canvas its size. True if that changed it.
  function fit() {
    const [width, height] = wanted();
    if (canvas.width === width && canvas.height === height) return false;
    canvas.width = width;
    canvas.height = height;
    return true;
  }

  const video = {
    get back() { return back; },
    // Takes the SAY_ messages that are about drawing. True if it was one.
    say(what, bytes) { said[what]?.(bytes); return what in said; },
    imports(e, later) {
      exports = e;
      return {
        js_upload(image, width, height, flags, at, length) {
          const pixels = new Uint8Array(e().memory.buffer, at >>> 0, length >>> 0);
          sent.add(image >>> 0);
          back.receive(image >>> 0, width, height, flags >>> 0, pixels);
        },
        js_image_failed(image) { sent.add(image >>> 0); back.fail(image >>> 0); },
        js_mesh(mesh, vertices, count, indices, length) {
          meshes.add(mesh);
          back.uploadMesh(mesh, words(vertices, count * VERTEX_WORDS), words(indices, length));
        },
        // seven (address, length) pairs, just as framePlanes wants them in memory
        js_frame(...pairs) {
          planesAt ||= e().blood_alloc(56, 16) >>> 0;
          // later, because drawing asks for program texts
          later(() => { words(planesAt, 14).set(pairs); back.draw(framePlanes(e().memory.buffer, planesAt)); });
        },
      };
    },
    open(to) {
      engine = to;
      back ??= createBackend(canvas, {
        programSource(number, defines) { engine.call('qb_program', number, defines); return program; },
        onProblem, onPixels,
        onQuery: (number, seen) => queries.push([number, seen]),
        onRestored: () => { engine.call('qb_video_lost'); video.setFilter(); onRestored?.(); },
        offsetFactor: +engine.cvar('r_offsetfactor'), offsetUnits: +engine.cvar('r_offsetunits'),
      });
      limit = Math.min(8192, back.gpu.maxSize);
      fit();
      video.setFilter();
      return back.gpu;
    },
    // For gfxinfo: vendor, renderer, version, extensions and how many pictures a program can use.
    describe() {
      const gl = canvas.getContext('webgl2'), more = gl.getExtension('WEBGL_debug_renderer_info');
      return [gl.getParameter(more?.UNMASKED_VENDOR_WEBGL ?? gl.VENDOR), gl.getParameter(more?.UNMASKED_RENDERER_WEBGL ?? gl.RENDERER),
        gl.getParameter(gl.VERSION), gl.getSupportedExtensions().join(' '), gl.getParameter(gl.MAX_TEXTURE_IMAGE_UNITS)];
    },
    // r_textureMode and the anisotropy settings
    setFilter() {
      const anisotropy = +engine.cvar('r_ext_texture_filter_anisotropic') ? +engine.cvar('r_ext_max_anisotropy') : 1;
      return back.setTextureMode(engine.cvar('r_textureMode').toUpperCase(), anisotropy);
    },
    resize: fit,
    get fits() { const [width, height] = wanted(); return canvas.width === width && canvas.height === height; },
    // Tells the engine what the graphics card saw of earlier frames. Call before each frame.
    answerQueries() { for (const [number, seen] of queries.splice(0)) engine.call('qb_query', number, seen); },
  };
  return video;
}
