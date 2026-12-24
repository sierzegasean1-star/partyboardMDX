// The room list and matchmaking for MP4DX online play. Nothing in here depends on where it runs: worker.js runs it on
// Cloudflare, node.js on any computer. The game itself never runs here. Players connect to each other directly, and only
// when that fails does this pass their messages along.

export const PROTOCOL = 1;

const MAX_ROOMS = 200;
const MAX_CONNECTIONS = 1000;
const MAX_PLAYERS = 4;
const MAX_TEXT = 16 * 1024;
const MAX_BINARY = 64 * 1024;
const MAX_WRONG_PASSWORDS = 8;
const MESSAGES_PER_SECOND = 600;
const EMPTY_SESSION_MS = 90 * 1000; // a started room waits this long for its players to come back

const clean = (value, max) =>
  String(value ?? '')
    .replace(/[\u0000-\u001f\u007f\u200b-\u200f\u2028-\u202e\u2060-\u206f\ufeff]/g, '')
    .trim()
    .slice(0, max);

const randomHex = (bytes) => [...crypto.getRandomValues(new Uint8Array(bytes))].map((b) => b.toString(16).padStart(2, '0')).join('');

async function hashPassword(salt, password) {
  const data = new TextEncoder().encode(`${salt}:${password}`);
  return [...new Uint8Array(await crypto.subtle.digest('SHA-256', data))].map((b) => b.toString(16).padStart(2, '0')).join('');
}

export class Lobby {
  constructor(now = () => Date.now()) {
    this.now = now;
    this.rooms = new Map();
    this.clients = new Set();
  }

  // socket: { send(data), close(code, reason) }
  connect(socket) {
    const client = { socket, name: '', build: '', disc: '', hello: false, room: null, member: null, wrong: 0, second: 0, count: 0, busy: Promise.resolve() };
    if (this.clients.size >= MAX_CONNECTIONS) {
      socket.close(1013, 'The server is full.');
      return client;
    }
    this.clients.add(client);
    return client;
  }

  disconnect(client) {
    this.clients.delete(client);
    this.leave(client);
  }

  // Messages of one player are handled one after the other, checking a password takes a moment.
  receive(client, data) {
    client.busy = client.busy.then(() => this.handle(client, data)).catch(() => client.socket.close(1011, 'Something went wrong.'));
    return client.busy;
  }

  async handle(client, data) {
    if (!this.clients.has(client)) return;
    const second = Math.floor(this.now() / 1000);
    if (client.second !== second) {
      client.second = second;
      client.count = 0;
    }
    if (++client.count > MESSAGES_PER_SECOND) return client.socket.close(1008, 'Too many messages.');

    if (typeof data !== 'string') return this.relay(client, new Uint8Array(data));
    if (data.length > MAX_TEXT) return client.socket.close(1009, 'Message too long.');
    let message;
    try {
      message = JSON.parse(data);
    } catch {
      return client.socket.close(1007, 'Bad message.');
    }
    if (message === null || typeof message !== 'object') return client.socket.close(1007, 'Bad message.');
    if (message.t === 'hello') return this.hello(client, message);
    if (!client.hello) return client.socket.close(1002, 'Say hello first.');
    switch (message.t) {
      case 'ping': return this.send(client, { t: 'pong', n: Number(message.n) || 0 });
      case 'list': return this.list(client);
      case 'create': return this.create(client, message);
      case 'join': return this.join(client, message);
      case 'resume': return this.resume(client, message);
      case 'leave': return this.leave(client);
      case 'kick': return this.kick(client, message);
      case 'info': return this.info(client, message);
      case 'start': return this.start(client, message);
      case 'sig': return this.signal(client, message);
    }
  }

  send(client, message) {
    try {
      client.socket.send(typeof message === 'object' && !(message instanceof Uint8Array) ? JSON.stringify(message) : message);
    } catch {
      // the close event follows
    }
  }

  error(client, code, text) {
    this.send(client, { t: 'error', code, text });
  }

  hello(client, message) {
    if (message.v !== PROTOCOL) {
      this.error(client, 'protocol', 'This version of the game is too old or too new for the server. Update the game and try again.');
      return;
    }
    client.name = clean(message.name, 16) || 'Player';
    client.build = clean(message.build, 64);
    client.disc = clean(message.disc, 64);
    client.hello = true;
    this.send(client, { t: 'hello', v: PROTOCOL });
  }

  compatible(client, room) {
    return room.build === client.build && room.disc === client.disc;
  }

  sweep() {
    for (const room of this.rooms.values()) {
      if (room.started && room.emptySince && this.now() - room.emptySince > EMPTY_SESSION_MS) this.rooms.delete(room.id);
    }
  }

  list(client) {
    this.sweep();
    const rooms = [...this.rooms.values()]
      .sort((a, b) => Number(a.started) - Number(b.started) || b.created - a.created)
      .map((room) => ({
        id: room.id,
        name: room.name,
        host: room.members[0]?.name ?? '',
        players: room.members.length,
        max: room.max,
        locked: room.password !== null,
        playing: room.started,
        same: this.compatible(client, room),
      }));
    this.send(client, { t: 'rooms', rooms });
  }

