// Runs the server on your own computer: npm install, then npm start. PORT chooses the port, 8787 if it is not set.
import { createServer } from 'node:http';
import { WebSocketServer } from 'ws';
import { Lobby } from './lobby.js';
import { HEADERS, PAGE } from './page.js';

const lobby = new Lobby();
const http = createServer((_, response) => response.writeHead(200, HEADERS).end(PAGE));
const sockets = new WebSocketServer({ server: http, maxPayload: 128 * 1024 });

sockets.on('connection', (socket, request) => {
  request.socket.setNoDelay(true);
  const client = lobby.connect(socket);
  socket.on('message', (data, binary) => lobby.receive(client, binary ? data : data.toString()));
  socket.on('close', () => lobby.disconnect(client));
  socket.on('error', () => socket.terminate());
  let alive = true;
  socket.on('pong', () => (alive = true));
  const timer = setInterval(() => {
    if (!alive) return socket.terminate();
    alive = false;
    socket.ping();
  }, 20000);
  socket.on('close', () => clearInterval(timer));
});

const port = Number(process.env.PORT) || 8787;
http.listen(port, () => console.log(`MP4DX online server on port ${port}`));
