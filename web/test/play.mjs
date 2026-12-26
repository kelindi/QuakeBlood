// Runs the game and takes pictures:
//   node web/test/play.mjs --game name=folder --out folder [--driver metal] [--args "+map oa_dm3"] step...
// A step is wait:<seconds>, shot:<name>, key:<code>, hold:<code>:<seconds>, type:<text>, click, move:<dx>,<dy>, command:<line>,
// or until:<JavaScript>.
import { mkdir } from 'node:fs/promises';
import { join, resolve } from 'node:path';
import { openBrowser } from './browser.mjs';
import { serve } from '../serve.mjs';

const options = { driver: 'metal', args: '', out: '.', games: {}, width: '1280', height: '720' }, steps = [], args = process.argv.slice(2);
while (args.length) {
  const a = args.shift();
  if (a === '--game') { const [name, folder] = args.shift().split('='); (options.games[name] ??= []).push(resolve(folder)); }
  else if (a.startsWith('--')) options[a.slice(2)] = args.shift();
  else steps.push(a);
}
await mkdir(options.out, { recursive: true });
const server = await serve({ port: 0, games: options.games }), wait = s => new Promise(done => setTimeout(done, s * 1000));
let browser;
try {
  browser = await openBrowser({ width: +options.width, height: +options.height, args: ['--use-angle=' + options.driver, '--enable-gpu', '--ignore-gpu-blocklist'] });
  const page = await browser.openPage('http://127.0.0.1:' + server.port + '/?' + new URLSearchParams({ args: options.args }));
  await page.until('window.game && (game.frames > 2 || game.ended)', 300);
  let x = 640, y = 360;
  for (const step of steps) {
    const [what, rest = ''] = [step.split(':')[0], step.slice(step.indexOf(':') + 1)];
    if (await page.eval('game.ended')) { console.log('ended before ' + step); break; }
    if (what === 'wait') await wait(+rest);
    if (what === 'shot') { const path = join(options.out, rest + '.png'); await page.screenshot(path); console.log(path + ' ' + await page.eval('JSON.stringify({frames: game.frames, catcher: game.catcher, work: +game.work.toFixed(1), slowest: +game.slowest.toFixed(1), programs: game.programs.count})')); await page.eval('game.slowest = 0'); }
    if (what === 'key') { await page.key('down', rest, rest.replace(/^Key/, '').toLowerCase()); await wait(0.06); await page.key('up', rest); await wait(0.06); }
    if (what === 'hold') { const [code, s] = rest.split(':'); await page.key('down', code, code.replace(/^Key/, '').toLowerCase()); await wait(+s); await page.key('up', code); }
    if (what === 'type') for (const c of rest) { const code = /[a-z]/i.test(c) ? 'Key' + c.toUpperCase() : /\d/.test(c) ? 'Digit' + c : c === ' ' ? 'Space' : c === '_' ? 'Minus' : 'Unknown'; await page.key('down', code, c); await page.key('up', code, c); }
    if (what === 'click') { await page.mouse('mousePressed', x, y, { button: 'left', buttons: 1, clickCount: 1 }); await wait(0.1); await page.mouse('mouseReleased', x, y, { button: 'left', clickCount: 1 }); }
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
