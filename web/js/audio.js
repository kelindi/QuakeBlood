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

const GESTURES = ['pointerdown', 'pointerup', 'touchend', 'click', 'keydown'];

export class AudioPlayer {
  constructor({ rate, workletUrl = new URL('./audio-worklet.js', import.meta.url), page = globalThis, context } = {}) {
    const Context = globalThis.AudioContext || globalThis.webkitAudioContext;
    this.context = context || new Context({ latencyHint: 'interactive', ...(rate ? { sampleRate: rate } : {}) });
    this.pacer = new Pacer(this.context.sampleRate, () => performance.now());
    this.node = null;
    this.epoch = 0;
    this.free = [];
    this.page = page;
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

  close() {
    for (const g of GESTURES) this.page.removeEventListener(g, this.wake, { capture: true });
    this.context.removeEventListener('statechange', this.follow);
    this.pacer.stop();
    return this.context.close();
  }
}
