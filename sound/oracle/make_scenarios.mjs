// Writes the scenario files. Run: node sound/oracle/make_scenarios.mjs GAME_DIR, then build.sh.
import { readdirSync, writeFileSync } from 'node:fs';
const here = new URL('.', import.meta.url).pathname;
let seed = 1;
const rnd = (n) => { seed = (Math.imul(seed, 1103515245) + 12345) >>> 0; return (seed >>> 16) % n; };
const pick = (a) => a[rnd(a.length)];
const hex = (f) => 'x' + new Uint32Array(new Float32Array([f]).buffer)[0].toString(16).padStart(8, '0');
// a third of the sounds; names with spaces would need quoting
const root = process.argv[2] + '/';
const wavs = readdirSync(root + 'sound', { recursive: true }).filter((f) => f.endsWith('.wav') && !f.includes(' ')).sort().filter((_, i) => i % 3 === 0).map((f) => 'sound/' + f);
const coord = (r) => (rnd(r * 16) - r * 8) / 8;
const pos = (r = 2500) => `${coord(r)} ${coord(r)} ${coord(r / 4)}`;
const axis = (yaw, pitch) => {
  const cy = Math.cos(yaw), sy = Math.sin(yaw), cp = Math.cos(pitch), sp = Math.sin(pitch);
  return [cp * cy, cp * sy, -sp, -sy, cy, 0, sp * cy, sp * sy, cp].map(hex).join(' ');
};
const synths = [['synth/s8.wav', 11025, 1, 1, 3001], ['synth/st16.wav', 44100, 2, 2, 9000], ['synth/st8.wav', 22050, 1, 2, 2049],
  ['synth/tiny.wav', 22050, 2, 1, 700], ['synth/chunk.wav', 22050, 2, 1, 2048], ['synth/odd.wav', 28050, 2, 1, 5000]];

