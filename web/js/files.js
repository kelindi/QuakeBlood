// Brings a game folder's files from the static server into the engine. See web/serve.mjs for the addresses.

import { fetchKept } from './store.js';

// Every game folder the server has, in the order it was given them.
export async function listGames(base = 'data/') {
  const response = await fetch(base + 'index.json');
  if (!response.ok) throw new Error('No list of game folders at ' + base + 'index.json: ' + response.status);
  return response.json();
}

// Runs work(item) for every item, a few at a time.
export async function eachOf(items, atOnce, work) {
  const queue = items.values();
  await Promise.all(Array.from({ length: atOnce }, async () => { for (const item of queue) await work(item); }));
}

// Hands an archive to the engine piece by piece, so that it is never in memory twice.
export async function mountPak(engine, game, name, size, stream, onBytes) {
  const id = engine.call('qb_pak_begin', game, name, size);
  if (id < 0) throw new Error(name + ' cannot be mounted');
  try {
    const reader = stream.getReader();
    for (let got = 0; ;) {
      const { done, value } = await reader.read();
      if (done) { if (got !== size) throw new Error(name + ' ended after ' + got + ' of ' + size + ' bytes'); break; }
      got += value.length;
      if (!engine.call('qb_pak_piece', id, value)) throw new Error(name + ' is longer than ' + size + ' bytes');
      onBytes?.(value.length);
    }
  } catch (error) {
    if (!engine.dead) engine.call('qb_pak_cancel', id);
    throw error;
  }
  return !!engine.call('qb_pak_end', id);
}

// Fetches every file of a game folder. onProgress(bytes so far, bytes in all).
export async function loadGame(engine, game, onProgress, base = 'data/') {
  const folder = base + encodeURIComponent(game) + '/';
  const response = await fetch(folder + 'index.json');
  if (!response.ok) throw new Error('No game folder "' + game + '" on the server: ' + response.status);
  const files = await response.json(), total = files.reduce((n, f) => n + f.size, 0);
  let got = 0;
  const count = n => onProgress?.(got += n, total);
  await eachOf(files, 6, async ({ path, size, time }) => {
    const url = folder + path.split('/').map(encodeURIComponent).join('/'), isPak = /^[^/]+\.pk3$/i.test(path);
    const answer = isPak ? await fetchKept(url, size + '-' + time) : await fetch(url);
    if (!answer.ok) throw new Error(path + ': ' + answer.status);
    if (isPak) await mountPak(engine, game, path, size, answer.body, count);
    else {
      engine.call('qb_file', game + '/' + path, new Uint8Array(await answer.arrayBuffer()));
      count(size);
    }
  });
}

// Mounts files the player chose or dropped. A file from a chosen folder says so in webkitRelativePath; others go
// into "game". Gives the folder of the first archive, or null when there was none.
export async function addFiles(engine, game, files, onProgress) {
  const total = files.reduce((n, f) => n + f.size, 0);
  let got = 0, first = null;
  for (const file of files) {
    const parts = (file.webkitRelativePath || file.name).split('/').filter(p => p && p !== '.');
    const count = n => onProgress?.(got += n, total);
    if (/\.pk3$/i.test(file.name)) {
      const folder = parts.length > 1 ? parts.at(-2) : game;
      if (await mountPak(engine, folder, file.name, file.size, file.stream(), count)) first ??= folder;
      continue;
    }
    const path = parts.length > 1 ? parts.join('/') : game + '/' + (/\.dm_\d+$/i.test(file.name) ? 'demos/' : '') + file.name;
    engine.call('qb_file', path, new Uint8Array(await file.arrayBuffer()));
    count(file.size);
  }
  return first;
}
