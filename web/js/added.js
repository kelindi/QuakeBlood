// The files a player added to the page by picking or dropping them, kept in the browser until the player removes them.
// Each belongs to one base game and has a path from above the game folders, such as "baseq3/mymap.pk3".
import { done, transact } from './store.js';

// Without IndexedDB, as in some private windows, nothing is kept.
export async function openAdded(onProblem) {
  let db = null;
  try {
    const opening = indexedDB.open('quake-blood-added', 1);
    opening.onupgradeneeded = () => opening.result.createObjectStore('files');
    db = await done(opening);
  } catch (error) { onProblem?.('Added files cannot be kept in this browser: ' + (error?.message ?? error)); }
  const read = async range => {
    if (!db) return [];
    const files = db.transaction('files').objectStore('files');
    const [keys, values] = await Promise.all([done(files.getAllKeys(range)), done(files.getAll(range))]);
    return keys.map(([game, path], i) => ({ game, path, file: values[i].file ?? new Blob([values[i].bytes]), time: values[i].time }));
  };
  const rangeOf = game => IDBKeyRange.bound([game], [game, []]);
  return {
    // [{ path, file }], by path
    list: game => read(rangeOf(game)),
    // The base game an archive was added to last, or null.
    async lastGame() {
      const archives = (await read()).filter(f => /\.pk3$/i.test(f.path)).sort((a, b) => b.time - a.time);
      return archives[0]?.game ?? null;
    },
    // True if the file will be there on the next visit.
    async keep(game, path, file) {
      if (!db) return false;
      const put = value => transact(db, files => files.put({ ...value, time: Date.now() }, [game, path]));
      try {
        // private windows of WebKit take bytes, but no files
        try { await put({ file }); } catch { await put({ bytes: await file.arrayBuffer() }); }
        return true;
      } catch (error) {
        onProblem?.(path + ' could not be kept for the next visit: ' + (error?.message ?? error));
        return false;
      }
    },
    // True if there was such a file.
    async remove(game, path) {
      const found = (await read(rangeOf(game))).find(f => f.path.toLowerCase() === path.toLowerCase());
      if (found) await transact(db, files => files.delete([game, found.path]));
      return !!found;
    },
  };
}

export const sizeText = bytes => bytes < 1e6 ? Math.ceil(bytes / 1000) + ' kB' : Math.round(bytes / 1e6) + ' MB';

// Fills an element with the added files, each with a button that removes it. Hides it when there are none.
export async function showAdded(element, added, game) {
  const files = await added.list(game);
  element.hidden = !files.length;
  element.replaceChildren('Files you added:', ...files.map(({ path, file }) => {
    const row = document.createElement('div'), button = document.createElement('button');
    button.textContent = 'Remove';
    button.addEventListener('click', async () => {
      button.disabled = true;
      await added.remove(game, path);
      await showAdded(element, added, game);
    });
    row.append(path + ' (' + sizeText(file.size) + ') ', button);
    return row;
  }));
}
