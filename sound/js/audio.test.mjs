// node --test sound/js/audio.test.mjs
import test from 'node:test';
import assert from 'node:assert/strict';
import { MicBlocks, Ring } from '../../web/js/audio-worklet.js';
import { AudioPlayer, Pacer, Resampler } from '../../web/js/audio.js';

const RATE = 48000;
const wave = (t) => 0.8 * Math.sin(t * 2 * Math.PI * 440 / RATE);
const STEP = 0.8 * 2 * Math.PI * 440 / RATE; // most the wave moves in a frame
const block = (from, n, f = wave) => Float32Array.from({ length: n * 2 }, (_, i) => f(from + (i >> 1)) * (i & 1 ? -1 : 1));
const pull = (ring, quanta, out = []) => {
  const l = new Float32Array(128), r = new Float32Array(128);
  for (let q = 0; q < quanta; q++) { ring.pull(l, r); for (let i = 0; i < 128; i++) { out.push(l[i]); assert.ok(Math.abs(l[i] + r[i]) < 1e-6); } }
  return out;
};
// the largest step between neighbouring samples; a click is a big one
const jump = (x) => x.reduce((m, v, i) => i ? Math.max(m, Math.abs(v - x[i - 1])) : m, Math.abs(x[0]));

test('plays blocks in order, across the wrap', () => {
  const ring = new Ring(1024);
  let t = 0;
  const out = [];
  for (let k = 0; k < 40; k++) {
    while (t - ring.read < 700) { ring.write(t, block(t, 100)); t += 100; }
    pull(ring, 2, out);
  }
  for (let i = 64; i < out.length; i++) assert.ok(Math.abs(out[i] - wave(i)) < 1e-6);
  assert.equal(ring.underruns, 0);
});

test('running dry fades out and in, and loses nothing', () => {
  const ring = new Ring();
  ring.write(0, block(0, 300)); // ends in the middle of a quantum, not at a zero
  const out = pull(ring, 6);
  assert.equal(ring.underruns, 1);
  assert.equal(ring.read, 300);
  ring.write(300, block(300, 1000));
  pull(ring, 6, out);
  assert.ok(jump(out) < STEP + 0.8 / 64 + 1e-6, String(jump(out)));
  assert.equal(ring.read, 300 + 6 * 128);
  assert.ok(Math.abs(out.at(-1) - wave(300 + 6 * 128 - 1)) < 1e-6);
});

test('sound that comes back while the old is dying does not click', () => {
  const ring = new Ring();
  ring.write(0, block(0, 256 + 120));
  const out = pull(ring, 3);
  ring.write(376, block(376, 2000));
  pull(ring, 4, out);
  assert.ok(jump(out) < STEP + 2 * 0.8 / 64 + 1e-6, String(jump(out)));
});

test('a new mix replaces the unplayed old one smoothly', () => {
  const ring = new Ring();
  ring.write(0, block(0, 4000));
  const out = pull(ring, 4);
  ring.write(400, block(400, 3000, (t) => -wave(t))); // the first 112 frames are too late
  pull(ring, 10, out);
  assert.ok(jump(out) < 2 * STEP + 1.6 / 64);
  assert.ok(Math.abs(out[1000] + wave(1000)) < 1e-6);
  assert.equal(ring.end, 4000);
});

test('gaps and blocks that are too big', () => {
  const ring = new Ring(1024);
  ring.write(500, block(500, 300)); // stopped: starts there
  assert.equal(ring.read, 500);
  pull(ring, 1);
  ring.write(900, block(900, 100)); // playing: silence between
  assert.equal(ring.end, 1000);
  const out = pull(ring, 2);
  assert.ok(out.slice(180).every((v) => v === 0));
  ring.write(1000, block(1000, 5000));
  assert.equal(ring.end, ring.read + 1024);
  ring.write(0, block(0, 10)); // long past
  assert.equal(ring.end, ring.read + 1024);
});

// Runs mixer, player and device against one clock. `frame(i)` is the length of frame i in ms.
function simulate(frame, ms) {
  const ring = new Ring();
  let now = 0, played = 0, i = 0;
  const pacer = new Pacer(RATE, () => now);
  const inbox = [], reports = [], out = [];
  let mixed = 0, next = 0, nextQuantum = 0, worst = 0;
  ring.reset(pacer.start());
  while (now < ms) {
    now = Math.min(next, nextQuantum);
    if (nextQuantum <= next) {
      while (inbox.length && inbox[0].at <= now) { const m = inbox.shift(); ring.write(m.start, m.data); }
      pull(ring, 1, out);
      played += 128;
      nextQuantum += 128 / RATE * 1000;
      if (played % 512 === 0) reports.push({ at: now + 1, read: ring.read, end: ring.end, frame: played, underruns: ring.underruns });
    } else {
      while (reports.length && reports[0].at <= now) pacer.onReport(reports.shift());
      const p = pacer.position(now * RATE / 1000), end = p + pacer.ahead();
      if (end > mixed) {
        inbox.push({ at: now + 1, start: mixed, data: block(mixed, end - mixed) });
        mixed = pacer.mixed = end;
      }
      if (now > 1000) worst = Math.max(worst, (mixed - ring.read) / RATE * 1000);
      next += frame(i++);
    }
  }
  return { underruns: ring.underruns, worst, out };
}

