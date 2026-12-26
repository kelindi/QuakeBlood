// Datagrams to remote servers over WebSocket. A page cannot open UDP sockets, so a server listens for these
// beside its UDP port (net_wsPort of the native server).
//
// The framing:
//   - ws://host:port/ with any path, or a wss:// address for a server behind a TLS proxy, which is all that a
//     page served over https may open. The subprotocol is "quake3".
//   - One binary message is exactly one Quake 3 datagram, both ways, with nothing added: the bytes UDP would
//     carry, starting with ff ff ff ff for connectionless packets.
//   - A message over 16384 bytes closes the connection with 1009, a text message with 1003. Empty ones are ignored.
//   - Delivery is reliable and in order. A side whose peer reads too slowly drops datagrams instead of queueing.
//   - A new connection is a new address: after a reconnect the client starts again with getchallenge.

export const MAX_DATAGRAM = 16384;
// More than this waiting to go out means that the line cannot keep up; late game packets are worth nothing.
const MAX_WAITING = 65536;

// What the player typed: host, host:port, or a whole ws:// or wss:// address.
export function serverUrl(address, defaultPort = 27960) {
  if (/^wss?:\/\//i.test(address)) return new URL(address).href;
  const url = new URL('ws://' + address + '/');
  if (!/:\d+$/.test(address)) url.port = defaultPort;
  return url.href;
}

// The servers of a running game. The engine thinks in addresses of four numbers, so a host name gets a made-up one.
export function createNetwork({ onPacket, onProblem, secure = globalThis.location?.protocol === 'https:', Socket }) {
  const hosts = new Map(), sockets = new Map();
  let toldAboutLan = false;
  // send() is called by the engine, which takes no calls until it has returned
  const report = text => setTimeout(() => onProblem?.(text));
  const urlOf = to => {
    const colon = to.lastIndexOf(':'), ip = to.slice(0, colon), port = to.slice(colon + 1), host = hosts.get(ip) ?? ip;
    return /^wss?:/i.test(host) ? host : (secure ? 'wss://' : 'ws://') + host + ':' + port + '/';
  };
  return {
    // The address that stands for a host name, or for a whole ws:// or wss:// address.
    addressOf(name) {
      for (const [ip, host] of hosts) if (host === name) return ip;
      const n = hosts.size + 1, ip = '10.200.' + (n >> 8) + '.' + (n & 255);
      hosts.set(ip, name);
      return ip;
    },
    send(to, bytes) {
      // broadcasts have no address, and WebSocket has no broadcasts
      if (!to) {
        if (!toldAboutLan) report('A web page cannot look for servers on the local network. Connect to one by its address.');
        toldAboutLan = true;
        return;
      }
      let s = sockets.get(to);
      if (s?.closedAt) {
        // the engine repeats itself every few seconds; so do we
        if (performance.now() - s.closedAt < 2000) return;
        s = null;
      }
      if (!s) {
        const url = urlOf(to);
        s = { opened: false };
        sockets.set(to, s);
        try {
          s.socket = new ServerSocket(url, {
            onPacket: packet => onPacket(to, packet),
            onOpen: () => { s.opened = true; },
            onClose: reason => { s.closedAt = performance.now(); onProblem?.(url + ': ' + (s.opened ? reason : 'no WebSocket server answers there')); },
          }, Socket);
        } catch (error) {
          // a port browsers refuse, or ws:// from a page served over https
          s.closedAt = performance.now();
          report(url + ': ' + error.message);
          return;
        }
      }
      s.socket.send(bytes);
    },
    close() { for (const s of sockets.values()) s.socket?.close(); sockets.clear(); },
  };
}

// hooks: onPacket(bytes), onOpen(), onClose(reason). onClose comes once, and not after close().
export class ServerSocket {
  constructor(url, hooks, Socket = WebSocket) {
    this.url = url;
    this.dropped = 0;
    this.early = []; // sent before the connection stood
    this.done = false;
    const socket = this.socket = new Socket(url, 'quake3');
    socket.binaryType = 'arraybuffer';
    socket.onopen = () => {
      if (this.done) return;
      for (const packet of this.early.splice(0)) socket.send(packet);
      hooks.onOpen?.();
    };
    socket.onmessage = ({ data }) => {
      if (this.done) return;
      if (typeof data === 'string') return this.end(1003, 'the server sent text', hooks);
      if (data.byteLength > MAX_DATAGRAM) return this.end(1009, 'the server sent too long a message', hooks);
      if (data.byteLength) hooks.onPacket(new Uint8Array(data));
    };
    // an error is always followed by a close, which says more
    socket.onclose = event => this.end(0, event.reason || 'connection closed (' + event.code + ')', hooks);
  }

  // Sends a copy, so a view of WebAssembly memory is fine. False if the packet was dropped.
  send(bytes) {
    if (this.done || !bytes.length || bytes.length > MAX_DATAGRAM) return false;
    if (this.socket.readyState === 0 && this.early.length < 8) { this.early.push(bytes.slice()); return true; }
    if (this.socket.readyState !== 1 || this.socket.bufferedAmount > MAX_WAITING) { this.dropped++; return false; }
    this.socket.send(bytes.slice());
    return true;
  }

  // Browsers let a page close only with 1000 or 3000 to 4999, so the framing's codes go in 4000's.
  end(code, reason, hooks) {
    if (this.done) return;
    this.done = true;
    if (code) this.socket.close(3000 + code, reason);
    hooks.onClose?.(reason);
  }

  close() {
    this.done = true;
    this.socket.close(1000);
  }
}
