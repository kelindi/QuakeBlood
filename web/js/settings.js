// What the page was asked for: ?game=baseq3&args=+set r_hdr 0 +map q3dm1
//
// "game" is the base game folder; without it the server's first folder is used. "args" is a command line as the
// native engine takes it.
export function settings(search = location.search) {
  const query = new URLSearchParams(search);
  return { game: query.get('game') ?? '', args: query.get('args') ?? '', get: name => query.get(name) };
}

// Com_ParseCommandLine: the commands between plus signs, each split into words. Quotes keep words together.
export function commandLines(args) {
  const lines = [''];
  let quoted = false;
  for (const c of args) {
    if (c === '"') quoted = !quoted;
    if ((c === '+' && !quoted && /(^|\s)$/.test(lines.at(-1))) || c === '\n' || c === '\r') lines.push('');
    else lines[lines.length - 1] += c;
  }
  return lines.map(l => l.trim()).filter(Boolean).map(l => [...l.matchAll(/"([^"]*)"?|(\S+)/g)].map(m => m[1] ?? m[2]));
}
