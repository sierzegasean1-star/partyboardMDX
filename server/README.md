# MP4DX online server

Keeps the list of rooms, checks passwords and helps players find each other. The game does not run here: once a room starts,
the players' PCs talk to each other directly. Only when two PCs cannot reach each other does this pass their messages along.

You need one of these for you and your friends. Pick one of the two ways.

## Free, on Cloudflare (recommended)

You need a Cloudflare account and a GitHub account. Both are free, no payment details needed.

1. Click this button and sign in to Cloudflare:

   [![Deploy to Cloudflare](https://deploy.workers.cloudflare.com/button)](https://deploy.workers.cloudflare.com/?url=https://github.com/sierzegasean1-star/partyboardMDX/tree/mp4dx/server)

2. Connect your GitHub account when it asks, leave the names as they are, and press **Create and deploy**.
3. When it is done, open the address it shows, something like `mp4dx-online.yourname.workers.dev`. A page tells you what to
   type into the game.
4. In the game press **F1**, open **Settings → Multiplayer** and enter that address as **Server**. Give it to your friends too.

From a command line instead: install [Node.js](https://nodejs.org), then in this folder run `npm install` and `npx wrangler deploy`.

The free plan is far more than a group of friends needs. Playing directly uses next to nothing of it. Games that have to go
through the server do, roughly 5 hours of two players a day fit.

## On a PC of your own

Install [Node.js](https://nodejs.org), then in this folder:

```
npm install
npm start
```

It listens on port 8787 (`PORT=1234` changes that). Friends enter `your address:8787`, and your router has to forward that TCP
port to the PC. This way is not encrypted, so do not reuse a password you care about as a room password.

## For developers

`src/lobby.js` is the whole server, `src/worker.js` runs it on Cloudflare and `src/node.js` everywhere else. `npm test` tests it.
