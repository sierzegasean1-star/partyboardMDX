import { DurableObject } from 'cloudflare:workers';
import { Lobby } from './lobby.js';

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
    const address = new URL(request.url).host;
    return new Response(`This is an MP4DX online server.\n\nIn the game, press F1, open Settings and go to Multiplayer.\nEnter this as the server address:\n\n${address}\n`, {
      headers: { 'content-type': 'text/plain; charset=utf-8' },
    });
  },
};
