# The room server: how friends find each other online

One of you sets this up **once**. Everyone else needs nothing from this page, only an invite.

## What it is

Every player has the whole game running on their own PC, and the PCs send each other which buttons are pressed. Before they can do that
they have to find each other: home routers let nobody in from outside, and nobody knows the address of the others. So there is
a meeting point that is always reachable, this small program. It keeps the list of rooms, checks passwords and introduces the
PCs to each other. When a game starts it also hands the host's settings and save file to the other players. It stores none of it.
If two PCs can't reach each other directly, it passes their button presses along.

**Cloudflare** is a company with computers in data centers all over the world. Many websites run through it. It also lets anyone run a small
program on those computers for free, and that is all it does here. So nobody has to keep a PC on or change anything in a router.

## Set it up, free, on Cloudflare

You need a GitHub account and a Cloudflare account. Both are free.

1. Press this button and sign in to Cloudflare, or sign up there. If Cloudflare sends you an email to confirm your address, do that first.

   [![Deploy to Cloudflare](https://deploy.workers.cloudflare.com/button)](https://deploy.workers.cloudflare.com/?url=https://github.com/sierzegasean1-star/partyboardMDX/tree/mp4dx/server)

2. Connect your GitHub account when it asks (Cloudflare puts a copy of this small program there), leave the names as they are, and
   press the button that creates and deploys it. It takes a minute or two.
3. Open the address it shows, something like `mp4dx-online.yourname.workers.dev`. It says **Your server is running**. Press **Copy**.
4. In the game press **F1**, open **Settings → Multiplayer**, choose **Create Room** and press **Paste the Address**. At the top left it
   says **Connected**.

That's it. From now on: **Create Room**, **Open the Room**, **Copy Invite**, and send the invite to your friends.

If the button doesn't work: install [Node.js](https://nodejs.org), download this project
([zip](https://github.com/sierzegasean1-star/partyboardMDX/archive/refs/heads/mp4dx.zip)), open a command line in its `server` folder and run
`npm install` and then `npx wrangler deploy`. It opens your browser to sign in to Cloudflare and shows the address at the end.

## What your friends do

1. Get [MP4DX-Windows.zip](https://github.com/sierzegasean1-star/partyboardMDX/releases/tag/mp4dx-latest), extract it, and start **Play MP4DX.bat** with their own MP4DX disc image, the same version as yours.
2. Copy the invite you sent them.
3. In the game: **F1 → Settings → Multiplayer → Join with Invite**.

## If something doesn't work

| The game says | What to do |
| --- | --- |
| The server cannot be reached | Open the address in a browser. If **Your server is running** doesn't come up there, the address is wrong or the server isn't set up yet. |
| Different versions of the game | Close the game on both PCs and start it with **Play MP4DX.bat**, which gets the newest one. |
| Different disc images | Everyone needs the same version of the MP4DX disc image. |
| That room is not there anymore | The host closed it, or the game has started. A new room needs a new invite. |

## What the free plan allows

Far more than a group of friends needs. Playing directly uses next to nothing of it. Games that have to go through the server do, roughly
5 hours of two players a day fit. If it is ever used up, it works again the next day, and nothing is charged.

## On a PC of your own instead

Install [Node.js](https://nodejs.org), then in this folder:

```
npm install
npm start
```

It listens on port 8787 (`PORT=1234` changes that). In the game enter the address under which others reach your PC, `your address:8787`, and your router has
to forward that TCP port to the PC. This way is not encrypted, so do not reuse a password you care about as a room password.

## For developers

`src/lobby.js` is the whole server, `src/worker.js` runs it on Cloudflare and `src/node.js` everywhere else, `src/page.js` is what a browser shows.
`npm test` tests it. An invite is the address of the server with the room and its password after a `#`, a part that browsers never send.