test('60 Hz with jitter: no gaps, under 60 ms queued', () => {
  const r = simulate((i) => 16.7 + 5 * Math.sin(i * 1.7), 20000);
  assert.equal(r.underruns, 0);
  assert.ok(r.worst < 60, String(r.worst));
  console.log('      most queued at 60 Hz:', r.worst.toFixed(1), 'ms');
});

test('30 Hz: no gaps once settled, under 60 ms queued', () => {
  const r = simulate(() => 33.4, 20000);
  assert.ok(r.underruns <= 1, String(r.underruns));
  assert.ok(r.worst < 60, String(r.worst));
  console.log('      most queued at 30 Hz:', r.worst.toFixed(1), 'ms');
});

test('hitches do not click', () => {
  const r = simulate((i) => i % 60 === 59 ? 250 : 16.7, 10000);
  assert.ok(r.underruns > 3);
  assert.ok(jump(r.out) < STEP + 2 * 0.8 / 64 + 1e-6, String(jump(r.out)));
  assert.ok(r.worst < 60);
});

// Just enough of a browser for AudioPlayer.
function browser() {
  const listeners = {}, sent = [];
  const context = {
    sampleRate: RATE, currentTime: 0, state: 'suspended', destination: {}, on: null, resumed: 0,
    audioWorklet: { addModule: async () => {} },
    addEventListener(_, f) { this.on = f; }, removeEventListener() { this.on = null; },
    async resume() { this.resumed++; this.state = 'running'; this.on?.(); },
    async close() { this.state = 'closed'; },
  };
  globalThis.AudioWorkletNode = class { constructor() { this.port = { postMessage: (m, t) => sent.push([m, t]) }; } connect() {} };
  const page = { addEventListener: (n, f) => { listeners[n] = f; }, removeEventListener: (n) => { delete listeners[n]; } };
  return { listeners, sent, context, page };
}

test('is silent until a gesture, then starts at the next frame mixed', async () => {
  const b = browser();
  const p = new AudioPlayer({ context: b.context, page: b.page });
  await p.ready;
  assert.equal(p.running, false);
  assert.equal(p.rate, RATE);
  const first = p.position();
  await new Promise((r) => setTimeout(r, 30));
  const later = p.position();
  assert.ok(later > first); // time passes
  p.push(0, block(0, later + 1000));
  assert.equal(b.sent.length, 0);
  b.listeners.pointerdown();
  assert.equal(p.running, true);
  assert.deepEqual(b.sent[0][0], { reset: later + 1000, epoch: 1 });
  assert.equal(p.position(), later + 1000);
  const mem = block(0, 480);
  p.push(later + 1000, mem);
  const [m, transfer] = b.sent[1];
  assert.equal(m.start, later + 1000);
  assert.deepEqual([...m.data], [...mem]);
  assert.equal(transfer[0], m.data.buffer);
  // the worklet says where it is; the context's clock fills in the rest
  p.node.port.onmessage({ data: { epoch: 1, read: later + 1100, end: later + 1480, frame: 1000, underruns: 0 } });
  b.context.currentTime = 1128 / RATE;
  assert.equal(p.position(), later + 1228);
  b.context.currentTime = 1; // but never past what was sent
  assert.equal(p.position(), later + 1480);
  // a buffer that comes back is used again
  p.node.port.onmessage({ data: { free: m.data } });
  p.push(later + 1480, mem);
  assert.equal(b.sent[2][0].data.buffer, m.data.buffer);
  // the phone rings
  b.context.state = 'interrupted';
  b.context.on();
  assert.equal(p.running, false);
  p.push(later + 1960, mem);
  assert.equal(b.sent.length, 3);
  b.listeners.touchend();
  assert.deepEqual(b.sent[3][0], { reset: later + 2440, epoch: 2 });
  await p.close();
  assert.deepEqual(b.listeners, {});
});

test('resampling keeps the tone, whatever the pieces', () => {
  for (const rate of [44100, 96000, 16000]) {
    const n = rate / 2, tone = Float32Array.from({ length: n }, (_, i) => Math.sin(i * 2 * Math.PI * 1000 / rate));
    const r = new Resampler(rate, 48000), out = [];
    for (let at = 0, k = 1; at < n; at += k, k = k % 700 + 37) out.push(...r.push(tone.subarray(at, at + k)));
    assert.ok(Math.abs(out.length - 24000) < 60, `${rate}: ${out.length}`);
    let worst = 0;
    for (let i = 200; i < out.length; i++) worst = Math.max(worst, Math.abs(out[i] - Math.sin(i * 2 * Math.PI * 1000 / 48000)));
    assert.ok(worst < 0.01, `${rate}: ${worst}`);
  }
  // what 48000 Hz cannot hold is gone rather than folded back
  const r = new Resampler(96000, 48000);
  const out = r.push(Float32Array.from({ length: 9600 }, (_, i) => Math.sin(i * 2 * Math.PI * 30000 / 96000)));
  assert.ok(Math.max(...out.slice(100).map(Math.abs)) < 0.01);
});

