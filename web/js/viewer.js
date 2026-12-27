// The map viewer: viewer.html?game=<folder>&map=<name>&args=+set <variable> <value>
import { loadEngine, SAY, latinOf } from './engine.js';
import { createVideo } from './video.js';
import { listGames, loadGame } from './files.js';
import { settings, commandLines } from './settings.js';

const $ = id => document.getElementById(id);
const canvas = $('canvas'), wanted = settings();
const problems = new Map();
function problem(text) {
  problems.set(text, (problems.get(text) ?? 0) + 1);
  $('problems').hidden = false;
  if (problems.get(text) === 1) { console.error(text); $('problems').append(text + '\n'); }
}
function state(text, part) {
  $('loading').hidden = !text;
  $('state').textContent = text;
  if (part === undefined) $('progress').removeAttribute('value'); else $('progress').value = part;
}
const nextFrame = () => new Promise(done => requestAnimationFrame(done));

let maps = [];
const video = createVideo(canvas, { onProblem: problem });
// for web/test/view.mjs, and for trying things in the browser's console
const show = window.viewer = { ready: false, map: '', frames: 0, milliseconds: 0, work: 0, problems, video };

// functions that only a running game calls
const noGame = Object.fromEntries(['js_sound', 'js_packet', 'js_ask', 'js_vm_address', 'js_vm_enter', 'js_vm_add', 'js_vm_release']
  .map(name => [name, () => { throw new Error(name + ' was called without a game'); }]));

const keys = new Set();
let turnX = 0, turnY = 0;

// Reads the pictures that materials ask for, for about this long. Gives how many are left.
function loadPictures(engine, milliseconds) {
  for (const end = performance.now() + milliseconds; ;) {
    const left = engine.call('qb_pictures', 1);
    if (!left || performance.now() > end) return left;
  }
}

async function openMap(engine, name) {
  show.ready = false;
  state('Loading ' + name);
  await nextFrame();
  await nextFrame();
  if (!engine.call('qb_view_map', name)) { problem('The map ' + name + ' cannot be shown'); state(''); return; }
  for (let left; (left = loadPictures(engine, 50));) { state('Loading ' + name + ': ' + left + ' pictures left'); await nextFrame(); }
  engine.call('qb_view_probes');
  show.map = name;
  show.ready = true;
  history.replaceState(null, '', '?' + new URLSearchParams({ game: wanted.game, map: name, ...(wanted.args ? { args: wanted.args } : {}) }));
  state('');
}

function listen() {
  canvas.addEventListener('click', () => { canvas.focus(); canvas.requestPointerLock?.()?.catch?.(() => {}); }); // without it, dragging turns
  canvas.addEventListener('mousemove', event => {
    if (document.pointerLockElement !== canvas && !(event.buttons & 1)) return;
    // sensitivity 5, m_yaw and m_pitch 0.022
    turnX -= event.movementX * 0.11;
    turnY += event.movementY * 0.11;
  });
  addEventListener('keydown', event => {
    if (event.target.tagName === 'SELECT' || event.metaKey || event.ctrlKey) return;
    keys.add(event.code);
    if (/^Key|^Shift/.test(event.code)) event.preventDefault();
  });
  addEventListener('keyup', event => keys.delete(event.code));
  addEventListener('blur', () => keys.clear());
}

function frames(engine) {
  let last = performance.now(), shown = last, count = 0, work = 0;
  const started = last;
  function frame(now) {
    if (engine.dead) return;
    requestAnimationFrame(frame);
    const seconds = Math.min(0.1, Math.max(0, now - last) / 1000);
    last = now;
    if (!show.ready) return;
    try {
      const from = performance.now();
      if (video.resize()) {
        engine.call('qb_resize', canvas.width, canvas.height);
        engine.call('qb_view_probes');
      }
      video.answerQueries();
      loadPictures(engine, 4);
      const speed = (keys.has('ShiftLeft') || keys.has('ShiftRight') ? 1200 : 400) * seconds, held = (a, b) => (keys.has(a) - keys.has(b)) * speed;
      engine.call('qb_view_frame', Math.max(0, Math.round(now - started)), turnY, turnX, held('KeyW', 'KeyS'), held('KeyD', 'KeyA'), held('KeyE', 'KeyQ'));
      turnX = turnY = 0;
      work += performance.now() - from;
    } catch (error) { problem(String(error.message ?? error)); throw error; }
    count++;
    show.frames++;
    if (now - shown < 500) return;
    show.milliseconds = (now - shown) / count;
    show.work = work / count;
    $('numbers').textContent = show.milliseconds.toFixed(1) + ' ms a frame, ' + show.work.toFixed(1) + ' ms of it work';
    shown = now;
    count = work = 0;
  }
  requestAnimationFrame(frame);
}

async function run() {
  wanted.game ||= (await listGames())[0] ?? '';
  if (!wanted.game) throw new Error('The server was started without a --game folder');
  const engine = show.engine = await loadEngine('quake.wasm', {
    game: wanted.game, imports: (e, later) => ({ ...noGame, ...video.imports(e, later) }),
    onSay(what, bytes) {
      if (video.say(what, bytes)) return;
      if (what === SAY.PRINT) console.log(latinOf(bytes).trimEnd());
      if (what === SAY.FATAL) problem(latinOf(bytes));
      if (what === SAY.MAPS) maps = latinOf(bytes).split('\n').filter(Boolean).sort();
    },
  });
  await loadGame(engine, wanted.game, (got, total) => state('Loading ' + wanted.game + ': ' + Math.round(got / 1e6) + ' of ' + Math.round(total / 1e6) + ' MB', got / total));
  state('Reading materials');
  await nextFrame();
  for (const [command, name, ...value] of commandLines(wanted.args)) if (/^set[asu]?$/i.test(command)) engine.call('qb_set', name, value.join(' '));
  const gpu = video.open(engine);
  engine.call('qb_video', canvas.width, canvas.height, gpu.floatTargets, gpu.maxSamples, gpu.maxSize, gpu.blocks, gpu.depthClamp);
  engine.call('qb_maps');
  if (!maps.length) throw new Error('There are no maps in ' + wanted.game);
  $('map').append(...maps.map(name => new Option(name)));
  const first = wanted.get('map') ?? maps[0];
  $('map').value = first;
  $('map').disabled = false;
  $('map').addEventListener('change', async () => { await openMap(engine, $('map').value); canvas.focus(); });
  await openMap(engine, first);
  listen();
  frames(engine);
}

run().catch(error => { state(''); problem(String(error.stack ?? error)); });