  async create(client, message) {
    this.sweep();
    if (client.room) this.leave(client);
    const name = clean(message.name, 32);
    if (!name) return this.error(client, 'name', 'Give your room a name first.');
    if (this.rooms.size >= MAX_ROOMS) return this.error(client, 'full', 'There are too many rooms right now. Try again later.');
    const password = String(message.password ?? '').slice(0, 64);
    const salt = randomHex(8);
    const room = {
      id: randomHex(6),
      name,
      salt,
      password: password ? await hashPassword(salt, password) : null,
      max: Math.min(MAX_PLAYERS, Math.max(2, Math.floor(Number(message.max)) || MAX_PLAYERS)),
      build: client.build,
      disc: client.disc,
      members: [],
      info: null,
      started: false,
      created: this.now(),
      emptySince: 0,
    };
    if (!this.clients.has(client)) return;
    this.rooms.set(room.id, room);
    this.enter(client, room);
  }

  async join(client, message) {
    this.sweep();
    if (client.room) this.leave(client);
    const room = this.rooms.get(String(message.id ?? ''));
    if (!room) return this.error(client, 'gone', 'That room is not there anymore.');
    if (room.started) return this.error(client, 'playing', 'That room is already playing.');
    if (room.build !== client.build) return this.error(client, 'build', 'That room uses a different version of the game. Everyone needs the same one.');
    if (room.disc !== client.disc) return this.error(client, 'disc', 'That room uses a different disc image. Everyone needs the same one.');
    if (room.password !== null) {
      if ((await hashPassword(room.salt, String(message.password ?? '').slice(0, 64))) !== room.password) {
        if (++client.wrong >= MAX_WRONG_PASSWORDS) return client.socket.close(1008, 'Too many wrong passwords.');
        return this.error(client, 'password', 'Wrong password.');
      }
      // things can change while the password is checked
      if (!this.clients.has(client) || this.rooms.get(room.id) !== room || room.started) return this.error(client, 'gone', 'That room is not there anymore.');
    }
    if (room.members.length >= room.max) return this.error(client, 'full', 'That room is full.');
    this.enter(client, room);
  }

  enter(client, room) {
    const member = { name: client.name, token: randomHex(16), client };
    room.members.push(member);
    client.room = room;
    client.member = member;
    this.update(room);
  }

  // The game restarts into the session, and its player comes back with the token from "start".
  resume(client, message) {
    if (client.room) return;
    const room = this.rooms.get(String(message.id ?? ''));
    const member = room?.started ? room.members.find((m) => m.token === message.token) : null;
    if (!member) return this.error(client, 'gone', 'That room is not there anymore.');
    if (member.client) {
      member.client.room = member.client.member = null;
      member.client.socket.close(1000, 'Connected again from somewhere else.');
    }
    member.client = client;
    client.room = room;
    client.member = member;
    client.name = member.name;
    room.emptySince = 0;
    this.update(room);
  }

  leave(client) {
    const { room, member } = client;
    client.room = client.member = null;
    if (!room) return;
    member.client = null;
    if (room.started) {
      if (room.members.every((m) => !m.client)) room.emptySince = this.now();
      this.update(room);
      return;
    }
    if (room.members[0] === member) {
      this.rooms.delete(room.id);
      for (const other of room.members) {
        if (!other.client) continue;
        other.client.room = other.client.member = null;
        this.send(other.client, { t: 'closed', text: 'The host closed the room.' });
      }
      return;
    }
    room.members = room.members.filter((m) => m !== member);
    this.update(room);
  }

  kick(client, message) {
    const { room, member } = client;
    if (!room || room.started || room.members[0] !== member) return;
    const other = room.members[Number(message.slot)];
    if (!other || other === member || !other.client) return;
    const target = other.client;
    this.leave(target);
    this.send(target, { t: 'closed', text: 'The host removed you from the room.' });
  }

  // What the host wants everyone to see, like the mods that are on.
  info(client, message) {
    const { room, member } = client;
    if (!room || room.members[0] !== member) return;
    room.info = message.info && typeof message.info === 'object' ? message.info : null;
    this.update(room);
  }

  start(client) {
    const { room, member } = client;
    if (!room || room.started || room.members[0] !== member) return;
    if (room.members.length < 2) return this.error(client, 'alone', 'Wait for someone to join first.');
    room.started = true;
    room.emptySince = this.now();
    // Everyone comes back over a new connection. Until then nobody is here, so nothing goes to the old ones.
    room.members.forEach((m, slot) => {
      this.send(m.client, { t: 'start', id: room.id, token: m.token, slot, count: room.members.length });
      m.client.room = m.client.member = null;
      m.client = null;
    });
  }

  update(room) {
    const members = room.members.map((m) => ({ name: m.name, online: m.client !== null }));
    room.members.forEach((m, slot) => {
      if (m.client) {
        this.send(m.client, { t: 'room', id: room.id, name: room.name, locked: room.password !== null, max: room.max, started: room.started, info: room.info, you: slot, members });
      }
    });
  }

  // Lets two players find out how to reach each other.
  signal(client, message) {
    const { room, member } = client;
    const target = room?.members[Number(message.to)];
    if (!target || target === member || !target.client) return;
    this.send(target.client, { t: 'sig', from: room.members.indexOf(member), d: message.d ?? null });
  }

  // First byte: who it is for, 255 is everyone else. The receiver gets who it is from in its place.
  relay(client, data) {
    const { room, member } = client;
    if (data.length > MAX_BINARY) return client.socket.close(1009, 'Message too long.');
    if (!room?.started || data.length < 2) return;
    const to = data[0];
    const out = data.slice();
    out[0] = room.members.indexOf(member);
    room.members.forEach((m, slot) => {
      if (m !== member && m.client && (to === 255 || to === slot)) this.send(m.client, out);
    });
  }
}
