// Plays the blocks the engine mixes. Runs on the audio thread; audio.js talks to it.
// Everything is counted in frames since the start, as in the mixer (System.update).

const FADE = 64; // frames over which sound stops, starts and is replaced: 1.3 ms

// Blocks waiting to be played. Kept apart from the processor so that node can test it.
export class Ring {
  constructor(capacity = 16384) { // a power of two
    this.capacity = capacity;
    this.buf = new Float32Array(capacity * 2);
    this.read = 0; // next frame to play
    this.end = 0; // one past the last frame written
    this.playing = false;
    this.underruns = 0;
    this.rise = 0; // frames of fade-in done
    this.tail = 0; // frames of fade-out left, from (tailL, tailR)
    this.tailL = this.tailR = this.lastL = this.lastR = 0;
  }

  // Forgets everything; the next block is expected at frame `at`.
  reset(at) {
    this.stop();
    this.read = this.end = at;
  }

  // Interleaved stereo that belongs at frame `start`. It may replace what has not been played yet.
  write(start, data) {
    const { buf, capacity } = this, mask = capacity - 1;
    if (start > this.end) {
      // the mixer has moved on: nothing will come for the frames between
      if (this.playing) this.silence(this.end, Math.min(start, this.read + capacity));
      else this.read = start;
      this.end = start;
    }
    const stop = Math.min(start + (data.length >> 1), this.read + capacity);
    const from = Math.max(start, this.read), old = this.end;
    for (let t = from; t < stop; t++) {
      const o = (t & mask) * 2, i = (t - start) * 2;
      if (t < old && t - from < FADE) {
        const w = (t - from + 1) / (FADE + 1);
        buf[o] += (data[i] - buf[o]) * w;
        buf[o + 1] += (data[i + 1] - buf[o + 1]) * w;
      } else {
        buf[o] = data[i];
        buf[o + 1] = data[i + 1];
      }
    }
    if (stop > this.end) this.end = stop;
  }

  silence(from, to) {
    for (let t = from; t < to; t++) { const o = (t & this.capacity - 1) * 2; this.buf[o] = this.buf[o + 1] = 0; }
  }

  // Lets the last sample die away instead of cutting it off.
  stop() {
    if (!this.playing) return;
    this.playing = false;
    this.tail = FADE;
    this.tailL = this.lastL;
    this.tailR = this.lastR;
  }

  // Fills one quantum. When data runs out time stands still, so nothing is lost, only late.
  pull(left, right) {
    const n = left.length, { buf } = this, mask = this.capacity - 1;
    if (!this.playing && this.end - this.read >= Math.min(256, n * 2)) { this.playing = true; this.rise = 0; }
    let i = 0;
    if (this.playing) {
      const m = Math.min(n, this.end - this.read);
      for (; i < m; i++) {
        const o = (this.read++ & mask) * 2;
        const g = this.rise < FADE ? ++this.rise / FADE : 1;
        left[i] = this.lastL = buf[o] * g;
        right[i] = this.lastR = buf[o + 1] * g;
      }
      if (m < n) { this.underruns++; this.stop(); }
    }
    for (let k = i; k < n; k++) left[k] = right[k] = 0;
    // a tail that is still dying when new sound fades in is added to it
    for (let k = this.playing ? 0 : i; k < n && this.tail > 0; k++) {
      const g = --this.tail / FADE;
      left[k] += this.tailL * g;
      right[k] += this.tailR * g;
    }
  }
}

// Collects the microphone's sound, mixed down to one channel, into blocks for the page.
export class MicBlocks {
  constructor(send, size = 512) { this.send = send; this.block = new Float32Array(size); this.fill = 0; }

  // One quantum: an array of channels, empty while there is no signal.
  add(channels, frames) {
    const n = channels.length;
    for (let i = 0; i < frames; i++) {
      let v = 0;
      for (let c = 0; c < n; c++) v += channels[c][i];
      this.block[this.fill++] = n ? v / n : 0;
      if (this.fill === this.block.length) { this.send(this.block); this.block = new Float32Array(this.fill); this.fill = 0; }
    }
  }
}

if (typeof registerProcessor === 'function') {
  registerProcessor('quake-mic', class extends AudioWorkletProcessor {
    constructor() {
      super();
      this.blocks = new MicBlocks((b) => this.port.postMessage(b, [b.buffer]));
      this.port.onmessage = ({ data }) => { this.done = data.done; };
    }

    process([input], [out]) {
      this.blocks.add(input, out[0].length);
      return !this.done;
    }
  });

  registerProcessor('quake-audio', class extends AudioWorkletProcessor {
    constructor() {
      super();
      this.ring = new Ring();
      this.epoch = 0;
      this.quanta = 0;
      this.mono = new Float32Array(128);
      this.port.onmessage = ({ data: m }) => {
        if (m.reset !== undefined) { this.epoch = m.epoch; this.ring.reset(m.reset); return; }
        if (m.epoch === this.epoch) this.ring.write(m.start, m.data);
        this.port.postMessage({ free: m.data }, [m.data.buffer]);
      };
    }

    process(_, [out]) {
      const { ring } = this, was = ring.underruns;
      if (out[0].length !== this.mono.length) this.mono = new Float32Array(out[0].length);
      ring.pull(out[0], out[1] || this.mono);
      if (this.quanta++ % 4 === 0 || ring.underruns !== was) {
        this.port.postMessage({ epoch: this.epoch, read: ring.read, end: ring.end, frame: currentFrame + out[0].length, underruns: ring.underruns });
      }
      return true;
    }
  });
}
