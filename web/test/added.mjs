// Files the player adds: picks them on a page without a game, drops one into a running game, comes back, removes one.
//   node web/test/added.mjs <folder with a game's pk3 files> [page folder's serve.mjs]
import { readdir, stat } from 'node:fs/promises';
import { join, resolve } from 'node:path';
import { openBrowser } from './browser.mjs';

const folder = resolve(process.argv[2]), { serve } = await import(resolve(process.argv[3] ?? new URL('../serve.mjs', import.meta.url).pathname));
const archives = [];
for (const name of (await readdir(folder)).filter(n => /\.pk3$/i.test(n))) archives.push([(await stat(join(folder, name))).size, join(folder, name)]);
archives.sort((a, b) => a[0] - b[0]);
let failures = 0;
const check = (what, ok, more = '') => { console.log((ok ? 'ok: ' : 'FAILED: ') + what + (more && ' ' + more)); if (!ok) failures++; };
const browser = await openBrowser({ args: ['--use-angle=metal', '--enable-gpu', '--ignore-gpu-blocklist'] });
const runs = 'window.game && game.frames > 2 && !game.ended', kept = "game.added.list(game.engine && 'baseoa').then(f => f.map(x => x.path).join())";
const command = (page, line) => page.eval('game.engine.call("qb_command", ' + JSON.stringify(line) + ')');
let server;
try {
  // a page without a game: files through the picker
  server = await serve({ port: 0 });
  let address = 'http://127.0.0.1:' + server.port + '/?game=baseoa', page = await browser.openPage(address);
  await page.until("window.game && !document.getElementById('choose').hidden");
  const { root } = await page.call('DOM.getDocument'), { nodeId } = await page.call('DOM.querySelector', { nodeId: root.nodeId, selector: '#files' });
  await page.call('DOM.setFileInputFiles', { nodeId, files: archives.map(a => a[1]) });
  await page.until(runs, 120);
  check('picked files start the game', true);
  await page.until("game.added.list('baseoa').then(f => f.length === " + archives.length + ')');
  await page.goto(address);
  await new Promise(done => setTimeout(done, 500));
  await page.until(runs, 120);
  check('they are there on the next visit', (await page.eval(kept)).split(',').length === archives.length);
  await page.goto(address.split('?')[0]);
  await new Promise(done => setTimeout(done, 500));
  await page.until(runs, 120);
  check('also without the name of the game in the address', (await page.eval('game.engine.cvar("com_basegame")')) === 'baseoa');
  await server.close();

  // a served game: one more file dropped on it
  server = await serve({ port: 0, games: { baseoa: [folder] } });
  address = 'http://127.0.0.1:' + server.port + '/';
  page = await browser.openPage(address);
  await page.until(runs, 120);
  const small = archives[0][1].split('/').pop();
  await page.eval('fetch("data/baseoa/' + encodeURIComponent(small) + '").then(r => r.blob()).then(b => { const d = new DataTransfer(); d.items.add(new File([b], "zz-added.pk3")); d.items.add(new File(["seta added_setting 5\\n"], "added.cfg")); dispatchEvent(new DragEvent("drop", { dataTransfer: d })); })');
  await page.until("game.log.includes('2 file(s) added')");
  check('a dropped archive and a settings file are kept', (await page.eval(kept)) === 'baseoa/added.cfg,baseoa/zz-added.pk3');
  await page.goto(address);
  await new Promise(done => setTimeout(done, 500));
  await page.until(runs, 120);
  await command(page, 'exec added');
  await command(page, 'path');
  await command(page, 'addedfiles');
  await page.until("game.log.includes('2 added file(s)')");
  check('the settings file runs on the next visit', (await page.eval('game.engine.cvar("added_setting")')) === '5');
  check('the archive is mounted there', await page.eval("/zz-added\\.pk3 \\(\\d+ files/.test(game.log)"));
  await command(page, 'removeadded baseoa/zz-added.pk3');
  await page.until("game.log.includes('is removed')");
  await command(page, 'removeadded nothing');
  await page.until("game.log.includes('There is no added file nothing')");
  await command(page, 'quit');
  await page.until("game.ended && !document.getElementById('added').hidden");
  check('the end of the game shows what is left', (await page.eval("document.getElementById('added').textContent")).includes('baseoa/added.cfg (1 kB) Remove'));
  await page.eval("document.querySelector('#added button').click()");
  await page.until("document.getElementById('added').hidden");
  check('its button removes it', (await page.eval(kept)) === '');
  check('no problems', (await page.eval('game.problems.size')) === 0, await page.eval('[...game.problems.keys()].join(" ")'));
} catch (error) { check(String(error.stack), false); } finally { await browser.close(); await server?.close(); }
process.exit(failures ? 1 : 0);
