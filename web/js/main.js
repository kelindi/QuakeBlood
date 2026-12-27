// The game: index.html?game=<folder>&args=+set <variable> <value> +map <name>
import { loadEngine, SAY, FRAME, latinOf } from './engine.js';
import { createVideo } from './video.js';
import { AudioPlayer } from './audio.js';
import { createPrograms } from './vm.js';
import { listGames, loadGame, addFiles, placeFiles, isArchive } from './files.js';
import { openStore } from './store.js';
import { openAdded, showAdded } from './added.js';
import { createNetwork } from './net.js';
import { createJobs } from './jobs.js';
import { listenForInput } from './input.js';
import { listenForTouch } from './touch.js';
import { createGamepad } from './gamepad.js';
import { settings, commandLines } from './settings.js';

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
const megabytes = what => (got, total) => state('Loading ' + what + ': ' + Math.round(got / 1e6) + ' of ' + Math.round(total / 1e6) + ' MB', total ? got / total : 1);
const nextFrame = () => new Promise(done => requestAnimationFrame(done));

// pixels of a frame: 2 and 4 go to the engine as JPEG files, the others as they are (READ_* in web/shots.blood and listings.blood)
async function pixelsCame(id, pixels, width, height) {
  if (id === 1 || id === 3 || id >= 0x10000) return engine.call('qb_pixels', id, width, height, pixels);
  const picture = new ImageData(width, height), row = width * 4;
  for (let y = 0; y < height; y++) picture.data.set(pixels.subarray((height - 1 - y) * row, (height - y) * row), y * row);
  for (let i = 3; i < picture.data.length; i += 4) picture.data[i] = 255;
  const surface = new OffscreenCanvas(width, height);
  surface.getContext('2d').putImageData(picture, 0, 0);
  const quality = +engine.cvar(id === 2 ? 'r_screenshotJpegQuality' : 'r_aviMotionJpegQuality') / 100;
  const file = await surface.convertToBlob({ type: 'image/jpeg', quality });
  const bytes = new Uint8Array(await file.arrayBuffer());
  if (!engine.dead) engine.call('qb_jpeg', id, bytes);
}

let engine, runJob, added, gameFolders = [], started = false;
const mounted = new Set();
const video = createVideo(canvas, { onProblem: problem, onPixels: pixelsCame, followsMode: true });
const audio = new AudioPlayer();
const programs = createPrograms();
const say = text => { if (started && !engine.dead) engine.call('qb_print', text); };
const network = createNetwork({ onPacket: (from, bytes) => { if (!engine.dead) engine.call('qb_packet', from, bytes); }, onProblem: text => say(text + '\n') });
// for the tests in web/test, and for trying things in the browser's console
const show = window.game = { frames: 0, catcher: 0, slowest: 0, work: 0, log: '', problems, video, audio, programs, network, ended: false };
// milliseconds since the page opened: the engine's clock
const now = () => Math.floor(performance.now());

function end(text) {
  if (show.ended) return;
  show.ended = true;
  if (engine && !engine.dead && started) engine.call('qb_save_files');
  network.close();
  state(text);
  $('progress').hidden = true;
  $('again').hidden = false;
  if (added) showAdded($('added'), added, wanted.game).catch(error => console.warn(error));
  document.exitPointerLock?.();
}

// Answers ASK_GAME: true if the folder brought new files.
async function loadFolder(name) {
  if (!name || mounted.has(name)) return false;
  mounted.add(name);
  if (!gameFolders.includes(name)) return false;
  await loadGame(engine, name, megabytes(name));
  state('');
  return true;
}

let microphone = false;
function listen(on) {
  if (on) {
    if (!microphone) { microphone = true; audio.startCapture().catch(error => say('No microphone: ' + error.message + '\n')); }
    const samples = audio.takeCapture();
    if (samples.length) engine.call('qb_microphone', samples);
  } else if (microphone) { microphone = false; audio.stopCapture({ keep: true }); }
}

