import { DurableObject } from 'cloudflare:workers';
import { Lobby } from './lobby.js';
import { HEADERS, PAGE } from './page.js';

// One object holds every room, so everyone sees the same list.
export class LobbyObject extends DurableObject {
  constructor(ctx, env) {
    super(ctx, env);
    this.lobby = new Lobby();
  }

  async fetch() {
    const { 0: outside, 1: inside } = new WebSocketPair();
    inside.binaryType = 'arraybuffer';
    inside.accept();
    const client = this.lobby.connect(inside);
    inside.addEventListener('message', (event) => this.lobby.receive(client, event.data));
    inside.addEventListener('close', () => {
      this.lobby.disconnect(client);
      try {
        inside.close(1000);
      } catch {
        // closed already
      }
    });
    inside.addEventListener('error', () => this.lobby.disconnect(client));
    return new Response(null, { status: 101, webSocket: outside });
  }
}

export default {
  async fetch(request, env) {
    if (request.headers.get('Upgrade') === 'websocket') {
      return env.LOBBY.get(env.LOBBY.idFromName('lobby')).fetch(request);
    }
    return new Response(PAGE, { headers: HEADERS });
  },
};
