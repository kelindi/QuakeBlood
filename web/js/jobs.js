// The jobs the engine leaves to the page (ASK_* in web/page.blood): fetching and keeping files.
import { ASK, latinOf } from './engine.js';
import { sizeText } from './added.js';

// host: { engine(), game, store, added, network, loadFolder(name) -> true if it brought files, say(text) }
export function createJobs(host) {
  const call = (...args) => { if (!host.engine().dead) return host.engine().call(...args); };
  const none = new Uint8Array(0);

  async function fetchFile(name, url) {
    try {
      const answer = await fetch(url);
      if (!answer.ok) throw new Error('the server says ' + answer.status);
      const total = +answer.headers.get('content-length') || 0, pieces = [], reader = answer.body.getReader();
      let got = 0;
      for (let r; !(r = await reader.read()).done;) { pieces.push(r.value); call('qb_fetch_progress', got += r.value.length, Math.max(total, got)); }
      const all = new Uint8Array(got);
      let at = 0;
      for (const p of pieces) { all.set(p, at); at += p.length; }
      call('qb_fetched', name, true, all);
    } catch (error) {
      host.say(url + ': ' + error.message + '\n');
      call('qb_fetched', name, false, none);
    }
  }

  const jobs = {
    async [ASK.RESOLVE](number, name) { call('qb_resolved', name, host.network.addressOf(name)); },
    [ASK.FETCH]: (number, name, data) => fetchFile(name, latinOf(data)),
    async [ASK.GAME](number, name) {
      const news = await host.loadFolder(name);
      if (news || number) call('qb_folder_ready', number);
    },
    [ASK.SAVE]: (number, path, data) => host.store.save(path, data),
    [ASK.REMOVE]: (number, path) => host.store.remove(path),
    async [ASK.LIST_ADDED]() {
      const files = await host.added.list(host.game);
      host.say(files.map(({ path, file }) => path + ' (' + sizeText(file.size) + ')\n').join('') + files.length + ' added file(s)\n');
    },
    async [ASK.REMOVE_ADDED](number, name) {
      host.say(await host.added.remove(host.game, name) ? name + ' is removed. The game stops using it when the page is loaded again.\n' : 'There is no added file ' + name + '\n');
    },
    [ASK.GIVE](number, name, data) {
      const link = document.createElement('a');
      link.href = URL.createObjectURL(new Blob([data]));
      link.download = name.split('/').pop();
      link.click();
      setTimeout(() => URL.revokeObjectURL(link.href), 60000);
    },
  };
  // Runs one; "data" must be a copy. The engine is busy until the next task, so nothing starts before that.
  return (what, number, name, data) => { setTimeout(async () => { try { await jobs[what](number, name, data); } catch (error) { host.say(name + ': ' + error.message + '\n'); } }); };
}
