// Drives the headless WebKit that Playwright left on this machine, over its inspector pipe, with nothing installed.
// It gives the same page object as browser.mjs. Every run has a new profile; "profile" and "args" are not for it.
import { spawn } from 'node:child_process';
import { readdir, writeFile } from 'node:fs/promises';
import { homedir } from 'node:os';
import { join } from 'node:path';

async function findWebkit() {
  const cache = join(homedir(), 'Library/Caches/ms-playwright');
  const folder = (await readdir(cache)).filter(n => /^webkit-\d+$/.test(n)).sort().pop();
  if (!folder) throw new Error('no headless WebKit in ' + cache);
  return join(cache, folder, 'pw_run.sh');
}

const MOUSE = { mousePressed: 'down', mouseReleased: 'up', mouseMoved: 'move', mouseWheel: 'wheel' };

export async function openWebkit({ width = 1280, height = 720 } = {}) {
  const child = spawn(await findWebkit(), ['--inspector-pipe', '--headless', '--no-startup-window'], { stdio: ['ignore', 'ignore', 'pipe', 'pipe', 'pipe'] });
  let errors = '';
  child.stderr.on('data', d => { errors = (errors + d).slice(-4000); });
  const waiting = new Map(), listeners = [];
  const gone = new Promise(done => child.once('exit', code => {
    for (const w of waiting.values()) w.failed(new Error('WebKit ended with ' + code + '\n' + errors));
    waiting.clear();
    done();
  }));
  let next = 1;
  const answer = m => {
    const w = waiting.get(m.id);
    waiting.delete(m.id);
    if (m.error) w?.failed(new Error(m.error.message)); else w?.done(m.result);
  };
  // a message ends with a zero byte
  let parts = [];
  child.stdio[4].on('data', data => {
    for (let from = 0; ;) {
      const end = data.indexOf(0, from);
      if (end < 0) { parts.push(data.subarray(from)); return; }
      const m = JSON.parse(Buffer.concat([...parts, data.subarray(from, end)]).toString());
      parts = [];
      from = end + 1;
      if (m.id) answer(m); else for (const l of listeners) l(m);
    }
  });
  const send = (method, params = {}, pageProxyId) => new Promise((done, failed) => {
    waiting.set(next, { done, failed });
    child.stdio[3].write(JSON.stringify({ id: next++, method, params, ...(pageProxyId ? { pageProxyId } : {}) }) + '\0');
  });
  async function close() {
    if (child.exitCode === null) { send('Playwright.close').catch(() => {}); const timer = setTimeout(() => child.kill(), 5000); await gone; clearTimeout(timer); }
  }
  await send('Playwright.enable');
  const { browserContextId } = await send('Playwright.createContext');

  async function openPage(url) {
    const lines = [];
    let target = null, tell;
    const started = new Promise(done => { tell = done; });
    // The page's own commands travel inside messages to its target, which changes when it goes elsewhere.
    const toTarget = (targetId, method, params = {}) => new Promise((done, failed) => {
      const id = next++;
      waiting.set(id, { done, failed });
      send('Target.sendMessageToTarget', { targetId, message: JSON.stringify({ id, method, params }) }, pageProxyId).catch(error => { waiting.delete(id); failed(error); });
    });
    const early = [];
    let pageProxyId = null;
    const hear = m => {
      if (m.pageProxyId !== pageProxyId) return;
      const p = m.params;
      if (m.method === 'Target.targetCreated' && p.targetInfo.type === 'page') {
        const { targetId, isProvisional, isPaused } = p.targetInfo;
        if (!isProvisional) target = targetId;
        for (const d of ['Page', 'Runtime', 'Console']) toTarget(targetId, d + '.enable').catch(() => {});
        if (isPaused) send('Target.resume', { targetId }, pageProxyId).catch(() => {});
        tell();
      }
      if (m.method === 'Target.didCommitProvisionalTarget') target = p.newTargetId;
      if (m.method === 'Target.dispatchMessageFromTarget') {
        const inner = JSON.parse(p.message);
        if (inner.id) answer(inner);
        else if (inner.method === 'Console.messageAdded') { const { level, text, url: from, line } = inner.params.message; lines.push(level + ': ' + text + (level === 'error' ? ' ' + (from ?? '') + ':' + line : '')); }
        else if (inner.method === 'Inspector.targetCrashed') lines.push('the page crashed');
      }
    };
    listeners.push(m => { if (pageProxyId === null) early.push(m); else hear(m); });
    pageProxyId = (await send('Playwright.createPage', { browserContextId })).pageProxyId;
    for (const m of early) hear(m);
    await started;
    const call = (method, params) => send(method, params, pageProxyId);
    await call('Emulation.setDeviceMetricsOverride', { width, height, fixedLayout: false, deviceScaleFactor: 1 });
    await call('Emulation.setActiveAndFocused', { active: true });
    const text = r => r.description ?? String(r.value);
    const page = {
      lines, call,
      goto: to => send('Playwright.navigate', { url: to, pageProxyId }),
      async eval(expression) {
        // the answer goes through JSON, so that promises and plain values take one way
        const from = target, r = await toTarget(from, 'Runtime.evaluate', { expression: '(async () => (' + expression + '))()', emulateUserGesture: false });
        if (r.wasThrown) throw new Error(text(r.result));
        const a = await toTarget(from, 'Runtime.awaitPromise', { promiseObjectId: r.result.objectId, returnByValue: true });
        if (a.wasThrown) throw new Error(text(a.result));
        return a.result.value;
      },
      async until(expression, seconds = 60) {
        for (const end = Date.now() + seconds * 1000; ;) {
          const value = await page.eval(expression).catch(error => { if (Date.now() > end) throw error; });
          if (value) return value;
          if (Date.now() > end) throw new Error('timed out waiting for ' + expression + '\n' + lines.slice(-20).join('\n'));
          await new Promise(done => setTimeout(done, 100));
        }
      },
      async screenshot(path) {
        const { dataURL } = await toTarget(target, 'Page.snapshotRect', { x: 0, y: 0, width, height, coordinateSystem: 'Viewport' });
        await writeFile(path, Buffer.from(dataURL.split(',')[1], 'base64'));
      },
      key: (type, code, key = code, more = {}) => call('Input.dispatchKeyEvent', { type: type === 'down' ? 'keyDown' : 'keyUp', code, key, ...more }),
      mouse: (type, x, y, more = {}) => call('Input.dispatchMouseEvent', { type: MOUSE[type], x, y, ...more }),
    };
    if (url) await page.goto(url);
    return page;
  }
  return { openPage, close, send };
}
