// Runs against a real server. URL chooses which one, otherwise it starts node.js on a free port.
import assert from 'node:assert/strict';
import { spawn } from 'node:child_process';
import { after, before, test } from 'node:test';
import { WebSocket } from 'ws';

let url = process.env.URL;
let server;

before(async () => {
  if (url) return;
  const port = 20000 + Math.floor(Math.random() * 20000);
  server = spawn(process.execPath, ['src/node.js'], { env: { ...process.env, PORT: String(port) } });
  await new Promise((resolve) => server.stdout.once('data', resolve));
  url = `ws://127.0.0.1:${port}`;
});
const sockets = [];
after(() => {
  sockets.forEach((socket) => socket.terminate());
  server?.kill();
});

class Player {
  constructor(name, build = 'b1', disc = 'd1') {
    this.queue = [];
    this.waiting = [];
    this.socket = new WebSocket(url);
    sockets.push(this.socket);
    this.socket.binaryType = 'nodebuffer';
    this.closed = new Promise((resolve) => this.socket.on('close', (code) => resolve(code)));
    this.socket.on('message', (data, binary) => {
      this.queue.push(binary ? { t: 'binary', data } : JSON.parse(data));
      this.waiting.shift()?.();
    });
    this.ready = new Promise((resolve) => this.socket.on('open', resolve)).then(() => {
      this.send({ t: 'hello', v: 1, name, build, disc });
      return this.next('hello');
    });
  }
  send(message) {
    this.socket.send(message instanceof Uint8Array ? message : JSON.stringify(message));
  }
  async next(type) {
    const deadline = Date.now() + 5000;
    for (;;) {
      const at = this.queue.findIndex((m) => m.t === type);
      if (at >= 0) return this.queue.splice(at, 1)[0];
      assert(Date.now() < deadline, `no "${type}" message, got ${JSON.stringify(this.queue)}`);
      await Promise.race([new Promise((resolve) => this.waiting.push(resolve)), new Promise((resolve) => setTimeout(resolve, 100))]);
    }
  }
}
const join = async (...args) => {
  const player = new Player(...args);
  await player.ready;
  return player;
};

test('rooms: create, find, password, join, start, resume, relay', async () => {
  const host = await join('Sean');
  host.send({ t: 'create', name: ' Friday\u0000 Party ', password: 'stars', max: 3 });
  let room = await host.next('room');
  assert.equal(room.name, 'Friday Party');
  assert.equal(room.you, 0);
  assert.equal(room.locked, true);

  const luigi = await join('Luigi');
  luigi.send({ t: 'list' });
  const entry = (await luigi.next('rooms')).rooms.find((r) => r.id === room.id);
  assert.deepEqual({ ...entry, id: 0 }, { id: 0, name: 'Friday Party', host: 'Sean', players: 1, max: 3, locked: true, playing: false, same: true });
  assert(!JSON.stringify(entry).includes('stars'));

  luigi.send({ t: 'join', id: room.id, password: 'wrong' });
  assert.equal((await luigi.next('error')).code, 'password');
  luigi.send({ t: 'join', id: room.id });
  assert.equal((await luigi.next('error')).code, 'password');
  luigi.send({ t: 'join', id: room.id, password: 'stars' });
  assert.equal((await luigi.next('room')).you, 1);
  room = await host.next('room');
  assert.deepEqual(room.members.map((m) => m.name), ['Sean', 'Luigi']);

  const old = await join('Old', 'b0');
  old.send({ t: 'join', id: room.id, password: 'stars' });
  assert.equal((await old.next('error')).code, 'build');
  const other = await join('Other', 'b1', 'd2');
  other.send({ t: 'join', id: room.id, password: 'stars' });
  assert.equal((await other.next('error')).code, 'disc');

  luigi.send({ t: 'start' }); // only the host can
  luigi.send({ t: 'info', info: { mods: ['no'] } });
  host.send({ t: 'info', info: { mods: ['Star Price: Free'] } });
  assert.deepEqual((await luigi.next('room')).info, { mods: ['Star Price: Free'] });
  host.send({ t: 'start' });
  const a = await host.next('start');
  const b = await luigi.next('start');
  assert.equal(a.count, 2);
  assert.equal(b.slot, 1);
  assert.notEqual(a.token, b.token);

  // both restart into the session
  host.socket.close();
  luigi.socket.close();
  await Promise.all([host.closed, luigi.closed]);
  const late = await join('Late');
  late.send({ t: 'join', id: room.id, password: 'stars' });
  assert.equal((await late.next('error')).code, 'playing');
  late.send({ t: 'resume', id: room.id, token: 'guess' });
  assert.equal((await late.next('error')).code, 'gone');

  const host2 = await join('x');
  const luigi2 = await join('y');
  host2.send({ t: 'resume', id: a.id, token: a.token });
  luigi2.send({ t: 'resume', id: b.id, token: b.token });
  let state;
  do state = await host2.next('room'); while (!state.members.every((m) => m.online));
  assert.deepEqual(state.members.map((m) => m.name), ['Sean', 'Luigi']);
  host2.send({ t: 'sig', to: 1, d: 'offer' });
  assert.deepEqual(await luigi2.next('sig'), { t: 'sig', from: 0, d: 'offer' });
  luigi2.send(Uint8Array.from([0, 7, 8, 9]));
  assert.deepEqual([...(await host2.next('binary')).data], [1, 7, 8, 9]);
  host2.send(Uint8Array.from([255, 5]));
  assert.deepEqual([...(await luigi2.next('binary')).data], [0, 5]);
});

test('rooms close with their host, and full rooms stay full', async () => {
  const host = await join('Host');
  host.send({ t: 'create', name: 'Small', max: 2 });
  const { id } = await host.next('room');
  const one = await join('One');
  one.send({ t: 'join', id });
  await one.next('room');
  const two = await join('Two');
  two.send({ t: 'join', id });
  assert.equal((await two.next('error')).code, 'full');
  host.send({ t: 'kick', slot: 1 });
  await one.next('closed');
  two.send({ t: 'join', id });
  await two.next('room');
  host.socket.close();
  await two.next('closed');
  two.send({ t: 'list' });
  assert(!(await two.next('rooms')).rooms.some((r) => r.id === id));
});

test('bad behaviour is stopped', async () => {
  const guesser = await join('G');
  const host = await join('H');
  host.send({ t: 'create', name: 'Locked', password: 'x' });
  const { id } = await host.next('room');
  for (let i = 0; i < 8; i++) guesser.send({ t: 'join', id, password: String(i) });
  assert.equal(await guesser.closed, 1008);
  const garbage = await join('J');
  garbage.socket.send('{nope');
  assert.equal(await garbage.closed, 1007);
  const alone = await join('A');
  alone.send({ t: 'create', name: '   ' });
  assert.equal((await alone.next('error')).code, 'name');
  alone.send({ t: 'create', name: 'Mine' });
  await alone.next('room');
  alone.send({ t: 'start' });
  assert.equal((await alone.next('error')).code, 'alone');
});
