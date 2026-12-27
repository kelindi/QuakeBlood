// Compiles every shader program in a real browser: node web/test/shaders.mjs [metal|swiftshader|gl|firefox]
// Metal is the default on a Mac, where headless Chromium has no WebGL 2 unless told which driver to take.
import { openBrowser } from './browser.mjs';
import { openFirefox } from './firefox.mjs';
import { serve } from '../serve.mjs';

const server = await serve({ port: 0 }), driver = process.argv[2] ?? (process.platform === 'darwin' ? 'metal' : undefined);
let browser;
try {
  browser = driver === 'firefox' ? await openFirefox() : await openBrowser({ args: driver ? ['--use-angle=' + driver, '--enable-gpu', '--ignore-gpu-blocklist'] : [] });
  const page = await browser.openPage('http://127.0.0.1:' + server.port + '/check.html');
  const result = await page.until('window.result', 600);
  const { problems, ...facts } = result;
  console.log(JSON.stringify(facts));
  for (const p of problems.slice(0, 40)) console.log(p + '\n');
  for (const l of page.lines.slice(0, 40)) console.log(l);
  console.log(problems.length + ' problems');
  process.exitCode = problems.length ? 1 : 0;
} finally {
  await browser?.close();
  await server.close();
}
