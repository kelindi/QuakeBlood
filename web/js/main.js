// The game: index.html?game=<folder>&args=+set <variable> <value> +map <name>
import { loadEngine, SAY, latinOf } from './engine.js';
import { createVideo } from './video.js';
import { AudioPlayer } from './audio.js';
import { createPrograms } from './vm.js';
import { listGames, loadGame } from './files.js';
import { listenForInput } from './input.js';
import { settings } from './settings.js';

const $ = id => document.getElementById(id);
const canvas = $('canvas'), wanted = settings();
const problems = new Map();
function problem(text) {
  problems.set(text, (problems.get(text) ?? 0) + 1);
  if (problems.get(text) > 1) return;
  console.error(text);
  $('problems').hidden = false;
  $('problems').append(text + '\n');
}
function state(text, part) {
  $('loading').hidden = !text;
  $('state').textContent = text;
  if (part === undefined) $('progress').removeAttribute('value'); else $('progress').value = part;
}
const nextFrame = () => new Promise(done => requestAnimationFrame(done));

const video = createVideo(canvas, { onProblem: problem });
const audio = new AudioPlayer();
const programs = createPrograms();
// for the tests in web/test, and for trying things in the browser's console
const show = window.game = { frames: 0, catcher: 0, slowest: 0, work: 0, log: '', problems, video, audio, programs, ended: false };
// milliseconds since the page opened: the engine's clock
const now = () => Math.floor(performance.now());

function end(text) {
  if (show.ended) return;
  show.ended = true;
  state(text);
  $('progress').hidden = true;
  $('again').hidden = false;
  document.exitPointerLock?.();
}

function frames(engine) {
  let sizeAt = 0;
  function frame() {
    if (engine.dead || show.ended) return;
    requestAnimationFrame(safe);
    const from = performance.now();
    // a new size starts the menus and the game again, so wait until it has settled
    const box = canvas.getBoundingClientRect(), ratio = devicePixelRatio || 1;
    if (Math.round(box.width * ratio) === canvas.width && Math.round(box.height * ratio) === canvas.height) sizeAt = 0;
    else if (!sizeAt) sizeAt = from;
    else if (from - sizeAt > 300 && video.resize()) engine.call('qb_game_resize', canvas.width, canvas.height);
    video.answerQueries();
    const date = Date.now();
    show.catcher = engine.call('qb_frame', now(), audio.position(), audio.ahead(), Math.floor(date / 1000), -60 * new Date(date).getTimezoneOffset());
    if (show.catcher < 0) return end('The game stopped');
    show.frames++;
    show.work = performance.now() - from;
    show.slowest = Math.max(show.slowest, show.work);
  }
  const safe = () => { try { frame(); } catch (error) { problem(String(error.message ?? error)); end('The game stopped'); throw error; } };
  requestAnimationFrame(safe);
}

async function run() {
  wanted.game ||= (await listGames())[0] ?? '';
  if (!wanted.game) throw new Error('The server was started without a --game folder');
  const engine = show.engine = await loadEngine('quake.wasm', {
    game: wanted.game,
    imports: (e, later) => ({
      ...programs.imports, ...video.imports(e, later),
      js_sound: (start, at, length) => audio.push(start, new Float32Array(e().memory.buffer, at >>> 0, length)),
      js_packet: () => {},
    }),
    onSay(what, bytes) {
      if (video.say(what, bytes)) return;
      const text = latinOf(bytes);
      if (what === SAY.PRINT) { show.log = (show.log + text).slice(-200000); console.log(text.trimEnd()); }
      if (what === SAY.FATAL) problem(text);
      if (what === SAY.VIDEO) setTimeout(() => video.setFilter());
      if (what === SAY.QUIT) end('The game has ended');
      if (what === SAY.RESOLVE) setTimeout(() => engine.call('qb_resolved', text, ''));
    },
  });
  programs.attach(engine.exports);
  await loadGame(engine, wanted.game, (got, total) => state('Loading ' + wanted.game + ': ' + Math.round(got / 1e6) + ' of ' + Math.round(total / 1e6) + ' MB', got / total));
  state('Starting');
  await nextFrame();
  await nextFrame();
  const gpu = video.open(engine), random = crypto.getRandomValues(new Uint8Array(32));
  if (!engine.call('qb_start', wanted.args, random, canvas.width, canvas.height, gpu.floatTargets, gpu.maxSamples, gpu.maxSize, audio.rate, now())) return end('The game could not start');
  video.setFilter();
  show.input = listenForInput(canvas, engine, now);
  state('');
  canvas.focus();
  frames(engine);
}

$('again').addEventListener('click', () => location.reload());
run().catch(error => { problem(String(error.stack ?? error)); end('The game could not start'); });