function scenario(al, { rate, chunk = 128, full = 8192, float = 0, frames, busy, seed: s, music, step = 1, setup = [], sounds = 40, again = 0, video = 0 }) {
  seed = s;
  const out = [];
  const say = (x) => out.push(x);
  synths.forEach((x, i) => say(`synth ${x.join(' ')} ${i + 7}`));
  setup.forEach(say);
  say(al ? `init ${rate}` : `init ${rate} ${chunk} ${full} ${float}`);
  const names = [...wavs.slice(0, sounds), ...synths.map((x) => x[0])];
  // C waits for its clock when it has to drop a sound it loaded this very millisecond
  names.forEach((n, i) => { if (again) say('time ' + (i + 1) * 5); say('reg ' + n); });
  say('reg sound/none/missing.wav');
  say('reg sound/none/missing.wav');
  say('reg *jump1.wav');
  say('info');
  say('list');
  const mono = names.filter((n) => !n.includes('st16') && !n.includes('st8'));
  let t = 1000, played = 0;
  const me = 3;
  const real = [100, 101, 102, 103, 104, 105].map((e, i) => [e, mono[i % 3], pos(1500)]);
  let loops = [];
  for (let f = 0; f < frames; f++) {
    say('time ' + t);
    say('frame');
    say(`listen ${me} ${pos(600)} ${axis(f * 0.07, Math.sin(f * 0.05) * 0.8)}`.replace(/^listen (\d+) \S+ \S+ \S+/, (_, e) => `listen ${e} ${f % 97} ${-f % 61} 24.5`));
    say(`ent ${me} ${f % 97} ${-f % 61} ${rnd(9) ? 0 : 200}`);
    for (let e = 4; e < 12; e++) if (!rnd(3)) say(`ent ${e} ${pos()}`);
    say('clear 0');
    for (const [e, n, p] of real) if (rnd(20)) say(`real ${e} ${n} ${p} 0 0 0`);
    if (!rnd(6)) loops.push([20 + rnd(30), pick(mono), 3 + rnd(12), coord(900), coord(900), coord(90)]);
    loops = loops.filter((l) => l[2]-- > 0);
    for (const l of loops) {
      const v = [rnd(2) * 900, -300, 0];
      say(`loop ${l[0]} ${l[1]} ${l[3]} ${l[4]} ${l[5]} ${v.join(' ')}`);
      l[3] += v[0] / 60 | 0; l[4] -= 5;
    }
    if (!rnd(5)) say(`loop ${me} ${mono[4]} 0 0 0 0 0 0`);
    if (!rnd(40)) say(`stoploop ${20 + rnd(30)}`);
    for (let i = rnd(busy); i > 0; i--) {
      const k = rnd(10);
      if (k < 5) say(`start ${2 + rnd(10)} ${rnd(8)} ${pick(names)}`);
      else if (k < 8) say(`startat ${rnd(12)} ${rnd(8)} ${pick(names)} ${pos()}`);
      else say(`local ${pick([1, 6, 7])} ${pick(names)}`);
    }
    for (let i = again && rnd(again); i > 0; i--) say(`again ${2 + rnd(10)} ${rnd(8)} ${pick(names)}`);
    if (f === 15) { say('badhandle'); say('start 9 3 sound/none/missing.wav'); }
    if (f === 25) say('cvar s_show 1');
    if (f === 35) say('cvar s_show 2');
    if (f === 37) say('cvar s_show 0');
    if (al && f === 40) say('gain 0.25');
    if (al && f === 45) say('gain 1');
    if (video && f === 50) say(`video ${video}`);
    if (f % 50 === 49) { say('list'); say('info'); }
    if (f === 20) say('cvar s_volume 0.5');
    if (f === 60) say('cvar s_volume 1.0');
    if (f === 70) say('cvar s_doppler 0');
    if (f === 90) say('cvar s_doppler 1');
    if (al && f === 100) say('cvar s_muted 1');
    if (al && f === 105) say('cvar s_muted 0');
    if (!al && f === 100) say('cvar s_muted 1');
    if (!al && f === 105) say('cvar s_muted 0');
    if (music && f === 10) say(`music ${music}`);
    if (music && f === 150) say(`music ${names[2]} -`);
    if (music && f === 180) say('stopmusic');
    if (f > 30 && f < 60) say(`raw 1 600 22050 2 1 0.5 -1 ${f}`);
    if (f > 110 && f < 130) say(`raw 2 400 11025 ${al ? 2 : 1 + (f & 1)} ${al ? 1 : 1 + (f >> 1 & 1)} 0.75 ${al ? -1 : 5} ${f}`);
    if (f === 200) say('stopall');
    if (f === 210) { say('disable'); say('begin'); }
    say(al ? `update ${played} ${Math.round(rate * 0.045)}` : `update ${played}`);
    if (f % 40 === 39) say('dump');
    const ms = (10 + rnd(14)) * step;
    t += ms;
    played += Math.floor(ms * rate / 1000);
  }
  return out.join('\n') + '\n';
}
const w = (n, s) => writeFileSync(here + n, s);
w('base_calm.txt', scenario(false, { rate: 22050, frames: 240, busy: 3, seed: 5, music: 'synth/st16.wav synth/odd.wav' }));
w('base_busy.txt', scenario(false, { rate: 48000, frames: 220, busy: 40, seed: 9, full: 16384, music: 'synth/st8.wav synth/s8.wav' }));
w('base_float.txt', scenario(false, { rate: 44100, chunk: 512, frames: 120, busy: 6, seed: 11, full: 16384, float: 1 }));
w('al_calm.txt', scenario(true, { rate: 48000, frames: 240, busy: 3, seed: 5, music: 'synth/st16.wav synth/odd.wav' }));
w('al_busy.txt', scenario(true, { rate: 48000, frames: 220, busy: 40, seed: 9, music: 'synth/tiny.wav synth/s8.wav' }));
w('al_44100.txt', scenario(true, { rate: 44100, frames: 160, busy: 8, seed: 13 }));
w('base_memory.txt', scenario(false, { rate: 44100, frames: 200, busy: 4, seed: 17, setup: ['megs 1'], sounds: 61, again: 4, music: '- -' }));
w('base_adpcm.txt', scenario(false, { rate: 22050, frames: 200, busy: 12, seed: 19, setup: ['compress adpcm'] }));
w('base_wavelet.txt', scenario(false, { rate: 22050, frames: 200, busy: 12, seed: 23, setup: ['compress wavelet'] }));
w('base_mulaw.txt', scenario(false, { rate: 22050, frames: 200, busy: 12, seed: 29, setup: ['compress mulaw'] }));
w('base_video.txt', scenario(false, { rate: 48000, frames: 200, busy: 4, seed: 31, video: 29.97, music: 'synth/odd.wav synth/chunk.wav' }));

