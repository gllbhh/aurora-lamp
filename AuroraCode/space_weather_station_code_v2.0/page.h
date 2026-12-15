// Web page of the lamp. Plain HTML/CSS/JS kept in flash; edit freely.
// It talks to the lamp through /api/state, /api/scan, /api/wifi, /api/settings and /api/locate.
#pragma once

const char PAGE[] = R"html(<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Aurora lamp</title>
<link rel="stylesheet" href="https://fonts.googleapis.com/css2?family=Instrument+Serif:ital@0;1&family=Martian+Mono:wght@300;500&display=swap">
<style>
:root{--ink:#03050b;--line:#1c2742;--txt:#dfe7f5;--dim:#7f8cab;--aur:#5dffb0;--teal:#29d8c6;--mag:#ff5fa8;--err:#ffb36b}
*{box-sizing:border-box}
html{background:var(--ink);color:var(--txt);font:14px/1.55 "Martian Mono",ui-monospace,Menlo,Consolas,monospace}
body{margin:0;min-height:100vh;overflow-x:hidden}
.sky{position:fixed;inset:0;z-index:-1;overflow:hidden;background:linear-gradient(#03050b 10%,#08112a 65%,#0b1c2c)}
.sky::before{content:"";position:absolute;inset:0;background:
 radial-gradient(1px 1px at 12% 22%,#fffa,transparent),radial-gradient(1px 1px at 67% 9%,#fff8,transparent),
 radial-gradient(1.5px 1.5px at 83% 41%,#fff7,transparent),radial-gradient(1px 1px at 38% 63%,#fff6,transparent),
 radial-gradient(1px 1px at 52% 31%,#fff9,transparent),radial-gradient(1px 1px at 91% 77%,#fff5,transparent);
 background-size:260px 260px}
.sky i{position:absolute;left:-25%;top:-12vh;width:150%;height:52vh;border-radius:50%;filter:blur(46px);mix-blend-mode:screen;opacity:.5;
 background:linear-gradient(90deg,transparent 5%,var(--aur) 30%,var(--teal) 52%,var(--mag) 78%,transparent 95%);
 animation:drift 19s ease-in-out infinite alternate}
.sky i+i{top:4vh;height:30vh;opacity:.32;animation-duration:27s;animation-direction:alternate-reverse;
 background:linear-gradient(90deg,transparent,var(--teal) 25%,var(--aur) 60%,transparent)}
@keyframes drift{from{transform:skewX(-14deg) translateX(-7%) scaleY(.75)}to{transform:skewX(11deg) translateX(7%) scaleY(1.2)}}
main{max-width:640px;margin:0 auto;padding:7vh 22px 80px}
header,section{animation:rise .8s cubic-bezier(.2,.7,.2,1) both}
section:nth-of-type(1){animation-delay:.12s}section:nth-of-type(2){animation-delay:.22s}
section:nth-of-type(3){animation-delay:.32s}section:nth-of-type(4){animation-delay:.42s}
@keyframes rise{from{opacity:0;transform:translateY(18px)}}
.kicker{margin:0;color:var(--dim);font-size:11px;letter-spacing:.22em;text-transform:uppercase}
h1{margin:.1em 0 0;font:italic 400 clamp(96px,30vw,180px)/.9 "Instrument Serif",Georgia,serif;letter-spacing:-.03em;
 background:linear-gradient(170deg,#fff 20%,var(--aur) 70%,var(--teal));-webkit-background-clip:text;background-clip:text;color:transparent}
h1 small{font-size:.35em;margin-left:.05em}
#verdict{margin:.4em 0 1.4em;font:italic 22px/1.3 "Instrument Serif",Georgia,serif;color:var(--txt)}
.gauge{position:relative;height:6px;background:var(--line);border-radius:3px}
.gauge b{position:absolute;inset:0 auto 0 0;width:0;border-radius:3px;background:linear-gradient(90deg,var(--teal),var(--aur));transition:width 1s}
.gauge em{position:absolute;top:-7px;width:2px;height:20px;background:var(--mag);transition:left 1s}
.gauge em::after{content:attr(data-l);position:absolute;top:22px;left:-2.5em;width:5em;text-align:center;font:normal 10px "Martian Mono",monospace;color:var(--mag)}
section{margin-top:56px;padding-top:18px;border-top:1px solid var(--line)}
h2{margin:0 0 18px;font:500 11px "Martian Mono",monospace;letter-spacing:.22em;text-transform:uppercase;color:var(--dim)}
h2 span{color:var(--aur);margin-right:.8em}
.grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(150px,1fr));gap:18px 22px}
label{display:flex;flex-direction:column;gap:6px;font-size:11px;color:var(--dim);letter-spacing:.06em}
input,select{display:block;width:100%;height:42px;margin-top:auto;padding:9px 0;-webkit-appearance:none;font:inherit;font-size:16px;color:var(--txt);
 background:transparent;border:0;border-bottom:1px solid #33416a;border-radius:0;outline:0;transition:border-color .2s,box-shadow .2s}
select{appearance:none;cursor:pointer}
input::-webkit-date-and-time-value{text-align:left}
input::-webkit-calendar-picker-indicator{filter:invert(.7)}
.win{display:grid;grid-template-columns:1fr 1fr auto;gap:22px;align-items:end;margin-top:14px}
.x{background:transparent;color:var(--dim);border:1px solid var(--line);padding:0;width:42px;height:42px;font-size:18px;letter-spacing:0}
.x:hover{color:var(--err);border-color:var(--err)}
h3{margin:30px 0 0;font:500 11px "Martian Mono",monospace;letter-spacing:.06em;color:var(--txt)}
option{background:#0b1226}
input:focus,select:focus{border-color:var(--aur);box-shadow:0 1px 0 var(--aur)}
.hint{margin:8px 0 0;font-size:11px;color:var(--dim)}
button{font:500 12px "Martian Mono",monospace;letter-spacing:.12em;text-transform:uppercase;cursor:pointer;border-radius:2px;padding:13px 20px;transition:transform .15s,box-shadow .2s}
.go{margin-top:26px;color:#02140b;background:var(--aur);border:0}
.go:hover{box-shadow:0 0 28px 2px #5dffb055}.go:active{transform:translateY(1px)}
.ghost{background:transparent;color:var(--aur);border:1px solid #2c5a49;padding:9px 14px;margin-top:14px}
button:focus-visible,summary:focus-visible{outline:2px solid var(--aur);outline-offset:3px}
#nets{display:flex;flex-direction:column;gap:2px;margin-bottom:22px}
.net{display:flex;justify-content:space-between;align-items:center;text-transform:none;letter-spacing:0;font:400 14px "Martian Mono",monospace;
 text-align:left;color:var(--txt);background:#0b122699;border:1px solid transparent;padding:12px 14px}
.net:hover,.net[aria-pressed=true]{border-color:var(--aur);background:#0f2a2499}
.net small{color:var(--dim);font-size:11px;white-space:nowrap;margin-left:12px}
details summary{cursor:pointer;list-style:none;font-size:11px;letter-spacing:.22em;text-transform:uppercase;color:var(--dim)}
details summary::-webkit-details-marker{display:none}
details summary span{color:var(--aur);margin-right:.8em}
details summary b{color:var(--txt);font-weight:500;letter-spacing:.06em;text-transform:none}
details[open] summary{margin-bottom:18px}
.msg{min-height:1.5em;margin:14px 0 0;font-size:12px}
.msg.bad{color:var(--err)}.msg.good{color:var(--aur)}
.done{padding:18px;border:1px solid #2c5a49;background:#0f2a2466;font-size:13px}
.done a{display:block;margin:8px 0;font:italic 26px "Instrument Serif",Georgia,serif;color:var(--aur);word-break:break-all}
footer{margin-top:60px;font-size:10px;color:var(--dim);letter-spacing:.1em}
@media (prefers-reduced-motion:reduce){*,*::before{animation:none!important;transition:none!important}}
</style>
</head>
<body>
<div class="sky" aria-hidden="true"><i></i><i></i></div>
<main>
<header>
 <p class="kicker">Aurora lamp · <span id="where">—</span></p>
 <h1><span id="pct">--</span><small>%</small></h1>
 <p id="verdict">waiting for the sky…</p>
 <div class="gauge" role="img" id="gauge"><b id="fill"></b><em id="tick" data-l="alarm"></em></div>
</header>

<section>
 <details id="wifi">
  <summary><span>01</span>Wi-Fi · <b id="ssidnow"></b></summary>
  <div id="nets" aria-live="polite"></div>
  <form id="wform">
   <div class="grid">
    <label>Network name<input name="ssid" id="ssid" required maxlength="32" autocomplete="off"></label>
    <label>Password<input name="pass" id="pass" type="password" maxlength="63" autocomplete="off"></label>
   </div>
   <button class="ghost" type="button" id="rescan">Scan again</button>
   <button class="go" type="submit">Connect lamp</button>
  </form>
  <div class="msg" id="wmsg" role="status"></div>
 </details>
</section>

<form id="cfg">
<section>
 <h2><span>02</span>Where you watch the sky</h2>
 <div class="grid">
  <label>Latitude (−90 … 90)<input name="lat" type="number" step="any" min="-90" max="90" required></label>
  <label>Longitude (−180 … 180)<input name="lon" type="number" step="any" min="-180" max="360" required></label>
 </div>
 <button class="ghost" type="button" id="locate">Find from network</button>
 <p class="hint">The forecast grid is 1°, so decimals are rounded.</p>
</section>

<section>
 <h2><span>03</span>Aurora alarm</h2>
 <div class="grid">
  <label>Threshold, %<input name="thresh" type="number" min="0" max="100" required></label>
  <label>Standby animation<select name="idle" class="anims"></select></label>
  <label>Aurora animation<select name="auroraAnim" class="anims"></select></label>
 </div>
 <p class="hint">The aurora animation plays when the chance is at or above the threshold.</p>
 <h3>Standby animation on</h3>
 <div id="wins"></div>
 <button class="ghost" type="button" id="addwin">+ Add time</button>
 <p class="hint">No times: on all day. Outside them the lamp stays dark, except for an aurora alarm.
  Lamp clock: <span id="clock">not set yet</span>.</p>
</section>

<section>
 <h2><span>04</span>NeoPixels</h2>
 <div class="grid">
  <label>Number of LEDs<input name="leds" type="number" min="1" max="1000" required></label>
  <label>Brightness (0 … 255)<input name="bright" type="number" min="0" max="255" required></label>
  <label>Data pin (GPIO)<input name="pin" type="number" min="0" max="48" required></label>
 </div>
 <button class="go" type="submit">Save settings</button>
 <div class="msg" id="cmsg" role="status"></div>
</section>
</form>
<footer>NOAA SWPC OVATION forecast · Mobile Fab Lab Oulu</footer>
</main>

<script>
const $ = s => document.querySelector(s);
const sleep = ms => new Promise(r => setTimeout(r, ms));
const form = $('#cfg');
let S, filled = false;

const say = (el, text, kind) => { el.textContent = text; el.className = 'msg ' + (kind || ''); };
async function api(path, body) {
  const r = await fetch(path, body ? {method: 'POST', body: new URLSearchParams(body)} : {});
  if (!r.ok) throw new Error(await r.text());
  return (r.headers.get('content-type') || '').includes('json') ? r.json() : r.text();
}

function render() {
  const a = S.aurora;
  $('#pct').textContent = a < 0 ? '--' : a;
  $('#verdict').textContent = S.ap && !S.connected ? 'setup mode — connect the lamp to your Wi-Fi below'
    : a < 0 ? 'waiting for the forecast…'
    : a >= S.thresh ? 'chance of aurora overhead — look up!' : 'chance of aurora overhead';
  $('#fill').style.width = Math.max(a, 0) + '%';
  $('#tick').style.left = S.thresh + '%';
  $('#gauge').setAttribute('aria-label', `Aurora ${Math.max(a, 0)}%, alarm at ${S.thresh}%`);
  $('#where').textContent = `${S.lat}°, ${S.lon}°`;
  $('#clock').textContent = S.time || 'not set yet';
  $('#ssidnow').textContent = S.connected ? S.ssid : S.ssid ? S.ssid + ' (not connected)' : 'not set';
  if (!filled) {
    filled = true;
    for (const sel of document.querySelectorAll('.anims'))
      sel.replaceChildren(...S.anims.map((n, i) => new Option(n, i)));
    for (const k of ['lat', 'lon', 'thresh', 'idle', 'auroraAnim', 'leds', 'bright', 'pin']) form.elements[k].value = S[k];
    S.sched.split(',').filter(Boolean).forEach(w => addWin(...w.split('-')));
    if (S.ap) { $('#wifi').open = true; scan(); }
  }
}

function addWin(from = '', to = '') {
  if ($('#wins').children.length >= 4) return;
  const row = document.createElement('div');
  row.className = 'win';
  row.innerHTML = '<label>From<input type="time" required></label><label>To<input type="time" required></label>'
    + '<button type="button" class="x" aria-label="Remove time">×</button>';
  const [a, b] = row.querySelectorAll('input');
  a.value = from; b.value = to;
  row.querySelector('.x').onclick = () => { row.remove(); $('#addwin').hidden = false; };
  $('#wins').append(row);
  $('#addwin').hidden = $('#wins').children.length >= 4;
}
$('#addwin').onclick = () => addWin();
const schedOf = () => [...$('#wins').children].map(r => [...r.querySelectorAll('input')].map(i => i.value).join('-')).join(',');

async function refresh() { try { S = await api('/api/state'); render(); } catch (e) {} }

async function scan() {
  const box = $('#nets');
  box.textContent = 'Scanning…';
  try {
    const seen = new Set();
    const nets = (await api('/api/scan')).sort((a, b) => b.rssi - a.rssi)
      .filter(n => n.ssid && !seen.has(n.ssid) && seen.add(n.ssid));
    box.replaceChildren(...nets.map(n => {
      const b = document.createElement('button');
      b.type = 'button'; b.className = 'net';
      b.textContent = n.ssid;  // network names come from the air: never put them in innerHTML
      const q = document.createElement('small');
      q.textContent = (n.rssi > -60 ? '▂▄▆' : n.rssi > -75 ? '▂▄·' : '▂··') + (n.open ? ' open' : ' locked');
      b.append(q);
      b.onclick = () => {
        for (const x of box.children) x.setAttribute('aria-pressed', x === b);
        $('#ssid').value = n.ssid; $('#pass').value = '';
        n.open ? $('#wform').requestSubmit() : $('#pass').focus();
      };
      return b;
    }));
    if (!nets.length) box.textContent = 'No networks found — type the name below.';
  } catch (e) { box.textContent = 'Scan failed — type the name below.'; }
}

$('#rescan').onclick = scan;
$('#wifi').ontoggle = () => { if ($('#wifi').open && !$('#nets').children.length) scan(); };

$('#wform').onsubmit = async e => {
  e.preventDefault();
  const m = $('#wmsg');
  const wasAp = S && S.ap;
  try { await api('/api/wifi', new FormData(e.target)); }
  catch (err) { return say(m, err.message, 'bad'); }
  if (!wasAp) return say(m, 'Switching networks. If the lamp cannot join, its “aurora-lamp” hotspot opens in about 20 s.', 'good');
  say(m, 'Connecting… the hotspot may blink while the lamp changes channel.');
  for (let i = 0; i < 30; i++) {
    await sleep(2000);
    try {
      const s = await api('/api/state');
      if (s.connected && s.ip !== '0.0.0.0') {
        const ip = 'http://' + s.ip + '/', local = 'http://' + s.host + '.local/';
        const d = document.createElement('div');
        d.className = 'done';
        d.append('Connected. Your lamp now lives at');
        for (const u of [ip, local]) { const a = document.createElement('a'); a.href = a.textContent = u; d.append(a); }
        d.append('The hotspot closes in 30 s. Rejoin your own Wi-Fi; this page then moves to the lamp by itself. Bookmark it.');
        m.replaceChildren(d); m.className = 'msg';
        setTimeout(() => location.href = ip, 40000);
        return;
      }
    } catch (err) {}
  }
  say(m, 'Could not join that network. Check the password and try again.', 'bad');
};

form.onsubmit = async e => {
  e.preventDefault();
  const f = new FormData(form);
  f.set('sched', schedOf());
  try { await api('/api/settings', f); say($('#cmsg'), 'Saved. The lamp switched over.', 'good'); refresh(); }
  catch (err) { say($('#cmsg'), err.message, 'bad'); }
};

$('#locate').onclick = async () => {
  try {
    S = await api('/api/locate', {});
    form.elements.lat.value = S.lat; form.elements.lon.value = S.lon;
    render(); say($('#cmsg'), 'Location found from your network. Saved.', 'good');
  } catch (err) { say($('#cmsg'), err.message, 'bad'); }
};

refresh();
setInterval(refresh, 5000);
</script>
</body>
</html>
)html";
