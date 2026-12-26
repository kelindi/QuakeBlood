// Two players on one server talk to each other with the browser's made-up microphone, which beeps:
//   node web/test/voice.mjs --game name=folder --connect ws://127.0.0.1:27961 [--driver metal]
// Prints how loud the listener's speakers are before, during and after, and the pitch at both ends.
import { resolve } from 'node:path';
import { openBrowser } from './browser.mjs';
import { serve } from '../serve.mjs';

const options = { driver: 'metal', games: {} }, args = process.argv.slice(2);
while (args.length) {
  const a = args.shift().slice(2), value = args.shift();
  if (a === 'game') { const [name, folder] = value.split('='); (options.games[name] ??= []).push(resolve(folder)); } else options[a] = value;
}
const RATE = 48000, wait = s => new Promise(done => setTimeout(done, s * 1000));
const loudness = v => Math.sqrt(v.reduce((sum, x) => sum + x * x, 0) / Math.max(v.length, 1));
// The strongest frequency between 100 and 4000 Hz in the loudest part.
function pitch(v, rate) {
  const n = 4096;
  let best = 0, at = 0;
  for (let i = 0; i + n <= v.length; i += n / 2) { const l = loudness(v.slice(i, i + n)); if (l > best) { best = l; at = i; } }
  let most = 0, found = 0;
  for (let f = 100; f <= 4000; f += 5) {
    let re = 0, im = 0;
    for (let i = 0; i < n; i++) { const w = 0.5 - 0.5 * Math.cos(2 * Math.PI * i / n), p = 2 * Math.PI * f * i / rate; re += w * (v[at + i] ?? 0) * Math.cos(p); im += w * (v[at + i] ?? 0) * Math.sin(p); }
    if (re * re + im * im > most) { most = re * re + im * im; found = f; }
  }
  return found;
}
// How strong one frequency is where it is strongest: 1 for a full sine wave.
function tone(v, rate, f) {
  const n = 4096;
  let most = 0;
  for (let i = 0; i + n <= v.length; i += n / 2) {
    let re = 0, im = 0;
    for (let k = 0; k < n; k++) { const w = 1 - Math.cos(2 * Math.PI * k / n), p = 2 * Math.PI * f * k / rate; re += w * v[i + k] * Math.cos(p); im += w * v[i + k] * Math.sin(p); }
    most = Math.max(most, 2 * Math.hypot(re, im) / n);
  }
  return most;
}
const command = (page, line) => page.eval('game.engine.call("qb_command", ' + JSON.stringify(line) + ')');

const server = await serve({ port: 0, games: options.games });
const browser = await openBrowser({ args: ['--use-angle=' + options.driver, '--enable-gpu', '--ignore-gpu-blocklist', '--use-fake-device-for-media-stream', '--use-fake-ui-for-media-stream'] });
let failed = false;
const expect = (what, ok) => { console.log((ok ? 'ok   ' : 'FAIL ') + what); failed ||= !ok; };
try {
  const join = async name => {
    const page = await browser.openPage('http://127.0.0.1:' + server.port + '/?' + new URLSearchParams({ connect: options.connect, args: '+set name ' + name + ' +set s_volume 1 +set s_musicvolume 0 +set cl_voip 1' }));
    await page.until('window.game && (game.frames > 2 || game.ended)', 300);
    // sound needs a click; and from here on both ends are written down
    await page.mouse('mousePressed', 640, 360, { button: 'left', buttons: 1, clickCount: 1 });
    await page.mouse('mouseReleased', 640, 360, { button: 'left', clickCount: 1 });
    await page.eval(`(() => { const a = game.audio, push = a.push, take = a.takeCapture; game.heard = []; game.said = [];
      a.push = function (start, samples) { for (let i = 0; i < samples.length; i += 2) game.heard.push(samples[i]); return push.call(this, start, samples); };
      a.takeCapture = function () { const s = take.call(this); for (const v of s) game.said.push(v / 32768); return s; }; })()`);
    return page;
  };
  const speaker = await join('Speaker'), listener = await join('Listener');
  for (const page of [speaker, listener]) await page.until('game.flags & 0x200 && game.programs.count >= 2', 60);
  await wait(3);
  const collect = async (page, what) => { const text = await page.eval('(() => { const s = JSON.stringify(game.' + what + '.map(v => +v.toFixed(4))); game.' + what + ' = []; return s; })()'); return JSON.parse(text); };
  const rate = await listener.eval('game.audio.rate');
  await collect(listener, 'heard');
  await wait(2);
  const before = await collect(listener, 'heard');
  expect('the microphone is off before anyone speaks', await speaker.eval('game.audio.mic === null') && (await collect(speaker, 'said')).length === 0);
  await command(speaker, 'set cl_voipSendTarget all;+voiprecord');
  await wait(4);
  const during = await collect(listener, 'heard'), said = await collect(speaker, 'said');
  await command(speaker, '-voiprecord');
  await wait(1);
  await collect(listener, 'heard'); await collect(speaker, 'said');
  await wait(2);
  const after = await collect(listener, 'heard'), late = await collect(speaker, 'said');
  const f = pitch(said, RATE), heard = v => +tone(v, rate, f).toFixed(5), quiet = Math.max(heard(before), heard(after));
  console.log(JSON.stringify({ saidSeconds: +(said.length / RATE).toFixed(2), pitch: f, said: tone(said, RATE, f), before: heard(before), during: heard(during), after: heard(after), strongest: pitch(during, rate) }));
  expect('the voice is heard, and only while speaking', before.length > 0 && heard(during) > 0.02 && heard(during) > 10 * quiet);
  // short beeps gain overtones on the way, so another one may be a little stronger
  expect('at the same pitch', loudness(said) > 0.002 && heard(during) > 0.5 * tone(during, rate, pitch(during, rate)));
  expect('the microphone is off again', late.length === 0);
  await command(listener, 'voip ignore 0; voip ignore 1');
  await wait(0.5); await collect(listener, 'heard');
  await command(speaker, '+voiprecord'); await wait(3); await command(speaker, '-voiprecord');
  expect('an ignored player is not heard', (h => { console.log('ignored: ' + h); return h < Math.max(2 * quiet, 0.005); })(heard(await collect(listener, 'heard'))));
  for (const [name, page] of [['Speaker', speaker], ['Listener', listener]]) { expect(name + ' had no problems', await page.eval('game.problems.size === 0 && !game.ended')); console.log((await page.eval('game.log')).slice(-(options.log ?? 500))); }
} finally {
  await browser.close();
  await server.close();
}
process.exit(failed ? 1 : 0);