test('microphone blocks are mono and whole', () => {
  const got = [], m = new MicBlocks((b) => got.push(b), 300);
  for (let k = 0; k < 5; k++) m.add([new Float32Array(128).fill(0.5), new Float32Array(128).fill(-0.25)], 128);
  m.add([], 128);
  assert.deepEqual(got.map((b) => b.length), [300, 300]);
  assert.ok(got.flatMap((b) => [...b]).every((v) => v === 0.125));
});

function withMicrophone() {
  const b = browser(), asked = [], tracks = [], heard = {};
  b.context.createMediaStreamSource = () => ({ connect() {}, disconnect() {} });
  b.context.setSinkId = async (id) => { if (id === 'gone') throw new Error('NotFoundError'); b.sink = id; };
  const nodes = [];
  globalThis.AudioWorkletNode = class {
    constructor(_, name) { this.name = name; this.port = { postMessage() {} }; nodes.push(this); }
    connect() {} disconnect() {}
  };
  b.list = [{ kind: 'audiooutput', deviceId: 'usb', label: 'Headset' }, { kind: 'audioinput', deviceId: 'm1', label: 'Mic' }, { kind: 'videoinput', deviceId: 'v', label: '' }];
  b.answer = null;
  const media = {
    getUserMedia: async (c) => {
      asked.push(c.audio);
      if (b.answer) await b.answer;
      const t = { enabled: true, stopped: false, stop() { this.stopped = true; }, addEventListener(_, f) { this.ended = f; } };
      tracks.push(t);
      return { getTracks: () => [t] };
    },
    enumerateDevices: async () => b.list,
    addEventListener: (n, f) => { heard[n] = f; }, removeEventListener: (n) => { delete heard[n]; },
  };
  return { ...b, b, asked, tracks, heard, nodes, media };
}

test('the microphone is asked for only by startCapture, and let go', async () => {
  const w = withMicrophone();
  const p = new AudioPlayer({ context: w.context, page: w.page, media: w.media });
  await p.ready;
  w.listeners.pointerdown();
  assert.equal(w.asked.length, 0);
  await p.startCapture({ deviceId: 'm1' });
  assert.deepEqual(w.asked[0].deviceId, { exact: 'm1' });
  const mic = w.nodes.find((n) => n.name === 'quake-mic');
  mic.port.onmessage({ data: Float32Array.of(0, 0.5, -1, 1.5) });
  assert.deepEqual([...p.takeCapture()], [0, 16384, -32768, 32767]);
  assert.equal(p.takeCapture().length, 0);
  // push-to-talk
  p.stopCapture({ keep: true });
  assert.equal(w.tracks[0].enabled, false);
  mic.port.onmessage({ data: Float32Array.of(0.5) });
  assert.equal(p.takeCapture().length, 0);
  await p.startCapture({ deviceId: 'm1' });
  assert.equal(w.asked.length, 1);
  assert.equal(w.tracks[0].enabled, true);
  // left alone it keeps one second
  for (let i = 0; i < 100; i++) mic.port.onmessage({ data: new Float32Array(512) });
  assert.equal(p.takeCapture().length, 48000);
  p.stopCapture();
  assert.equal(w.tracks[0].stopped, true);
  // stopped before the player has answered
  let allow;
  w.b.answer = new Promise((r) => { allow = r; });
  const pending = p.startCapture();
  p.stopCapture();
  allow();
  await pending;
  assert.equal(p.capturing, false);
  assert.equal(w.tracks[1].stopped, true);
  // unplugged
  let ended = 0;
  p.onCaptureEnd = () => ended++;
  await p.startCapture();
  w.tracks[2].ended();
  assert.equal(ended, 1);
  assert.equal(p.capturing, false);
  await p.close();
  assert.deepEqual(w.heard, {});
  const none = new AudioPlayer({ context: browser().context, page: w.page, media: undefined });
  await assert.rejects(none.startCapture(), /https/);
});

test('output devices', async () => {
  const w = withMicrophone();
  const p = new AudioPlayer({ context: w.context, page: w.page, media: w.media });
  assert.deepEqual(await p.devices(), { outputs: [{ id: 'usb', label: 'Headset' }], inputs: [{ id: 'm1', label: 'Mic' }] });
  await p.setOutput('usb');
  await assert.rejects(p.setOutput('gone'));
  assert.equal(p.output, 'usb');
  let seen;
  p.onDevices = (l) => { seen = l; };
  w.b.list = [];
  await w.heard.devicechange();
  assert.equal(w.b.sink, ''); // unplugged: back to the system's choice
  assert.deepEqual(seen, { outputs: [], inputs: [] });
  delete w.context.setSinkId;
  assert.equal(p.canSetOutput, false);
  await assert.rejects(p.setOutput('usb'), /cannot choose/);
});
