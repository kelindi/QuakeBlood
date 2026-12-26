// Voice chat in Opus, by the browser's own codecs (WebCodecs).
const RATE = 48000, LOST_FRAMES = 2880;

export async function canUseVoice() {
  const config = { codec: 'opus', sampleRate: RATE, numberOfChannels: 1 };
  try {
    return (await AudioEncoder.isConfigSupported({ ...config, bitrate: 24000 })).supported && (await AudioDecoder.isConfigSupported(config)).supported;
  } catch { return false; }
}

// onEncoded(packet), onDecoded(sender, flags, Int16Array)
export function createVoice({ onEncoded, onDecoded, onProblem }) {
  let encoder = null, encoderFrames = 0, time = 0;
  const senders = new Map();
  const ended = coder => !coder || coder.state === 'closed';

  return {
    encode(reset, pcm) {
      if (reset || ended(encoder) || encoderFrames !== pcm.length) {
        if (!ended(encoder)) encoder.close();
        encoderFrames = pcm.length;
        encoder = new AudioEncoder({
          output: chunk => { const packet = new Uint8Array(chunk.byteLength); chunk.copyTo(packet); onEncoded(packet); },
          error: error => onProblem('Voice cannot be encoded: ' + error.message),
        });
        encoder.configure({ codec: 'opus', sampleRate: RATE, numberOfChannels: 1, bitrate: 24000, opus: { application: 'voip', frameDuration: pcm.length / RATE * 1e6 } });
      }
      const data = new AudioData({ format: 's16', sampleRate: RATE, numberOfFrames: pcm.length, numberOfChannels: 1, timestamp: time, data: pcm });
      time += pcm.length / RATE * 1e6;
      encoder.encode(data);
      data.close();
    },
    decode(number, reset, lost, flags, packet) {
      let s = senders.get(number);
      if (!s || reset || ended(s.decoder)) {
        if (s && !ended(s.decoder)) s.decoder.close();
        const queue = [];
        s = { queue, time: 0, decoder: new AudioDecoder({
          output(data) {
            const samples = new Float32Array(data.numberOfFrames), about = queue.shift() ?? { lost: 0, flags };
            data.copyTo(samples, { planeIndex: 0, format: 'f32-planar' });
            data.close();
            // these decoders do not make up for lost packets: they become silence
            const gap = Math.min(about.lost, 8) * LOST_FRAMES, pcm = new Int16Array(gap + samples.length);
            samples.forEach((v, i) => { pcm[gap + i] = Math.max(-32768, Math.min(32767, Math.round(v * 32768))); });
            onDecoded(number, about.flags, pcm);
          },
          error: error => onProblem('Voice cannot be decoded: ' + error.message),
        }) };
        s.decoder.configure({ codec: 'opus', sampleRate: RATE, numberOfChannels: 1 });
        senders.set(number, s);
      }
      s.queue.push({ lost, flags });
      s.decoder.decode(new EncodedAudioChunk({ type: 'key', timestamp: s.time++, data: packet }));
    },
  };
}
