// A small static server for trying the page on this machine.
//
//   node web/serve.mjs [--port 8960] [--wasm out/quake.wasm] [--game name=folder]...
//
// Every --game folder is served as /data/<name>/, with a list of its files in /data/<name>/index.json. Given twice
// for one name, the later folder wins. /data/index.json lists the names. It listens on 127.0.0.1 only.
import { createServer } from 'node:http';
import { createReadStream } from 'node:fs';
import { readdir, stat } from 'node:fs/promises';
import { dirname, extname, join, resolve, sep } from 'node:path';
import { fileURLToPath } from 'node:url';

const here = dirname(fileURLToPath(import.meta.url));
const TYPES = {
  '.html': 'text/html; charset=utf-8', '.js': 'text/javascript', '.mjs': 'text/javascript', '.css': 'text/css',
  '.wasm': 'application/wasm', '.json': 'application/json', '.svg': 'image/svg+xml', '.png': 'image/png',
};

export async function serve({ port = 8960, wasm = join(here, '../out/quake.wasm'), games = {} } = {}) {
  // a path inside a folder, or null for one that climbs out of it
  const inside = (folder, path) => { const p = resolve(folder, './' + path); return p === folder || p.startsWith(folder + sep) ? p : null; };

  async function list(folder, under = '') {
    const out = [];
    for (const entry of await readdir(join(folder, under), { withFileTypes: true })) {
      if (entry.name.startsWith('.')) continue;
      const path = under ? under + '/' + entry.name : entry.name;
      if (entry.isDirectory()) out.push(...await list(folder, path));
      else if (entry.isFile()) {
        const { size, mtimeMs } = await stat(join(folder, path));
        out.push({ path, size, time: Math.round(mtimeMs) });
      }
    }
    return out;
  }

  async function answer(request, response) {
    const fail = (code, text) => { response.writeHead(code, { 'content-type': 'text/plain' }); response.end(text); };
    if (request.method !== 'GET' && request.method !== 'HEAD') return fail(405, 'GET only');
    let path;
    try { path = decodeURIComponent(new URL(request.url, 'http://localhost').pathname); } catch { return fail(400, 'bad address'); }
    if (path.includes('\0')) return fail(400, 'bad address');
    if (path === '/data/index.json') {
      response.writeHead(200, { 'content-type': 'application/json', 'cache-control': 'no-store' });
      return response.end(JSON.stringify(Object.keys(games)));
    }
    const data = /^\/data\/([^/]+)\/(.*)$/.exec(path);
    let file = null;
    if (data) {
      const folders = Object.hasOwn(games, data[1]) ? games[data[1]] : [];
      if (!folders.length) return fail(404, 'no such game folder');
      if (data[2] === 'index.json') {
        const files = new Map();
        for (const folder of folders) for (const f of await list(folder)) files.set(f.path, f);
        response.writeHead(200, { 'content-type': 'application/json', 'cache-control': 'no-store' });
        return response.end(JSON.stringify([...files.values()]));
      }
      for (const folder of folders) {
        const p = inside(folder, data[2]);
        if (p && (await stat(p).catch(() => null))?.isFile()) file = p;
      }
    } else if (path === '/quake.wasm') file = resolve(wasm);
    else file = inside(here, path === '/' ? 'index.html' : path);
    const info = file && await stat(file).catch(() => null);
    if (!info?.isFile()) return fail(404, 'not found');
    const headers = {
      'content-type': TYPES[extname(file)] ?? 'application/octet-stream', 'accept-ranges': 'bytes',
      'cache-control': 'no-cache', 'last-modified': info.mtime.toUTCString(),
    };
    if (Date.parse(request.headers['if-modified-since']) >= Math.floor(info.mtimeMs / 1000) * 1000) {
      response.writeHead(304, headers);
      return response.end();
    }
    let start = 0, end = info.size - 1, code = 200;
    const range = /^bytes=(\d*)-(\d*)$/.exec(request.headers.range ?? '');
    if (range && (range[1] || range[2])) {
      if (range[1]) { start = +range[1]; if (range[2]) end = Math.min(end, +range[2]); } else start = Math.max(0, info.size - +range[2]);
      if (start > end) { response.writeHead(416, { 'content-range': 'bytes */' + info.size }); return response.end(); }
      headers['content-range'] = 'bytes ' + start + '-' + end + '/' + info.size;
      code = 206;
    }
    headers['content-length'] = info.size ? end - start + 1 : 0;
    response.writeHead(code, headers);
    if (request.method === 'HEAD' || !info.size) return response.end();
    createReadStream(file, { start, end }).on('error', () => response.destroy()).pipe(response);
  }

  const server = createServer((request, response) => answer(request, response).catch(error => {
    if (!response.headersSent) response.writeHead(500);
    response.end(String(error.message));
  }));
  await new Promise((done, failed) => server.once('error', failed).listen(port, '127.0.0.1', done));
  return { port: server.address().port, close: () => { server.closeAllConnections(); return new Promise(done => server.close(done)); } };
}

if (process.argv[1] && resolve(process.argv[1]) === fileURLToPath(import.meta.url)) {
  const options = { games: {} }, args = process.argv.slice(2);
  while (args.length) {
    const name = args.shift(), value = args.shift();
    if (name === '--port') options.port = +value;
    else if (name === '--wasm') options.wasm = value;
    else if (name === '--game' && value?.includes('=')) {
      const at = value.indexOf('=');
      (options.games[value.slice(0, at)] ??= []).push(resolve(value.slice(at + 1)));
    } else { console.error('usage: node web/serve.mjs [--port 8960] [--wasm out/quake.wasm] [--game name=folder]...'); process.exit(2); }
  }
  const server = await serve(options);
  console.log('http://127.0.0.1:' + server.port + '/');
}
