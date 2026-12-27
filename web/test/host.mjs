// What the page does beside the game: downloads, pasting, a page that is hidden and comes back.
//   node web/test/host.mjs <folder of a game with the map oa_dm3>
import { mkdtemp, readdir, readFile, rm } from 'node:fs/promises';
import { tmpdir } from 'node:os';
import { join, resolve } from 'node:path';
import { openBrowser } from './browser.mjs';
import { serve } from '../serve.mjs';

let failures = 0;
const check = (what, ok, more = '') => { console.log((ok ? 'ok: ' : 'FAILED: ') + what + (more && ' ' + more)); if (!ok) failures++; };
const wait = s => new Promise(done => setTimeout(done, s * 1000));
const downloads = await mkdtemp(join(tmpdir(), 'quake-blood-downloads-')), server = await serve({ port: 0, games: { baseoa: [resolve(process.argv[2])] } });
const browser = await openBrowser({ args: ['--use-angle=metal', '--enable-gpu', '--ignore-gpu-blocklist'] });
try {
  const page = await browser.openPage('http://127.0.0.1:' + server.port + '/?args=' + encodeURIComponent('+set sv_pure 0 +map oa_dm3'));
  const command = line => page.eval('game.engine.call("qb_command", ' + JSON.stringify(line) + ')');
  await page.until("window.game && game.frames > 100 && game.log.includes('entered the game')", 120);

  await browser.send('Browser.setDownloadBehavior', { behavior: 'allow', downloadPath: downloads });
  await command('screenshot saved');
  await page.until("game.store.all().then(f => f.some(x => x[0] === 'baseoa/screenshots/saved.tga'))");
  await command('savefile screenshots/saved.tga');
  let files = [];
  for (let i = 0; i < 50 && !files.includes('saved.tga'); i++) { await wait(0.1); files = await readdir(downloads); }
  check('savefile downloads the file', files.join() === 'saved.tga', files.join());
  const bytes = files.length ? await readFile(join(downloads, files[0])) : Buffer.alloc(18);
  check('it is a whole picture', bytes[2] === 2 && bytes.length === 18 + bytes.readUInt16LE(12) * bytes.readUInt16LE(14) * 3, bytes.length + ' bytes');
  await command('savefile nothing/here');
  await page.until("game.log.includes('usage: savefile')");

  const press = async (code, key, more) => { await page.key('down', code, key, more); await wait(0.05); await page.key('up', code, key); await wait(0.05); };
  const paste = text => page.eval('(d => { d.setData("text/plain", ' + JSON.stringify(text) + '); document.getElementById("canvas").dispatchEvent(new ClipboardEvent("paste", { clipboardData: d, bubbles: true, cancelable: true })); })(new DataTransfer())');
  await press('Backquote', '`');
  await wait(0.5);
  await paste('\\seta pasted_here "two words"');
  await wait(0.2);
  await press('Enter');
  await wait(0.3);
  check('pasting into the console', (await page.eval('game.engine.cvar("pasted_here")')) === 'two words');
  await paste('\\echo first\nsecond');
  await wait(0.2);
  await press('Enter');
  await wait(0.3);
  check('of several lines the first is taken', await page.eval("/^first$/m.test(game.log.split('\\n').slice(-4).join('\\n'))"), JSON.stringify(await page.eval('game.log.slice(-120)')));
  await press('Backquote', '`');

  // a window put away hides its page
  await page.eval('game.audio.start?.()').catch(() => {});
  await page.mouse('mousePressed', 600, 300, { button: 'left', clickCount: 1 });
  await page.mouse('mouseReleased', 600, 300, { button: 'left', clickCount: 1 });
  await command('addbot Grism 4');
  await wait(3);
  const facts = () => page.eval('({ hidden: document.hidden, frames: game.frames, sound: game.audio.context.state, underruns: game.audio.underruns, ended: game.ended, problems: game.problems.size, work: game.work })');
  const before = await facts();
  await page.call('Emulation.setFocusEmulationEnabled', { enabled: false });
  const { windowId } = await page.call('Browser.getWindowForTarget'), show = windowState => browser.send('Browser.setWindowBounds', { windowId, bounds: { windowState } });
  await show('minimized');
  await wait(1);
  const hidden = await facts();
  await wait(20);
  const later = await facts();
  await show('normal');
  await page.call('Emulation.setFocusEmulationEnabled', { enabled: true });
  await wait(3);
  const back = await facts();
  console.log(JSON.stringify({ before, hidden, later, back }));
  check('the page knows that it is hidden', !before.hidden && hidden.hidden && !back.hidden);
  check('a hidden page keeps about one frame a second', later.frames - hidden.frames >= 10 && later.frames - hidden.frames <= 30, String(later.frames - hidden.frames));
  check('its sound rests and comes back', before.sound === 'running' && later.sound === 'suspended' && back.sound === 'running');
  check('it draws again and is still in the game', back.frames - later.frames > 60 && !back.ended && !(await page.eval("/timed out|disconnected|ERROR/i.test(game.log)")));
  check('no problems', back.problems === 0, await page.eval('[...game.problems.keys()].join(" ")'));
} catch (error) { check(String(error.stack), false); } finally { await browser.close(); await server.close(); await rm(downloads, { recursive: true, force: true }); }
process.exit(failures ? 1 : 0);
