// Drives the headless Chromium that Playwright left on this machine, over the DevTools protocol, with nothing
// installed. The browser gets a fresh profile, which is removed again.
import { spawn } from 'node:child_process';
import { mkdtemp, readdir, rm, writeFile } from 'node:fs/promises';
import { homedir, tmpdir } from 'node:os';
import { join } from 'node:path';

async function findBrowser() {
  if (process.env.CHROMIUM) return process.env.CHROMIUM;
  const cache = join(homedir(), 'Library/Caches/ms-playwright');
  const folder = (await readdir(cache)).filter(n => n.startsWith('chromium_headless_shell-')).sort().pop();
  if (!folder) throw new Error('no headless Chromium in ' + cache);
  return join(cache, folder, 'chrome-headless-shell-mac-arm64/chrome-headless-shell');
}

// "args" adds to the command line; --use-angle=metal or --use-angle=swiftshader chooses the graphics driver.
// "profile" is a folder to keep between runs; without it the profile is new and goes away again.
export async function openBrowser({ width = 1280, height = 720, args = [], profile: kept } = {}) {
  const profile = kept ?? await mkdtemp(join(tmpdir(), 'quake-blood-browser-'));
  const child = spawn(await findBrowser(), ['--remote-debugging-port=0', '--user-data-dir=' + profile, '--no-first-run',
    '--mute-audio', '--autoplay-policy=user-gesture-required', '--window-size=' + width + ',' + height, ...args, 'about:blank'], { stdio: ['ignore', 'ignore', 'pipe'] });
  const address = await new Promise((done, failed) => {
    let text = '';
    child.stderr.on('data', d => { text += d; const m = /DevTools listening on (ws:\S+)/.exec(text); if (m) done(m[1]); });
    child.once('exit', code => failed(new Error('the browser ended with ' + code + '\n' + text)));
    child.once('error', failed);
  });
  const socket = new WebSocket(address), waiting = new Map(), listeners = [];
  await new Promise((done, failed) => { socket.onopen = done; socket.onerror = () => failed(new Error('no connection to the browser')); });
  let next = 1;
  socket.onmessage = ({ data }) => {
    const m = JSON.parse(data);
    if (m.id) {
      const w = waiting.get(m.id);
      waiting.delete(m.id);
      if (m.error) w?.failed(new Error(m.error.message)); else w?.done(m.result);
    } else for (const l of listeners) l(m);
  };
  const send = (method, params = {}, sessionId) => new Promise((done, failed) => {
    waiting.set(next, { done, failed });
    socket.send(JSON.stringify({ id: next++, method, params, ...(sessionId ? { sessionId } : {}) }));
  });
  async function close() {
    socket.close();
    if (child.exitCode === null) { const gone = new Promise(done => child.once('exit', done)); child.kill(); await gone; }
    if (!kept) await rm(profile, { recursive: true, force: true, maxRetries: 5, retryDelay: 100 });
  }

  async function openPage(url) {
    const { targetId } = await send('Target.createTarget', { url: 'about:blank' });
    const { sessionId } = await send('Target.attachToTarget', { targetId, flatten: true });
    const call = (method, params) => send(method, params, sessionId);
    const lines = [];
    listeners.push(m => {
      if (m.sessionId !== sessionId) return;
      if (m.method === 'Runtime.consoleAPICalled') lines.push(m.params.type + ': ' + m.params.args.map(a => a.value ?? a.description ?? a.type).join(' '));
      if (m.method === 'Runtime.exceptionThrown') lines.push('uncaught: ' + (m.params.exceptionDetails.exception?.description ?? m.params.exceptionDetails.text));
      if (m.method === 'Log.entryAdded') lines.push(m.params.entry.level + ': ' + m.params.entry.text + ' ' + (m.params.entry.url ?? ''));
      if (m.method === 'Inspector.targetCrashed') lines.push('the page crashed');
    });
    await Promise.all(['Page', 'Runtime', 'Log', 'Inspector'].map(d => call(d + '.enable')));
    await call('Emulation.setFocusEmulationEnabled', { enabled: true });
    await call('Emulation.setDeviceMetricsOverride', { width, height, deviceScaleFactor: 1, mobile: false });
    const page = {
      lines, call,
      goto: url => call('Page.navigate', { url }),
      async eval(expression) {
        const r = await call('Runtime.evaluate', { expression, awaitPromise: true, returnByValue: true, userGesture: false });
        if (r.exceptionDetails) throw new Error(r.exceptionDetails.exception?.description ?? r.exceptionDetails.text);
        return r.result.value;
      },
      // Polls until an expression is truthy, and gives its value.
      async until(expression, seconds = 60) {
        for (const end = Date.now() + seconds * 1000; ;) {
          const value = await page.eval(expression).catch(error => { if (Date.now() > end) throw error; });
          if (value) return value;
          if (Date.now() > end) throw new Error('timed out waiting for ' + expression + '\n' + lines.slice(-20).join('\n'));
          await new Promise(done => setTimeout(done, 100));
        }
      },
      async screenshot(path) { await writeFile(path, Buffer.from((await call('Page.captureScreenshot', { format: 'png' })).data, 'base64')); },
      // A key goes down and stays down until up. "code" is a KeyboardEvent.code.
      key: (type, code, key = code, more = {}) => call('Input.dispatchKeyEvent', { type: type === 'down' ? (more.text ? 'keyDown' : 'rawKeyDown') : 'keyUp', code, key, ...more }),
      mouse: (type, x, y, more = {}) => call('Input.dispatchMouseEvent', { type, x, y, ...more }),
    };
    if (url) await page.goto(url);
    return page;
  }
  return { openPage, close, send };
}
