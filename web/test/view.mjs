// Takes pictures of maps in the viewer:
//   node web/test/view.mjs --game name=folder --out folder [--driver metal] [--args "+set r_hdr 0"] map[@x,y,z,pitch,yaw]...
import { mkdir } from 'node:fs/promises';
import { join, resolve } from 'node:path';
import { openBrowser } from './browser.mjs';
import { serve } from '../serve.mjs';

const options = { driver: 'metal', args: '', out: '.', games: {} }, shots = [], args = process.argv.slice(2);
while (args.length) {
  const a = args.shift();
  if (a === '--game') { const [name, folder] = args.shift().split('='); (options.games[name] ??= []).push(resolve(folder)); }
  else if (a.startsWith('--')) options[a.slice(2)] = args.shift();
  else shots.push(a);
}
await mkdir(options.out, { recursive: true });
const server = await serve({ port: 0, games: options.games });
let browser;
try {
  browser = await openBrowser({ args: ['--use-angle=' + options.driver, '--enable-gpu', '--ignore-gpu-blocklist'] });
  const [first] = shots[0].split('@');
  const page = await browser.openPage('http://127.0.0.1:' + server.port + '/viewer.html?' + new URLSearchParams({ map: first, args: options.args }));
  const settled = () => page.until('viewer.ready || (viewer.problems.size && [...viewer.problems.keys()].join("\\n"))', 300);
  await settled();
  console.log(await page.eval('(gl => { if (!gl) return "no WebGL"; const i = gl.getExtension("WEBGL_debug_renderer_info"); return gl.getParameter(i ? i.UNMASKED_RENDERER_WEBGL : gl.RENDERER); })(viewer.video.back?.gl)'));
  let number = 0;
  for (const shot of shots) {
    const [map, place] = shot.split('@');
    if (await page.eval('viewer.map') !== map) {
      await page.eval('viewer.ready = false; { const s = document.getElementById("map"); s.value = ' + JSON.stringify(map) + '; s.dispatchEvent(new Event("change")); } 0');
      await settled();
    }
    if (place) await page.eval('viewer.engine.call("qb_view_place", ' + place.split(',').map(Number).join(',') + ')');
    const from = await page.eval('viewer.frames');
    await page.until('viewer.frames > ' + (from + 40), 60).catch(error => console.log(error.message));
    const path = join(options.out, String(number++).padStart(2, '0') + '-' + map + '.png');
    await page.screenshot(path);
    console.log(path + ' at ' + await page.eval('[0,1,2,3,4].map(i => viewer.engine.call("qb_view_at", i).toFixed(0)).join(",") + " " + document.getElementById("numbers").textContent'));
  }
  const seen = new Set();
  for (const l of page.lines) if (!seen.has(l)) { seen.add(l); if (seen.size <= 60) console.log(l); }
  console.log(page.lines.length + ' lines, ' + await page.eval('viewer.problems.size') + ' problems');
} finally {
  await browser?.close();
  await server.close();
}
