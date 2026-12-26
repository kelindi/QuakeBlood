// Joins the engine's drawing (web/video.blood) to the WebGL2 back end.
//
//   const video = createVideo(canvas, { onProblem, onPixels });
//   const engine = await loadEngine(url, { onSay: (what, bytes) => video.say(what, bytes), imports: video.imports });
//   video.start(engine);                      once the game's files are mounted; again for vid_restart
//   video.loadPictures(milliseconds);         reads wanted pictures for about this long; how many are left
import { SAY, textOf } from './engine.js';
import { createBackend, framePlanes, VERTEX_WORDS } from './gl.js';

// UPLOAD_* in web/page.blood
const MIPMAP = 1, CLAMP = 2, HALF = 4;

export function createVideo(canvas, { onProblem, onPixels, onRestored } = {}) {
  let engine, back, exports, planesAt = 0, targetImages, limit = 8192;
  const program = {}, queries = [];
  const said = {
    [SAY.PROGRAM]: b => { program.name = textOf(b); },
    [SAY.DEFINES]: b => { program.defines = textOf(b); },
    [SAY.TARGET_IMAGES]: b => { targetImages = new Uint32Array(b.slice().buffer); },
    [SAY.TARGET_BUFFERS]: b => back.setTargets(targetImages, new Uint32Array(b.slice().buffer)),
  };
  const words = (at, count) => new Uint32Array(exports().memory.buffer, at >>> 0, count);

  // Gives the canvas its size in real pixels, within what the graphics card can draw. True if that changed it.
  function fit() {
    const ratio = globalThis.devicePixelRatio || 1, box = canvas.getBoundingClientRect();
    const [width, height] = [box.width, box.height].map(n => Math.max(1, Math.min(limit, Math.round(n * ratio))));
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
          back.upload(image >>> 0, width, height, pixels, { mipmap: !!(flags & MIPMAP), clamp: !!(flags & CLAMP), half: !!(flags & HALF) });
        },
        js_image_failed: image => back.fail(image >>> 0),
        js_mesh: (mesh, vertices, count, indices, length) => back.uploadMesh(mesh, words(vertices, count * VERTEX_WORDS), words(indices, length)),
        // seven (address, length) pairs, just as framePlanes wants them in memory
        js_frame(...pairs) {
          planesAt ||= e().blood_alloc(56, 16) >>> 0;
          words(planesAt, 14).set(pairs);
          later(() => back.draw(framePlanes(e().memory.buffer, planesAt))); // it asks for program texts
        },
      };
    },
    start(to) {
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
      engine.call('qb_video', canvas.width, canvas.height, back.gpu.floatTargets, back.gpu.maxSamples, back.gpu.maxSize);
      video.setFilter();
    },
    // r_textureMode and the anisotropy settings
    setFilter() {
      const anisotropy = +engine.cvar('r_ext_texture_filter_anisotropic') ? +engine.cvar('r_ext_max_anisotropy') : 1;
      return back.setTextureMode(engine.cvar('r_textureMode').toUpperCase(), anisotropy);
    },
    // Call before each frame. True if the canvas's size changed.
    resize() {
      if (!fit()) return false;
      engine.call('qb_resize', canvas.width, canvas.height);
      return true;
    },
    // Tells the engine what the graphics card saw of earlier frames. Call before each frame.
    answerQueries() { for (const [number, seen] of queries.splice(0)) engine.call('qb_query', number, seen); },
    loadPictures(milliseconds) {
      for (const end = performance.now() + milliseconds; ;) {
        const left = engine.call('qb_pictures', 1);
        if (!left || performance.now() > end) return left;
      }
    },
  };
  return video;
}