function runFrame() {
  const from = performance.now(), date = Date.now();
  video.answerQueries();
  const flags = engine.call('qb_frame', now(), audio.position(), audio.ahead(), Math.floor(date / 1000), -60 * new Date(date).getTimezoneOffset());
  if (flags < 0) return end('The game stopped');
  show.catcher = flags & 15;
  show.flags = flags;
  listen(!!(flags & FRAME.RECORDS_VOICE));
  show.frames++;
  show.work = performance.now() - from;
  show.slowest = Math.max(show.slowest, show.work);
}
const guarded = work => () => {
  if (engine.dead || show.ended) return;
  try { work(); } catch (error) { problem(String(error.message ?? error)); end('The game stopped'); throw error; }
};

function runFrames() {
  let sizeAt = 0;
  const pollGamepad = createGamepad(engine, now);
  const frame = guarded(() => {
    requestAnimationFrame(frame);
    // a new size starts the menus and the game again, so wait until it has settled
    if (video.fits) sizeAt = 0;
    else if (!sizeAt) sizeAt = performance.now();
    else if (performance.now() - sizeAt > 300 && video.resize()) engine.call('qb_game_resize', canvas.width, canvas.height);
    pollGamepad();
    runFrame();
  });
  requestAnimationFrame(frame);
  // a page nobody sees gets no animation frames, but servers want to hear from their players
  setInterval(guarded(() => { if (document.hidden && show.flags & FRAME.CONNECTED) runFrame(); }), 1000);
  const save = guarded(() => engine.call('qb_save_files'));
  setInterval(save, 1000);
  addEventListener('pagehide', save);
  document.addEventListener('visibilitychange', () => {
    if (document.hidden) { save(); audio.context.suspend(); } else audio.context.resume();
  });
}

// r_fullscreen follows the page, and the page follows it after vid_restart.
function followFullscreen() {
  const wants = +engine.cvar('r_fullscreen') !== 0, is = !!document.fullscreenElement;
  if (wants && !is) document.documentElement.requestFullscreen?.({ navigationUI: 'hide' }).then(() => navigator.keyboard?.lock?.(['Escape'])).catch(error => {
    say('No fullscreen: ' + error.message + '\n');
    if (!engine.dead) engine.call('qb_command', 'r_fullscreen 0');
  });
  if (!wants && is) document.exitFullscreen();
}

// Adds files the player gave the page, and keeps them for the next visit.
async function takeFiles(files) {
  const taken = await addFiles(engine, placeFiles(wanted.game, files), megabytes('files'));
  for (const { path, file } of taken) await added.keep(wanted.game, path, file);
  return taken;
}

// Files from earlier visits. One that has gone bad must not keep the others out.
async function restoreAdded() {
  for (const kept of await added.list(wanted.game)) {
    try { await addFiles(engine, [kept], megabytes(kept.path)); } catch (error) { if (engine.dead) throw error; problem(kept.path + ': ' + error.message); }
  }
}

function takeDroppedFiles() {
  addEventListener('dragover', event => event.preventDefault());
  addEventListener('drop', async event => {
    event.preventDefault();
    const files = [...event.dataTransfer.files];
    if (!files.length || !started || engine.dead) return;
    try {
      const taken = await takeFiles(files);
      if (taken.some(f => isArchive(f.path))) engine.call('qb_folder_ready', 0);
      say(taken.length + ' file(s) added. addedfiles lists them, and removeadded removes one.\n');
    } catch (error) { problem(error.message); }
    state('');
  });
}

// For a page without game files: the player picks some.
function chooseFiles() {
  state('This page has no game files.');
  $('progress').hidden = true;
  $('choose').hidden = false;
  return new Promise(done => {
    const take = files => { if (files.some(f => isArchive(f.name))) done(files); else state('There was no pk3 file among those.'); };
    for (const id of ['files', 'folder']) $(id).addEventListener('change', event => take([...event.target.files]));
    addEventListener('dragover', event => event.preventDefault());
    addEventListener('drop', event => { event.preventDefault(); if (!started) take([...event.dataTransfer.files]); });
  }).finally(() => { $('choose').hidden = true; $('progress').hidden = false; });
}