function voip() {
  seed = 41;
  const out = [];
  const say = (x) => out.push(x);
  // not in a game yet: nothing may start
  say('set cl_voipSend 1'); say('capture'); say('voip muteall'); say('state 1 1 0'); say('voip muteall'); say('start'); say('capture');
  for (let i = 0; i < 8; i++) say(`join ${i} ${i === 5 ? 0 : 1}`);
  const talk = Array.from({ length: 8 }, () => ({ gen: 1, seq: 0 }));
  const targets = ['spatial', 'all', 'none', 'spatial,1,2', '1 2 63 64', 'attacker', 'crosshair, spatial', 'ALL', '7,99999999999', 'nobody 4', 'spatial all'];
  const talkTo = (id) => `${['ignore', 'unignore'][rnd(2)]} ${id}`;
  for (let f = 0; f < 1500; f++) {
    if (!rnd(12)) say(`set cl_voipSend ${rnd(2)}`);
    if (!rnd(25)) say(`set cl_voipSendTarget ${pick(targets)}`);
    if (!rnd(60)) say(`asks ${rnd(10) - 2} ${rnd(80) - 2}`);
    if (!rnd(120)) say(`set cl_voipUseVAD ${rnd(2)}`);
    if (!rnd(150)) say(`set cl_voipCaptureMult ${pick(['0', '1', '2.0', '2.0', '3.7'])}`);
    if (!rnd(200)) say(`set rate ${pick(['25000', '25000', '8000'])}`);
    if (!rnd(90)) say('set cl_voip 1');
    if (!rnd(200)) say('set sv_voip ' + pick([0, 1, 1, 1]));
    if (!rnd(200)) say(`state ${pick(['1 1 0', '1 1 0', '1 1 1', '0 1 0', '1 0 0'])}`);
    if (!rnd(30)) say('state 1 1 0');
    if (!rnd(12)) {
      // back to where voices can be heard
      const s = rnd(8);
      for (const x of ['state 1 1 0', 'set cl_voip 1', 'set sv_voip 1', 'set rate 25000', 'voip unmuteall', `voip unignore ${s}`, `voip gain ${s} 1.25`, 'server 3 unmuteall', `server 3 unignore ${s}`, `load ${s} 0`, 'load 3 0', 'set cl_voipCaptureMult 2.0']) say(x);
    }
    if (!rnd(300)) { say('disconnect'); say('write 0'); say('wipe'); say('voip gain 1'); say('start'); say('state 1 1 0'); }
    if (!rnd(15)) say('voip ' + pick(['', 'gain', 'gain 3', 'gain 77', 'gain 1.5', 'gain 4 0', 'gain 4 -2', 'gain 4 0.75', 'gain x 2', 'gain 2 1.3', 'muteall', 'unmuteall', 'unmuteall', 'unmuteall', talkTo(rnd(8)), talkTo(99), talkTo('bob')]));
    if (!rnd(15)) say(`server ${rnd(8)} ${pick(['muteall', 'unmuteall', 'unmuteall', talkTo(rnd(8)), talkTo(80), 'hello'])}`);
    if (!rnd(40)) say(`load ${rnd(8)} ${pick([0, 0, 65])}`);
    if (!rnd(300)) say(`join ${rnd(8)} 1`);
    say(`mic ${pick([480, 800, 1000, 3000, rnd(20) ? 700 : 13000])} ${pick([100, 900, 3000, 20000])} ${f}`);
    say('capture');
    if (!rnd(3)) say('meter');
    if (rnd(4)) say(`write ${rnd(3) ? 0 : 1}`);
    if (rnd(3)) {
      const s = pick([0, 1, 2, 4, 5, 6, 7]);
      const t = talk[s];
      if (!rnd(10)) { t.gen = t.gen % 255 + 1; t.seq = 0; }
      const n = 1 + rnd(3);
      say(`talk ${s} ${t.gen} ${t.seq} ${n} ${pick([0, 40, 200, 700, rnd(40) ? 90 : 5000])} ${rnd(30) ? rnd(4) : 4} ${rnd(256)}`);
      t.seq += rnd(8) ? n : pick([-3, 2, 5, 9, 40]);
      if (t.seq < 0) t.seq = 0;
    }
    if (rnd(3)) say(`snap ${rnd(4) ? 3 : rnd(8)} ${pick([1400, 4000, 16384])}`);
  }
  return out.join('\n') + '\n';
}
w('voip.txt', voip());
