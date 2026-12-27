// What the page keeps between visits: the files a game writes (settings, demos, screenshots) in IndexedDB, and
// the archives it fetched in the browser's cache.

export const done = request => new Promise((ok, failed) => { request.onsuccess = () => ok(request.result); request.onerror = () => failed(request.error); });

// Runs work(objectStore) on the database's "files" and waits until the change is on the disk.
export async function transact(db, work) {
  const t = db.transaction('files', 'readwrite');
  work(t.objectStore('files'));
  await new Promise((ok, failed) => { t.oncomplete = ok; t.onabort = t.onerror = () => failed(t.error ?? new Error('the browser refused')); });
}

// Files that belong to one base game. Without IndexedDB, as in some private windows, nothing is kept.
export async function openStore(game, onProblem) {
  let db = null;
  try {
    const opening = indexedDB.open('quake-blood', 1);
    opening.onupgradeneeded = () => opening.result.createObjectStore('files');
    db = await done(opening);
  } catch (error) { onProblem?.('Settings cannot be kept in this browser: ' + (error?.message ?? error)); }
  const range = IDBKeyRange.bound([game], [game, []]);
  const write = async work => {
    if (!db) return;
    try { await transact(db, work); } catch (error) { onProblem?.('A file could not be kept: ' + (error?.message ?? error)); }
  };
  return {
    // [path, bytes] of every file
    async all() {
      if (!db) return [];
      const files = db.transaction('files').objectStore('files');
      const [keys, values] = await Promise.all([done(files.getAllKeys(range)), done(files.getAll(range))]);
      return keys.map((k, i) => [k[1], values[i]]);
    },
    save: (path, bytes) => write(files => files.put(bytes, [game, path])),
    remove: path => write(files => files.delete([game, path])),
    clear: () => write(files => files.delete(range)),
  };
}

// fetch() for a big file that seldom changes. "version" changes when the file does; older versions are dropped.
export async function fetchKept(url, version) {
  const key = new URL(url, location.href);
  key.searchParams.set('version', version);
  let cache = null;
  try { cache = await globalThis.caches?.open('quake-blood-archives'); } catch { /* not allowed here: fetch each time */ }
  const kept = await cache?.match(key.href);
  if (kept) return kept;
  const answer = await fetch(url);
  if (!cache || !answer.ok) return answer;
  for (const old of await cache.keys()) if (new URL(old.url).pathname === key.pathname) await cache.delete(old);
  // a full disk only means that it is fetched again next time
  cache.put(key.href, answer.clone()).catch(error => console.warn(url + ' was not kept: ' + error.message));
  return answer;
}
