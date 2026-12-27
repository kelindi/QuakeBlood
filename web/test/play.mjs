// Runs the game and takes pictures:
//   node web/test/play.mjs --game name=folder --out folder [--browser webkit|firefox] [--driver metal] [--args "+map oa_dm3"] [--connect server]
//     [--port 0] [--profile folder] [--base game] step...
// A step is wait:<seconds>, shot:<name>, key:<code>, hold:<code>:<seconds>, type:<text>, click, move:<dx>,<dy>, tap:<x>,<y>, command:<line>, reload,
// dump:<kept file>:<name>, or until:<JavaScript>.
import { mkdir, writeFile } from 'node:fs/promises';
import { join, resolve } from 'node:path';
import { openBrowser } from './browser.mjs';
import { openWebkit } from './webkit.mjs';
import { openFirefox } from './firefox.mjs';
import { serve } from '../serve.mjs';

const options = { driver: 'metal', args: '', out: '.', games: {}, width: '1280', height: '720' }, steps = [], args = process.argv.slice(2);
while (args.length) {
  const a = args.shift();
  if (a === '--game') { const [name, folder] = args.shift().split('='); (options.games[name] ??= []).push(resolve(folder)); }
  else if (a.startsWith('--')) options[a.slice(2)] = args.shift();
  else steps.push(a);
}
await mkdir(options.out, { recursive: true });
const server = await serve({ port: +(options.port ?? 0), games: options.games }), wait = s => new Promise(done => setTimeout(done, s * 1000));
let browser;
try {
  const size = { width: +options.width, height: +options.height };
  browser = options.browser === 'webkit' ? await openWebkit(size) : options.browser === 'firefox' ? await openFirefox(size) : await openBrowser({ profile: options.profile, ...size, args: ['--use-angle=' + options.driver, '--enable-gpu', '--ignore-gpu-blocklist'] });
  const page = await browser.openPage('http://127.0.0.1:' + server.port + '/?' + new URLSearchParams({ args: options.args, ...(options.connect ? { connect: options.connect } : {}), ...(options.base ? { game: options.base } : {}) }));
  await page.until('window.game && (game.frames > 2 || game.ended)', 300);
  let x = 640, y = 360;
  console.log('started after ' + await page.eval('Math.round(performance.now())') + ' ms');
  for (const step of steps) {
    const [what, rest = ''] = [step.split(':')[0], step.slice(step.indexOf(':') + 1)];
    if (await page.eval('game.ended')) { console.log('ended before ' + step); break; }
    if (what === 'wait') await wait(+rest);
    if (what === 'shot') { const path = join(options.out, rest + '.png'); await page.screenshot(path); console.log(path + ' ' + await page.eval('JSON.stringify({frames: game.frames, catcher: game.catcher, work: +game.work.toFixed(1), slowest: +game.slowest.toFixed(1), programs: game.programs.count})')); await page.eval('game.slowest = 0'); }
    if (what === 'key') { await page.key('down', rest, rest.replace(/^Key/, '').toLowerCase()); await wait(0.06); await page.key('up', rest); await wait(0.06); }
    if (what === 'hold') { const [code, s] = rest.split(':'); await page.key('down', code, code.replace(/^Key/, '').toLowerCase()); await wait(+s); await page.key('up', code); }
    if (what === 'type') for (const c of rest) { const code = /[a-z]/i.test(c) ? 'Key' + c.toUpperCase() : /\d/.test(c) ? 'Digit' + c : c === ' ' ? 'Space' : c === '_' ? 'Minus' : 'Unknown'; await page.key('down', code, c); await page.key('up', code, c); }
    if (what === 'reload') { const from = Date.now(); await page.goto(await page.eval('location.href')); await wait(0.3); await page.until('window.game && (game.frames > 2 || game.ended)', 300); console.log('reloaded in ' + (Date.now() - from) + ' ms'); }
    if (what === 'dump') { const [path, to] = rest.split(':'); const data = await page.eval('game.store.all().then(f => { const b = f.find(x => x[0] === ' + JSON.stringify(path) + ')[1]; let s = ""; for (let i = 0; i < b.length; i += 8192) s += String.fromCharCode(...b.subarray(i, i + 8192)); return btoa(s); })'); await writeFile(join(options.out, to), Buffer.from(data, 'base64')); }
    if (what === 'click') { await page.mouse('mousePressed', x, y, { button: 'left', buttons: 1, clickCount: 1 }); await wait(0.1); await page.mouse('mouseReleased', x, y, { button: 'left', clickCount: 1 }); }
    // a click at a place of the menus, which are 640 by 480; "off" is how far left of 0 the game lets the cursor go
    if (what === 'tap') { const [vx, vy] = rest.split(',').map(Number); await page.eval('(e => { const t = Math.floor(performance.now()); e.call("qb_mouse", -4096, -4096); e.call("qb_mouse", ' + (vx + +(options.off ?? 0)) + ', ' + vy + '); e.call("qb_key", 178, true, t); e.call("qb_key", 178, false, t); })(game.engine)'); await wait(0.3); }
    if (what === 'move') { const [dx, dy] = rest.split(',').map(Number); x += dx; y += dy; await page.mouse('mouseMoved', x, y); }
    if (what === 'command') await page.eval('game.engine.call("qb_command", ' + JSON.stringify(rest) + ')');
    if (what === 'until') console.log(rest + ' = ' + await page.until(rest, 120));
  }
  console.log((await page.eval('game.log')).slice(-(options.log ?? 6000)));
  for (const l of page.lines.filter(l => !l.startsWith('log:')).slice(0, 40)) console.log(l);
} finally {
  await browser?.close();
  await server.close();
}
