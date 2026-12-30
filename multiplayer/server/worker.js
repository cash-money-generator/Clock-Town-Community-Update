// The server for the short codes of the Multiplayer mod. Runs on Cloudflare's free plan.
//
// It introduces players to each other, so that they can play directly. Only what can't get through directly is passed on
// here. Nothing is stored: a room is gone as soon as everyone has left it.
//
// GET /room/<code>?host=<key>   -> WebSocket for the host. The first one to come keeps the room with this key.
// GET /room/<code>              -> WebSocket for who joins
//
// A message holds one or more parts: who it is for (when sent) or from (when received) as 1 byte, the size as 2 bytes, and
// that many bytes. The host is number 0. 255 is the server itself, which says: 0 = you are number n, 1 = n is here, 2 = n has left, 3 = no host yet.
import { DurableObject } from "cloudflare:workers";

const MOST = 8; // The host decides who can play; this is only about who can talk to him.
const BIGGEST = 32768; // bytes in one message
const PER_SECOND = 600000; // bytes from one player, several times what the game needs

export class Room extends DurableObject {
  constructor(ctx, env) {
    super(ctx, env);
    this.rates = new Map();
  }

  find(number) {
    return this.ctx.getWebSockets(String(number))[0];
  }

  tell(socket, what, number) {
    try {
      socket?.send(new Uint8Array([255, 0, 2, what, number]));
    } catch {}
  }

  async fetch(request) {
    const key = new URL(request.url).searchParams.get("host");
    const [client, server] = Object.values(new WebSocketPair());
    let number = 0;

    if (key !== null) {
      const old = this.find(0);
      if (old && old.deserializeAttachment().key !== key) {
        return new Response("taken", { status: 409 });
      }
      if (old) {
        old.serializeAttachment({ number: -1 }); // The same host again, whose connection was lost
        old.close(4000, "replaced");
      }
    } else {
      number = 1;
      while (number < MOST && this.find(number)) number++;
      if (number === MOST) return new Response("full", { status: 503 });
    }
    this.ctx.acceptWebSocket(server, [String(number)]);
    server.serializeAttachment({ number, key });
    this.tell(server, 0, number);
    if (number === 0) {
      for (let i = 1; i < MOST; i++) {
        if (this.find(i)) {
          this.tell(server, 1, i);
          this.tell(this.find(i), 1, 0);
        }
      }
    } else if (this.find(0)) {
      this.tell(this.find(0), 1, number);
      this.tell(server, 1, 0);
    } else {
      this.tell(server, 3, 0);
    }
    return new Response(null, { status: 101, webSocket: client });
  }

  webSocketMessage(socket, message) {
    const from = socket.deserializeAttachment()?.number ?? -1;
    if (from < 0 || typeof message === "string" || message.byteLength < 3 || message.byteLength > BIGGEST) return;

    const second = Math.floor(Date.now() / 1000);
    const rate = this.rates.get(from);
    if (rate?.second !== second) {
      this.rates.set(from, { second, size: message.byteLength });
    } else if ((rate.size += message.byteLength) > PER_SECOND) {
      return;
    }
    const bytes = new Uint8Array(message);
    const parts = new Map(); // For whom, and where they are
    for (let at = 0; at + 3 <= bytes.length; ) {
      const to = bytes[at];
      const end = at + 3 + ((bytes[at + 1] << 8) | bytes[at + 2]);
      if (end > bytes.length) return;
      if (from === 0 || to === 0) { // Who joined only talks to the host.
        bytes[at] = from;
        if (!parts.has(to)) parts.set(to, []);
        parts.get(to).push(bytes.subarray(at, end));
      }
      at = end;
    }
    for (const [to, list] of parts) {
      const whole = new Uint8Array(list.reduce((sum, part) => sum + part.length, 0));
      let at = 0;
      for (const part of list) {
        whole.set(part, at);
        at += part.length;
      }
      try {
        this.find(to)?.send(whole);
      } catch {}
    }
  }

  gone(socket) {
    const number = socket.deserializeAttachment()?.number ?? -1;
    if (number < 0) return;
    socket.serializeAttachment({ number: -1 });
    this.rates.delete(number);
    for (const other of this.ctx.getWebSockets()) {
      const id = other.deserializeAttachment()?.number ?? -1;
      if (id >= 0 && (number === 0 || id === 0)) this.tell(other, 2, number);
    }
  }

  webSocketClose(socket) {
    this.gone(socket);
  }

  webSocketError(socket) {
    this.gone(socket);
  }
}

export default {
  async fetch(request, env) {
    const { pathname } = new URL(request.url);
    const code = /^\/room\/([0-9A-HJKMNP-TV-Z]{8})$/.exec(pathname)?.[1];
    if (!code) return new Response("Multiplayer server", { status: pathname === "/" ? 200 : 404 });
    if (request.headers.get("Upgrade") !== "websocket") return new Response("WebSocket only", { status: 426 });
    return env.ROOMS.get(env.ROOMS.idFromName(code)).fetch(request);
  },
};
