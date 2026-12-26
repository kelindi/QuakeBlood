// Flies the viewer's camera with real key and mouse events, changes the window's size, and takes the WebGL context
// away: node web/test/fly.mjs --game name=folder --map name --out folder
import { join, resolve } from 'node:path';
import { openBrowser } from './browser.mjs';
import { serve } from '../serve.mjs';

const o = Object.fromEntries([...process.argv.slice(2).join('\n').matchAll(/--(\w+)\n(.*)/g)].map(m => [m[1], m[2]]));
const [name, folder] = o.game.split('='), server = await serve({ port: 0, games: { [name]: [resolve(folder)] } });
let browser, failed = 0;
const check = (what, ok, more = '') => { console.log((ok ? 'ok   ' : 'FAIL ') + what + ' ' + more); if (!ok) failed++; };
try {
  browser = await openBrowser({ args: ['--use-angle=metal', '--enable-gpu', '--ignore-gpu-blocklist'] });
  const page = await browser.openPage('http://127.0.0.1:' + server.port + '/viewer.html?map=' + o.map);
  await page.until('viewer.frames > 5', 300);
  const at = () => page.eval('[0,1,2,3,4].map(i => viewer.engine.call("qb_view_at", i))');
  const wait = ms => new Promise(done => setTimeout(done, ms));
  const a = await at();
  await page.key('down', 'KeyW'); await wait(500); await page.key('up', 'KeyW'); await wait(100);
  const b = await at(), ahead = (b[0] - a[0]) * Math.cos(a[4] * Math.PI / 180) + (b[1] - a[1]) * Math.sin(a[4] * Math.PI / 180);
  check('W flies ahead', ahead > 100 && ahead < 320, ahead.toFixed(0) + ' units');
  await wait(200);
  check('and stops', (await at()).join() === b.join());
  await page.mouse('mouseMoved', 600, 400);
  await page.mouse('mousePressed', 600, 400, { button: 'left', buttons: 1, clickCount: 1 });
  await page.mouse('mouseMoved', 700, 450, { button: 'left', buttons: 1 });
  await wait(200);
  const c = await at(), turned = (b[4] - c[4] + 540) % 360 - 180;
  check('the mouse turns right and down', Math.abs(turned - 11) < 0.1 && Math.abs(c[3] - b[3] - 5.5) < 0.1, turned.toFixed(1) + ' ' + (c[3] - b[3]).toFixed(1));
  await page.mouse('mouseReleased', 700, 450, { button: 'left', clickCount: 1 });
  await wait(200);
  // headless Chromium refuses every pointer lock with WrongDocumentError, so this can only be seen in a real window
  console.log(await page.eval('document.pointerLockElement === document.getElementById("canvas")') ? 'ok   a click locks the pointer' : 'not checked: pointer lock');
  await page.call('Emulation.setDeviceMetricsOverride', { width: 900, height: 600, deviceScaleFactor: 2, mobile: false });
  await page.until('viewer.video.back.gl.canvas.width === 1800', 10);
  check('a new size', await page.eval('viewer.video.back.gl.canvas.height') === 1200);
  await wait(500);
  await page.screenshot(join(o.out, 'fly-size.png'));
  await page.eval('window.loser = viewer.video.back.gl.getExtension("WEBGL_lose_context"); loser.loseContext(); 0');
  await wait(500);
  await page.eval('loser.restoreContext(); 0');
  await wait(3000);
  await page.screenshot(join(o.out, 'fly-restored.png'));
  check('nothing went wrong', await page.eval('viewer.problems.size') === 0, page.lines.join('\n'));
} finally { await browser?.close(); await server.close(); }
process.exitCode = failed ? 1 : 0;