async function run() {
  gameFolders = await listGames().catch(() => []);
  added = show.added = await openAdded(text => { console.warn(text); say(text + '\n'); });
  wanted.game ||= gameFolders[0] ?? await added.lastGame() ?? '';
  const isServed = gameFolders.includes(wanted.game);
  let chosen = null;
  if (!isServed && !(await added.list(wanted.game)).some(f => isArchive(f.path))) {
    chosen = await chooseFiles();
    const inFolder = chosen.find(f => isArchive(f.name) && f.webkitRelativePath)?.webkitRelativePath.split('/').at(-2);
    wanted.game ||= inFolder ?? 'baseq3';
  }
  engine = show.engine = await loadEngine('quake.wasm', {
    game: wanted.game,
    imports: (e, later) => ({
      ...programs.imports, ...video.imports(e, later),
      js_sound: (start, at, length) => audio.push(start, new Float32Array(e().memory.buffer, at >>> 0, length)),
      js_packet: (to, toLength, at, length) => {
        const bytes = new Uint8Array(e().memory.buffer);
        network.send(latinOf(bytes.subarray(to >>> 0, (to >>> 0) + toLength)), bytes.subarray(at >>> 0, (at >>> 0) + length));
      },
      js_ask: (what, number, name, nameLength, at, length) => {
        const bytes = new Uint8Array(e().memory.buffer);
        runJob(what, number, latinOf(bytes.subarray(name >>> 0, (name >>> 0) + nameLength)), bytes.slice(at >>> 0, (at >>> 0) + length));
      },
    }),
    onSay(what, bytes) {
      if (video.say(what, bytes)) return;
      const text = latinOf(bytes);
      if (what === SAY.PRINT) { show.log = (show.log + text).slice(-200000); console.log(text.trimEnd()); }
      if (what === SAY.FATAL) problem(text);
      if (what === SAY.VIDEO) setTimeout(() => { if (!engine.dead) { video.setFilter(); followFullscreen(); } });
      if (what === SAY.QUIT) setTimeout(() => end('The game has ended'));
    },
  });
  programs.attach(engine.exports);
  const store = show.store = await openStore(wanted.game, text => console.warn(text));
  runJob = createJobs({ engine: () => engine, game: wanted.game, store, added, network, loadFolder, say });

  mounted.add(wanted.game);
  if (isServed) await loadGame(engine, wanted.game, megabytes(wanted.game));
  // a mod that the command line names must be there before its settings are read
  for (const [command, name, folder] of commandLines(wanted.args)) if (command === 'set' && /^fs_(base)?game$/i.test(name)) await loadFolder(folder);
  await restoreAdded();
  if (chosen) await takeFiles(chosen);
  // Other folders are fetched when the game changes to them. Until then an empty archive makes them known.
  for (const name of gameFolders) if (!mounted.has(name)) engine.call('qb_file', name + '/none.pk3', new Uint8Array(0));
  for (const [path, bytes] of await store.all()) engine.call('qb_restore', path, bytes);
  navigator.storage?.persist?.();

  state('Starting');
  await nextFrame();
  await nextFrame();
  const gpu = video.open(engine), random = crypto.getRandomValues(new Uint8Array(32));
  let args = wanted.args;
  const server = wanted.get('connect');
  if (server) args += ' +connect ' + (/^wss?:/i.test(server) ? network.addressOf(server) : server);
  if (!engine.call('qb_start', args, random, canvas.width, canvas.height, gpu.floatTargets, gpu.maxSamples, gpu.maxSize, gpu.blocks, gpu.depthClamp, audio.rate, now())) return end('The game could not start');
  started = true;
  engine.call('qb_graphics', ...video.describe());
  video.setFilter();
  listenForInput(canvas, engine, now);
  listenForTouch(canvas, engine, now, () => show.catcher);
  takeDroppedFiles();
  document.addEventListener('fullscreenchange', () => { if (!engine.dead) engine.call('qb_command', 'r_fullscreen ' + (document.fullscreenElement ? 1 : 0)); });
  state('');
  canvas.focus();
  runFrames();
}

$('again').addEventListener('click', () => location.reload());
run().catch(error => { problem(String(error.stack ?? error)); end('The game could not start'); });
