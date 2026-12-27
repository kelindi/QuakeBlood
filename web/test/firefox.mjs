// Drives a headless Firefox over WebDriver BiDi, with nothing installed. It gives the same page object as browser.mjs.
// FIREFOX names the program inside a copy of Firefox kept for tests: this never looks for one, so that it cannot take
// the player's own. Every run has a new profile, which is removed again.
import { spawn } from 'node:child_process';
import { mkdtemp, rm, writeFile } from 'node:fs/promises';
import { tmpdir } from 'node:os';
import { join } from 'node:path';

// Nothing that asks, reports or updates; the microphone and the camera are refused without a question.
const SETTINGS = {
  'app.update.disabledForTesting': true, 'browser.shell.checkDefaultBrowser': false, 'browser.aboutwelcome.enabled': false,
  'browser.startup.homepage_override.mstone': 'ignore', 'browser.startup.page': 0, 'datareporting.policy.dataSubmissionEnabled': false,
  'datareporting.healthreport.uploadEnabled': false, 'toolkit.telemetry.enabled': false, 'toolkit.telemetry.unified': false,
  'extensions.update.enabled': false, 'network.captive-portal-service.enabled': false, 'network.connectivity-service.enabled': false,
  'services.settings.server': 'data:,', 'permissions.default.microphone': 2, 'permissions.default.camera': 2, 'geo.enabled': false,
};
const BUTTONS = { left: 0, middle: 1, right: 2 };
// the keys WebDriver has its own characters for
const special = n => String.fromCharCode(0xe000 + n);
const KEYS = {
  Enter: special(7), Escape: special(12), Tab: special(4), Backspace: special(3), Space: ' ', ArrowLeft: special(0x12), ArrowUp: special(0x13),
  ArrowRight: special(0x14), ArrowDown: special(0x15), ShiftLeft: special(8), ControlLeft: special(9), AltLeft: special(10), Backquote: '`',
};

export async function openFirefox({ width = 1280, height = 720 } = {}) {
  if (!process.env.FIREFOX) throw new Error('FIREFOX must name the program of a Firefox kept for tests');
  const profile = await mkdtemp(join(tmpdir(), 'quake-blood-firefox-'));
  await writeFile(join(profile, 'user.js'), Object.entries(SETTINGS).map(([name, value]) => 'user_pref(' + JSON.stringify(name) + ', ' + JSON.stringify(value) + ');\n').join(''));
  const child = spawn(process.env.FIREFOX, ['--headless', '--no-remote', '--profile', profile, '--remote-debugging-port', '0'],
    { stdio: ['ignore', 'ignore', 'pipe'], env: { ...process.env, MOZ_HEADLESS: '1', MOZ_CRASHREPORTER_DISABLE: '1' } });
  const gone = new Promise(done => child.once('exit', done));
  async function close() {
    if (child.exitCode === null) { child.kill(); const timer = setTimeout(() => child.kill('SIGKILL'), 5000); await gone; clearTimeout(timer); }
    await rm(profile, { recursive: true, force: true, maxRetries: 5, retryDelay: 100 });
  }
  try {
    const address = await new Promise((done, failed) => {
      let text = '';
      child.stderr.on('data', d => { text += d; const m = /WebDriver BiDi listening on (ws:\S+)/.exec(text); if (m) done(m[1]); });
      child.once('exit', code => failed(new Error('Firefox ended with ' + code + '\n' + text)));
      child.once('error', failed);
    });
    const socket = new WebSocket(address + '/session'), waiting = new Map(), listeners = [];
    await new Promise((done, failed) => { socket.onopen = done; socket.onerror = () => failed(new Error('no connection to Firefox')); });
    let next = 1;
    socket.onmessage = ({ data }) => {
      const m = JSON.parse(data);
      if (m.type === 'event') { for (const l of listeners) l(m); return; }
      const w = waiting.get(m.id);
      waiting.delete(m.id);
      if (m.type === 'error') w?.failed(new Error(m.error + ': ' + m.message)); else w?.done(m.result);
    };
    const send = (method, params = {}) => new Promise((done, failed) => { waiting.set(next, { done, failed }); socket.send(JSON.stringify({ id: next++, method, params })); });
    await send('session.new', { capabilities: {} });
    await send('session.subscribe', { events: ['log.entryAdded'] });

    async function openPage(url) {
      const { context } = await send('browsingContext.create', { type: 'tab' }), lines = [];
      listeners.push(m => { if (m.params.source?.context === context) lines.push((m.params.type === 'javascript' ? 'uncaught' : m.params.method ?? m.params.level) + ': ' + m.params.text); });
      await send('browsingContext.setViewport', { context, viewport: { width, height } });
      const act = (type, id, actions, more = {}) => send('input.performActions', { context, actions: [{ type, id, actions, ...more }] });
      const page = {
        lines, call: send,
        goto: to => send('browsingContext.navigate', { context, url: to, wait: 'none' }),
        async eval(expression) {
          const r = await send('script.evaluate', { target: { context }, awaitPromise: true, expression: '(async () => JSON.stringify([await (' + expression + ')]))()' });
          if (r.type === 'exception') throw new Error(r.exceptionDetails.text);
          return JSON.parse(r.result.value)[0];
        },
        async until(expression, seconds = 60) {
          for (const end = Date.now() + seconds * 1000; ;) {
            const value = await page.eval(expression).catch(error => { if (Date.now() > end) throw error; });
            if (value) return value;
            if (Date.now() > end) throw new Error('timed out waiting for ' + expression + '\n' + lines.slice(-20).join('\n'));
            await new Promise(done => setTimeout(done, 100));
          }
        },
        async screenshot(path) { await writeFile(path, Buffer.from((await send('browsingContext.captureScreenshot', { context })).data, 'base64')); },
        key: (type, code) => act('key', 'keyboard', [{ type: type === 'down' ? 'keyDown' : 'keyUp', value: KEYS[code] ?? code.replace(/^(Key|Digit)/, '').toLowerCase() }]),
        mouse(type, x, y, { button = 'left' } = {}) {
          const move = { type: 'pointerMove', x, y };
          return act('pointer', 'mouse', type === 'mouseMoved' ? [move] : [move, { type: type === 'mousePressed' ? 'pointerDown' : 'pointerUp', button: BUTTONS[button] }], { parameters: { pointerType: 'mouse' } });
        },
      };
      if (url) await page.goto(url);
      return page;
    }
    return { openPage, close, send };
  } catch (error) { await close(); throw error; }
}
