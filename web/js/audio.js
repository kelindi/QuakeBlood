// Sends the engine's sound to the speakers.
//
//   const player = new AudioPlayer();
//   engine: System.new(Config { rate: player.rate })
//   every frame:
//     System.update(player.position(), player.ahead())
//     player.push(out_start, new Float32Array(memory.buffer, out_ptr, out_frames * 2))
//
// Works without SharedArrayBuffer. Browsers keep a page silent until it is clicked, touched or typed
// at; until then the player keeps time by itself, so sounds pass unheard instead of piling up.
//
// Voice chat: the browser asks for the microphone only when the page calls startCapture, so do that
// when the player turns voice chat on, not at start. While System.is_capturing:
//     System.push_capture(player.takeCapture())
//
// Devices: `await player.devices()` lists them, `await player.setOutput(id)` picks one.

const LEAST = 0.025, MOST = 0.055; // seconds mixed ahead

// Works out how far the device has played and how far ahead to mix. No browser calls, for tests.
export class Pacer {
  constructor(rate, now) {
    this.rate = rate;
    this.now = now; // milliseconds
    this.running = false;
    this.last = 0; // position given last; never goes back
    this.mixed = 0; // one past the last frame handed over
    this.asked = now();
    this.report = null;
    this.interval = 1 / 60;
    this.frameAt = null;
    this.extra = 0;
    this.underruns = 0;
  }

  // The device starts; the next frame it plays is the next one mixed. Gives that frame.
  start() {
    this.running = true;
    this.report = null;
    this.last = this.mixed;
    this.underruns = 0;
    return this.mixed;
  }

  stop() {
    this.running = false;
    this.asked = this.now();
  }

  // From the worklet: `read` was the next frame to play when the context's clock stood at `frame`.
  onReport(r) {
    this.report = r;
    if (r.underruns > this.underruns) {
      this.extra = Math.min(this.extra + 0.008, MOST - LEAST);
      this.underruns = r.underruns;
    }
  }

  // Frames played so far; `frame` is the context's clock now.
  position(frame) {
    let p = this.last;
    if (!this.running) {
      const t = this.now();
      p += Math.round(Math.min(t - this.asked, 100) * this.rate / 1000);
      this.asked = t;
    } else if (this.report) {
      p = Math.min(this.report.read + Math.max(0, Math.round(frame - this.report.frame)), Math.max(this.report.end, this.mixed));
    }
    return this.last = Math.max(p, this.last);
  }

  // Frames to have ready beyond the position. Call once a frame: it follows the frame rate, and
  // rises when the sound has run dry.
  ahead() {
    const t = this.now(), dt = this.frameAt === null ? 0 : (t - this.frameAt) / 1000;
    this.frameAt = t;
    // a hitch longer than this cannot be covered anyway
    if (dt < 0.1) this.interval = Math.max(dt, this.interval * 0.99);
    this.extra *= 0.9995;
    const s = Math.min(MOST, Math.max(LEAST, this.interval * 1.25 + 0.01) + this.extra);
    return Math.round(s * this.rate);
  }
}

const VOICE_RATE = 48000; // what the engine's voice chat takes

// Changes the sample rate of a stream that comes in pieces: a sinc under a Hann window, 32 samples wide.
export class Resampler {
  constructor(from, to) {
    this.step = from / to;
    // below both rates' limits, so that nothing folds back
    const cut = Math.min(1, to / from) * 0.92, half = this.half = Math.ceil(16 / Math.min(1, to / from));
    this.phases = 256;
    this.table = new Float32Array((this.phases + 1) * half * 2);
    for (let p = 0; p <= this.phases; p++) {
      let sum = 0;
      for (let k = 0; k < half * 2; k++) {
        const x = k - half + 1 - p / this.phases;
        const w = Math.abs(x) >= half ? 0 : 0.5 + 0.5 * Math.cos(Math.PI * x / half);
        sum += this.table[p * half * 2 + k] = w * (x === 0 ? cut : Math.sin(Math.PI * x * cut) / (Math.PI * x));
      }
      for (let k = 0; k < half * 2; k++) this.table[p * half * 2 + k] /= sum;
    }
    this.reset();
  }

  reset() {
    this.held = new Float32Array(this.half - 1); // silence before the start
    this.at = this.half - 1; // where the next output sample lies in `held`
  }

