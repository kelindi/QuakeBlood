// The jobs the engine leaves to the page (ASK_* in web/page.blood): decoding, fetching, keeping files.
import { ASK, latinOf } from './engine.js';

const toShorts = buffer => {
  const channels = Math.min(buffer.numberOfChannels, 2), from = Array.from({ length: channels }, (_, i) => buffer.getChannelData(i));
  const out = new Int16Array(buffer.length * channels);
  for (let c = 0; c < channels; c++) for (let i = 0; i < buffer.length; i++) out[i * channels + c] = Math.max(-32768, Math.min(32767, Math.round(from[c][i] * 32768)));
  return { rate: buffer.sampleRate, channels, pcm: new Uint8Array(out.buffer) };
};

// host: { engine(), audio, store, network, voice, loadFolder(name) -> true if it brought files, say(text) }
export function createJobs(host) {
  const call = (...args) => { if (!host.engine().dead) return host.engine().call(...args); };
  const none = new Uint8Array(0);

  async function decode(answer, number, name, data) {
    let sound = { rate: 0, channels: 0, pcm: none };
    try { sound = toShorts(await host.audio.context.decodeAudioData(data.buffer)); } catch { host.say(name + ': this browser cannot decode it\n'); }
    call(answer, number, sound.rate, sound.channels, sound.pcm);
  }

  async function fetchFile(name, url) {
    try {
      const answer = await fetch(url);
      if (!answer.ok) throw new Error('the server says ' + answer.status);
      const total = +answer.headers.get('content-length') || 0, pieces = [], reader = answer.body.getReader();
      let got = 0;
      for (let r; !(r = await reader.read()).done;) { pieces.push(r.value); call('qb_fetch_progress', got += r.value.length, Math.max(total, got)); }
      const all = new Uint8Array(got);
      let at = 0;
      for (const p of pieces) { all.set(p, at); at += p.length; }
      call('qb_fetched', name, true, all);
    } catch (error) {
      host.say(url + ': ' + error.message + '\n');
      call('qb_fetched', name, false, none);
    }
  }

  const jobs = {
    async [ASK.RESOLVE](number, name) { call('qb_resolved', name, host.network.addressOf(name)); },
    [ASK.FETCH]: (number, name, data) => fetchFile(name, latinOf(data)),
    [ASK.SOUND]: (number, name, data) => decode('qb_sound', number, name, data),
    [ASK.MUSIC]: (number, name, data) => decode('qb_music', number, name, data),
    async [ASK.GAME](number, name) {
      const news = await host.loadFolder(name);
      if (news || number) call('qb_folder_ready', number);
    },
    [ASK.SAVE]: (number, path, data) => host.store.save(path, data),
    [ASK.REMOVE]: (number, path) => host.store.remove(path),
    [ASK.GIVE](number, name, data) {
      const link = document.createElement('a');
      link.href = URL.createObjectURL(new Blob([data]));
      link.download = name.split('/').pop();
      link.click();
      setTimeout(() => URL.revokeObjectURL(link.href), 60000);
    },
    [ASK.VOICE](number, name, data) { const [reset, lost, flags] = name.split(' ').map(Number); host.voice.decode(number, reset, lost, flags, data); },
  };
  // Runs one; "data" must be a copy. The engine is busy until the next task, so nothing starts before that.
  return (what, number, name, data) => { setTimeout(async () => { try { await jobs[what](number, name, data); } catch (error) { host.say(name + ': ' + error.message + '\n'); } }); };
}
