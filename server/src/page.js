// What a browser shows at the address of the server. Without anything after the # it is for whoever set the server up,
// with it for a friend who opened an invite (make_invite in src/port/net/lobby.cpp). Browsers don't send that part, so
// neither the server nor anyone on the way gets to see which room it is.

export const HEADERS = {
  'content-type': 'text/html; charset=utf-8',
  'cache-control': 'no-store',
  'referrer-policy': 'no-referrer',
  'content-security-policy': "default-src 'none'; style-src 'unsafe-inline'; script-src 'unsafe-inline'; base-uri 'none'; form-action 'none'; frame-ancestors 'none'",
};

export const PAGE = `<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<meta name="robots" content="noindex">
<meta property="og:title" content="Come play Frapper Party 4 Ultra Edition">
<meta property="og:description" content="Copy this link, then press Join with Invite in the game: F1, Settings, Multiplayer.">
<title>Frapper Party 4 Ultra Edition</title>
<style>
  :root { color-scheme: light dark; --back: #f3f0fa; --card: #fff; --text: #241d3a; --soft: #5c5475; --line: #d8d0ea; --main: #6b3fd4; }
  @media (prefers-color-scheme: dark) { :root { --back: #17132a; --card: #221c3b; --text: #f1edff; --soft: #b5abd4; --line: #3d3560; --main: #8a63ee; } }
  * { box-sizing: border-box; }
  body { margin: 0; min-height: 100vh; display: grid; place-items: center; padding: 24px 16px; background: var(--back); color: var(--text); font: 17px/1.55 system-ui, sans-serif; }
  main { width: 100%; max-width: 34rem; padding: 28px; background: var(--card); border: 1px solid var(--line); border-radius: 14px; }
  h1 { margin: 0 0 6px; font-size: 1.5rem; line-height: 1.25; }
  p { margin: 0 0 18px; color: var(--soft); }
  ol { margin: 0; padding-left: 1.3em; }
  li { margin-bottom: 12px; }
  .copy { display: flex; flex-wrap: wrap; gap: 8px; margin-top: 8px; }
  input { flex: 1 1 14rem; min-width: 0; padding: 10px 12px; font: 15px/1.4 ui-monospace, monospace; color: inherit; background: transparent; border: 1px solid var(--line); border-radius: 8px; }
  button { padding: 10px 18px; font: inherit; font-weight: 600; color: #fff; background: var(--main); border: 0; border-radius: 8px; cursor: pointer; }
  :focus-visible { outline: 3px solid var(--main); outline-offset: 2px; }
  [hidden] { display: none; }
</style>
</head>
<body>
<main>
  <div id="invite" hidden>
    <h1>You're invited to a game</h1>
    <p>Frapper Party 4 Ultra Edition</p>
    <ol>
      <li>Copy the invite.<div class="copy"><input readonly aria-label="Invite"><button type="button">Copy</button></div></li>
      <li>Start the game on your PC with <b>Play MP4DX.bat</b>.</li>
      <li>Press <b>F1</b>, open <b>Settings</b>, then <b>Multiplayer</b>, and press <b>Join with Invite</b>.</li>
    </ol>
  </div>
  <div id="server" hidden>
    <h1>Your server is running</h1>
    <p>It lets you and your friends find each other in Frapper Party 4 Ultra Edition.</p>
    <ol>
      <li>Copy its address.<div class="copy"><input readonly aria-label="Address of the server"><button type="button">Copy</button></div></li>
      <li>In the game press <b>F1</b>, open <b>Settings</b>, then <b>Multiplayer</b>, go to <b>Server</b> and press <b>Paste the Address</b>.</li>
      <li>Create a room there, press <b>Copy Invite</b> and send it to your friends. They don't need this address.</li>
    </ol>
  </div>
  <noscript>Address of this server: the part between https:// and the first / in the address bar. In the game: F1, Settings, Multiplayer, Server.</noscript>
</main>
<script>
  function show() {
    var invited = /^#[0-9a-f]{12}(\\.[\\w-]+)?$/.test(location.hash);
    document.getElementById('invite').hidden = !invited;
    document.getElementById('server').hidden = invited;
    document.querySelector('#invite input').value = location.href;
    document.querySelector('#server input').value = location.protocol === 'https:' ? location.host : location.protocol + '//' + location.host;
  }
  document.querySelectorAll('.copy').forEach(function (row) {
    var field = row.querySelector('input'), button = row.querySelector('button');
    field.addEventListener('focus', function () { field.select(); });
    button.addEventListener('click', function () {
      function done() { button.textContent = 'Copied'; setTimeout(function () { button.textContent = 'Copy'; }, 2000); }
      function old() { field.select(); if (document.execCommand('copy')) done(); else button.textContent = 'Press Ctrl+C'; }
      if (navigator.clipboard) navigator.clipboard.writeText(field.value).then(done, old); else old();
    });
  });
  addEventListener('hashchange', show);
  show();
</script>
</body>
</html>
`;