  // Gives as many samples as can be told from what has come so far.
  push(samples) {
    const { half, table, phases, step } = this, n = this.held.length;
    const x = new Float32Array(n + samples.length);
    x.set(this.held);
    x.set(samples, n);
    const out = [];
    let at = this.at;
    for (; Math.floor(at) + half < x.length; at += step) {
      const i = Math.floor(at), row = Math.round((at - i) * phases) * half * 2;
      let v = 0;
      for (let k = 0; k < half * 2; k++) v += x[i - half + 1 + k] * table[row + k];
      out.push(v);
    }
    const drop = Math.min(Math.floor(at) - half + 1, x.length);
    this.held = x.slice(drop);
    this.at = at - drop;
    return out;
  }
}

const GESTURES = ['pointerdown', 'pointerup', 'touchend', 'click', 'keydown'];

export class AudioPlayer {
  constructor({ rate, workletUrl = new URL('./audio-worklet.js', import.meta.url), page = globalThis, context, media = globalThis.navigator?.mediaDevices } = {}) {
    const Context = globalThis.AudioContext || globalThis.webkitAudioContext;
    this.context = context || new Context({ latencyHint: 'interactive', ...(rate ? { sampleRate: rate } : {}) });
    this.pacer = new Pacer(this.context.sampleRate, () => performance.now());
    this.node = null;
    this.epoch = 0;
    this.free = [];
    this.page = page;
    this.media = media; // undefined on pages that are not served over https
    this.output = ''; // the id of the output device; '' is the system's choice
    this.mic = null; // { stream, source, node, resampler }
    this.capturing = false;
    this.captureCall = 0;
    this.captured = [];
    this.onDevices = null; // called when a device comes or goes
    this.onCaptureEnd = null; // called when the microphone is unplugged or its permission withdrawn
    this.deviceChange = () => this.devicesChanged();
    media?.addEventListener?.('devicechange', this.deviceChange);
    this.wake = () => { if (this.context.state !== 'closed') this.context.resume().catch(() => {}); };
    // stays on: phones suspend the context again after a call or in the background
    for (const g of GESTURES) page.addEventListener(g, this.wake, { capture: true, passive: true });
    this.follow = () => this.sync();
    this.context.addEventListener('statechange', this.follow);
    // rejects if the worklet cannot load; the game then goes on in silence
    this.ready = this.context.audioWorklet.addModule(workletUrl).then(() => {
      if (this.context.state === 'closed') return;
      this.node = new AudioWorkletNode(this.context, 'quake-audio', { numberOfInputs: 0, outputChannelCount: [2] });
      this.node.port.onmessage = ({ data: m }) => {
        if (m.free) { if (this.free.length < 8) this.free.push(m.free); } else if (m.epoch === this.epoch) this.pacer.onReport(m);
      };
      this.node.connect(this.context.destination);
      this.sync();
    });
    this.ready.catch((e) => console.warn('No sound:', e));
  }

  // The rate to mix at.
  get rate() { return this.context.sampleRate; }
  get running() { return this.pacer.running; }
  // How often the sound has run dry since it last started.
  get underruns() { return this.pacer.underruns; }

  sync() {
    const on = !!this.node && this.context.state === 'running';
    if (on === this.pacer.running) return;
    if (on) this.node.port.postMessage({ reset: this.pacer.start(), epoch: ++this.epoch });
    else this.pacer.stop();
  }

  position() { return this.pacer.position(this.context.currentTime * this.rate); }
  ahead() { return this.pacer.ahead(); }

  // Interleaved stereo for frame `start` on. The samples are copied, so a view of wasm memory is fine.
  push(start, samples) {
    if (!samples.length) return;
    this.pacer.mixed = Math.max(this.pacer.mixed, start + (samples.length >> 1));
    if (!this.pacer.running) return;
    const i = this.free.findIndex((b) => b.buffer.byteLength >= samples.byteLength);
    const room = i < 0 ? new ArrayBuffer(Math.max(samples.byteLength, 16384)) : this.free.splice(i, 1)[0].buffer;
    const data = new Float32Array(room, 0, samples.length);
    data.set(samples);
    this.node.port.postMessage({ start, data, epoch: this.epoch }, [room]);
  }

  // The devices there are: { outputs, inputs }, each [{ id, label }]. Browsers leave labels empty,
  // and may leave devices out, until the microphone has been allowed.
  async devices() {
    const all = this.media?.enumerateDevices ? await this.media.enumerateDevices() : [];
    const of = (kind) => all.filter((d) => d.kind === kind).map((d) => ({ id: d.deviceId, label: d.label }));
    return { outputs: of('audiooutput'), inputs: of('audioinput') };
  }

  get canSetOutput() { return typeof this.context.setSinkId === 'function'; }

  // Plays on another device; '' goes back to the system's choice. Rejects if the browser cannot, or
  // has no such device; the sound then stays where it was.
  async setOutput(id) {
    if (!this.canSetOutput) throw new Error('This browser cannot choose the sound device');
    await this.context.setSinkId(id);
    this.output = id;
  }

  async devicesChanged() {
    const list = await this.devices();
    if (this.output && !list.outputs.some((d) => d.id === this.output)) await this.setOutput('').catch(() => {});
    this.onDevices?.(list);
  }

  // Starts recording; the browser may ask the player first. Rejects if that is refused or there is
  // no microphone. After stopCapture({ keep: true }) it starts at once, unless `deviceId` differs.
  async startCapture({ deviceId = '', echoCancellation = true, noiseSuppression = true, autoGainControl = true } = {}) {
    if (this.mic && this.mic.deviceId !== deviceId) this.releaseMic();
    const call = ++this.captureCall;
    if (!this.mic) {
      if (!this.media?.getUserMedia) throw new Error('No microphone here: the page must be served over https');
      const stream = await this.media.getUserMedia({
        audio: { echoCancellation, noiseSuppression, autoGainControl, ...(deviceId ? { deviceId: { exact: deviceId } } : {}) },
      });
      const drop = () => stream.getTracks().forEach((t) => t.stop());
      try { await this.ready; } catch (e) { drop(); throw e; }
      // stopped, closed or started again while the browser was asking
      if (call !== this.captureCall || this.context.state === 'closed') { drop(); return; }
      this.openMic(stream, deviceId);
    }
    this.mic.resampler?.reset();
    this.captured = [];
    this.capturing = true;
    for (const t of this.mic.stream.getTracks()) t.enabled = true;
  }

  openMic(stream, deviceId) {
    const source = this.context.createMediaStreamSource(stream);
    const node = new AudioWorkletNode(this.context, 'quake-mic', { numberOfInputs: 1, outputChannelCount: [1] });
    const mic = this.mic = { stream, source, node, deviceId, resampler: this.rate === VOICE_RATE ? null : new Resampler(this.rate, VOICE_RATE) };
    node.port.onmessage = ({ data }) => {
      if (this.mic !== mic || !this.capturing) return;
      for (const v of mic.resampler ? mic.resampler.push(data) : data) this.captured.push(v);
      // nobody is taking them
      if (this.captured.length > VOICE_RATE) this.captured.splice(0, this.captured.length - VOICE_RATE);
    };
    source.connect(node);
    // its output is silence; some browsers run only nodes that lead somewhere
    node.connect(this.context.destination);
    for (const t of stream.getTracks()) {
      t.addEventListener('ended', () => {
        if (this.mic !== mic) return;
        this.stopCapture();
        this.onCaptureEnd?.();
      });
    }
  }

  // What has been recorded since the last call: 48000 Hz mono, 16 bits.
  takeCapture() {
    const out = Int16Array.from(this.captured, (v) => Math.max(-32768, Math.min(32767, Math.round(v * 32768))));
    this.captured = [];
    return out;
  }

  // Stops recording. With `keep` the microphone stays open but muted, for push-to-talk; the browser
  // goes on showing that it is in use.
  stopCapture({ keep = false } = {}) {
    this.captureCall++;
    this.capturing = false;
    if (!this.mic) return;
    if (keep) for (const t of this.mic.stream.getTracks()) t.enabled = false;
    else this.releaseMic();
  }

  releaseMic() {
    const { stream, source, node } = this.mic;
    this.mic = null;
    source.disconnect();
    node.disconnect();
    node.port.onmessage = null;
    node.port.postMessage({ done: true });
    for (const t of stream.getTracks()) t.stop();
  }

  close() {
    this.stopCapture();
    this.media?.removeEventListener?.('devicechange', this.deviceChange);
    for (const g of GESTURES) this.page.removeEventListener(g, this.wake, { capture: true });
    this.context.removeEventListener('statechange', this.follow);
    this.pacer.stop();
    return this.context.close();
  }
}
