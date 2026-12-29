/*  GHOSTNET V2: off-grid, RAM-only chat + Global room, Ghost Poll & hidden secrets for ESP8266
    Board: any ESP8266 (NodeMCU / Wemos D1 mini). Needs only the ESP8266 core.
    Join Wi-Fi "GHOSTNET", then open http://192.168.4.1
    Press the FLASH button (after boot) to wipe all messages, polls and members. */

#include <ESP8266WiFi.h>
#include <ESP8266WebServer.h>
#include <DNSServer.h>

const char* SSID_NAME = "GHOSTNET";
const char* WIFI_PASS = "GHOSTNET";        // CHANGE THIS (8+ characters)
const char* FW_VER    = "v2.0";

#define SLOTS            32                     // messages kept in RAM before oldest is erased
#define MAXLEN           640                    // max message payload size (base64 chars)
#define LIFE_MS          (30UL * 60UL * 1000UL) // messages expire after 30 minutes
#define MAX_POLLS        4                      // max concurrent Ghost Polls in RAM
#define POLL_MAXLEN      512                    // max poll payload size (base64 chars)
#define POLL_LIFE_MS     (3UL * 60UL * 1000UL)  // Ghost Polls vanish after 3 minutes
#define BOO_LIFE_MS      4500UL                 // /boo broadcast window (ms)
#define BLACKOUT_LIFE_MS 5500UL                 // /blackout broadcast window (ms)
#define BOO_COOL_MS      2000UL                 // /boo anti-spam cooldown (ms)
#define BLACKOUT_COOL_MS 30000UL                // /blackout anti-spam cooldown (ms)
#define SEATS            16                     // members and unused invites

struct Msg {
  uint32_t id;
  uint32_t at;
  char room[9];
  char data[MAXLEN + 1];
};

struct Poll {
  uint32_t id;
  uint32_t at;
  char room[9];
  uint8_t optCount;
  uint8_t counts[4];
  uint8_t votes[SEATS];                         // 0 = unvoted, 1..4 = option+1 (board-only seat guard)
  char data[POLL_MAXLEN + 1];
};

struct PrivRoom {
  char room[9];
  uint16_t membersMask;
  uint32_t at;
};

Msg box[SLOTS];                                 // fixed buffers: no heap fragmentation
Poll polls[MAX_POLLS];
PrivRoom privRooms[SEATS];
uint32_t nextId = 1, nextPollId = 1, bootId;
uint32_t members[SEATS], invites[SEATS], seatSeen[SEATS];
uint8_t huntStep[SEATS];
int joined = 0, made = 0;

uint32_t fxId = 0, fxAt = 0, lastBoo = 0, lastBlackout = 0;
uint8_t fxType = 0;                             // 0 = none, 1 = boo, 2 = blackout
bool booUsed = false, blackoutUsed = false;

ESP8266WebServer server(80);
DNSServer dns;

const char PAGE[] PROGMEM = R"HTML(<!doctype html><html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1"><title>GHOSTNET V2</title>
<style>
:root{--bg:#0b0305;--panel:#1a080d;--ink:#ffecee;--dim:#b98a91;--hot:#ff1f3d;--ice:#ff9b8a;--line:#5c1a26;color-scheme:dark}
body[data-theme="ecto"]{--bg:#030b06;--panel:#081910;--ink:#eafff0;--dim:#7db894;--hot:#24f076;--ice:#8effb8;--line:#164a2d}
body[data-theme="cyan"]{--bg:#03080e;--panel:#081523;--ink:#eaf7ff;--dim:#84a8c4;--hot:#26d6ff;--ice:#9beaff;--line:#163d5c}
body[data-theme="amber"]{--bg:#0c0702;--panel:#1c1105;--ink:#fff4e2;--dim:#c09b6c;--hot:#ff9f1c;--ice:#ffd089;--line:#573610}
*{box-sizing:border-box;margin:0}
html,body{height:100%}
body{background:var(--bg);color:var(--ink);font:15px/1.45 ui-monospace,Menlo,Consolas,monospace;
background-image:repeating-linear-gradient(0deg,transparent 0 3px,#ffffff08 3px 4px);overflow:hidden}
h1{font:900 clamp(32px,11vw,58px)/1 system-ui,sans-serif;letter-spacing:-.04em;text-shadow:3px 0 var(--hot),-3px 0 var(--ice)}
h2{font:800 20px/1.2 system-ui,sans-serif;color:var(--ink)}
p{color:var(--dim)}
input{width:100%;min-width:0;background:var(--bg);color:var(--ink);border:2px solid var(--line);padding:11px 12px;font:inherit;font-size:16px}
input:focus,button:focus-visible{outline:2px solid var(--ice)}
button{background:var(--hot);color:var(--bg);border:0;padding:11px 15px;font:800 14px system-ui,sans-serif;cursor:pointer;touch-action:manipulation}
button.ghost{background:transparent;color:var(--ice);border:1px solid var(--line);padding:8px 11px;font:700 12px ui-monospace,monospace}
button.sm{padding:6px 10px;font-size:12px}
#terms{position:fixed;inset:0;z-index:20;background:var(--bg);overflow:auto;padding:24px}
#terms div{max-width:460px;margin:auto;display:flex;flex-direction:column;gap:12px}
#ok{min-height:48px;font-size:16px}
#gate{height:100%;overflow-y:auto;display:flex;flex-direction:column;justify-content:center;gap:10px;max-width:440px;margin:auto;padding:20px 24px}
.gtop{display:flex;align-items:center;justify-content:space-between;gap:10px}
.logo{width:54px;height:54px;flex:none;cursor:pointer;transition:transform .3s ease,filter .3s ease;-webkit-user-select:none;user-select:none;-webkit-touch-callout:none;touch-action:none}
.logo.holding{transform:scale(1.1);filter:drop-shadow(0 0 10px var(--hot))}
header .logo{width:28px;height:28px}
.ver{display:inline-block;font-size:12px;color:var(--dim);border:1px solid var(--line);padding:3px 8px;cursor:pointer;user-select:none}
.ver.ph{color:var(--ice);border-color:var(--hot)}
.kbadge{display:none;font-size:11px;font-weight:800;background:var(--hot);color:var(--bg);padding:2px 7px;letter-spacing:.03em}
.kbadge.on{display:inline-block}
.tabs{display:flex;gap:8px}
.tabs button{flex:1;background:var(--panel);color:var(--dim);border:2px solid var(--line)}
.tabs button.on{background:var(--hot);color:var(--bg);border-color:var(--hot)}
.notice{font-size:12px;padding:8px 10px;background:var(--panel);border-left:3px solid var(--hot);color:var(--ink)}
.notice.priv{border-left-color:var(--ice);color:var(--dim)}
#chat{display:none;height:100%;max-width:660px;margin:auto;flex-direction:column}
header{display:flex;align-items:center;gap:8px;padding:9px 12px;background:var(--panel);flex-wrap:wrap}
header b{font:900 18px system-ui,sans-serif;text-shadow:2px 0 var(--hot),-2px 0 var(--ice);margin-right:auto}
header span.st{font-size:11px;color:var(--ice)}
#banner{display:flex;align-items:center;justify-content:space-between;gap:8px;padding:6px 12px;background:#140509;border-bottom:1px solid var(--line);font-size:12px;color:var(--ice)}
body[data-theme="ecto"] #banner{background:#05140c}
body[data-theme="cyan"] #banner{background:#06111c}
body[data-theme="amber"] #banner{background:#160d04}
#banner.pub{color:var(--ink);border-left:4px solid var(--hot)}
#banner.priv{color:var(--ice);border-left:4px solid var(--ice)}
#fuse{display:flex;gap:2px;padding:5px 12px 6px;background:var(--panel)}
#fuse i{flex:1;height:4px;background:#3b121a}
#fuse i.on{background:var(--ice)}
#fuse.full i.on{background:var(--hot)}
#log{flex:1;overflow-y:auto;padding:12px;display:flex;flex-direction:column;gap:10px}
.m{align-self:flex-start;max-width:86%;background:var(--panel);border-left:4px solid var(--c);padding:8px 12px;overflow-wrap:anywhere}
.m.me{align-self:flex-end;border-left:0;border-right:4px solid var(--c)}
.m small{display:block;color:var(--c);font-weight:700;margin-bottom:2px}
.m.dying{opacity:.45}
.m.bad{color:var(--dim);font-style:italic}
.m.sys{align-self:center;max-width:94%;border-left:3px solid var(--ice);border-right:3px solid var(--ice);font-size:13px;color:var(--ink);text-align:left}
.m.sys.keeper{border-color:var(--hot);background:#250a12}
.poll{align-self:stretch;background:var(--panel);border:1px solid var(--line);border-left:4px solid var(--hot);padding:10px 12px;display:flex;flex-direction:column;gap:7px}
.poll.bad{color:var(--dim);font-style:italic;border-left-color:#666}
.phdr{display:flex;justify-content:space-between;gap:8px;font-size:11px;color:var(--ice);flex-wrap:wrap}
.pq{font:700 15px/1.35 system-ui,sans-serif;color:var(--ink);overflow-wrap:anywhere}
.popt{position:relative;width:100%;text-align:left;background:var(--bg);color:var(--ink);border:1px solid var(--line);padding:9px 10px;font:600 14px ui-monospace,monospace;overflow:hidden;display:flex;justify-content:space-between;align-items:center;gap:8px}
.popt:disabled{cursor:default}
.popt.picked{border-color:var(--hot)}
.pfill{position:absolute;inset:0 auto 0 0;width:0%;background:var(--hot);opacity:.36;transition:width .35s ease;pointer-events:none}
.popt span{position:relative;z-index:1;overflow-wrap:anywhere}
.pcnt{font-size:12px;color:var(--ice);white-space:nowrap}
#bar{display:flex;gap:6px;padding:9px 10px;background:var(--panel);align-items:center}
#pollBtn{padding:10px 11px;background:var(--bg);border:2px solid var(--line);color:var(--hot);font-size:16px;line-height:1}
.modal{position:fixed;inset:0;z-index:15;background:rgba(4,1,2,.86);display:none;align-items:center;justify-content:center;padding:16px}
.modal.open{display:flex}
.card{width:100%;max-width:440px;max-height:90vh;overflow-y:auto;background:var(--panel);border:2px solid var(--hot);padding:16px;display:flex;flex-direction:column;gap:10px}
.row{display:flex;gap:8px;align-items:center}
.row>*{flex:1}
.optrow{display:flex;gap:6px;align-items:center}
.kv{display:grid;grid-template-columns:1fr auto;gap:6px 12px;font-size:13px;background:var(--bg);padding:10px;border:1px solid var(--line)}
.kv b{color:var(--ice);text-align:right}
.riddle{padding:12px;background:var(--bg);border-left:3px solid var(--hot);font-style:italic;color:var(--ink);line-height:1.6}
#toast{position:fixed;bottom:74px;left:50%;transform:translateX(-50%);z-index:25;background:var(--panel);border:1px solid var(--hot);color:var(--ink);padding:7px 13px;font-size:12px;display:none;pointer-events:none;white-space:nowrap}
#booFx{position:fixed;top:24%;left:-130px;z-index:30;pointer-events:none;display:none;align-items:center;gap:6px}
#booFx.fly{display:flex;animation:boofly 2.6s ease-in-out forwards}
#booFx span{background:var(--hot);color:var(--bg);font:900 13px system-ui,sans-serif;padding:3px 8px}
@keyframes boofly{0%{transform:translate(0,0) scale(.9)}30%{transform:translate(38vw,-26px) scale(1.1)}65%{transform:translate(76vw,18px) scale(1.05)}100%{transform:translate(calc(100vw + 180px),-12px) scale(.95)}}
#blackout{position:fixed;inset:0;z-index:35;background:#040102;display:flex;flex-direction:column;align-items:center;justify-content:center;gap:24px;opacity:0;visibility:hidden;pointer-events:none;transition:opacity .4s ease,visibility .4s ease}
#blackout.on{opacity:1;visibility:visible;pointer-events:auto}
.eyes{display:flex;gap:38px;animation:eyeBreathe 2.6s ease-in-out infinite}
.eye{width:42px;height:18px;background:#ff1f3d;box-shadow:0 0 18px #ff1f3d;clip-path:polygon(0 0,100% 42%,82% 100%,14% 72%)}
.eye.r{transform:scaleX(-1)}
@keyframes eyeBreathe{0%,100%{opacity:.82}50%{opacity:1}}
.peek{position:absolute;bottom:22px;font-size:11px;color:#6b2631}
.glitch{animation:vglitch .45s ease-out}
@keyframes vglitch{0%{transform:translateX(-4px);filter:hue-rotate(18deg)}50%{transform:translateX(3px)}100%{transform:none;filter:none}}
#arena{position:relative;height:190px;background:var(--bg);border:1px solid var(--line);overflow:hidden;touch-action:manipulation}
.target{position:absolute;width:38px;height:38px;cursor:pointer;transition:transform .12s ease}
@media(prefers-reduced-motion:reduce){.glitch,#booFx.fly,.eyes{animation:none!important}.pfill,#blackout{transition:none!important}}
</style></head><body>

<div id="terms"><div>
<h1>Before you enter</h1>
<p>GHOSTNET V2 is a local chat running on a tiny board near you. It is for lawful use only.</p>
<p>No threats, harassment, hate, sexual content involving minors, scams or planning of anything illegal. You are responsible for what you send.</p>
<p>Messages stay in RAM for up to 30 minutes (Ghost Polls vanish in 3 minutes). Others can still screenshot, copy or photograph them.</p>
<p>This is a hobby project with unaudited encryption. No privacy or safety guarantee. In an emergency, call your local emergency number.</p>
<button id="ok" type="button" onclick="okTerms()">I agree, continue</button>
<p>Do not agree? Close this page.</p>
</div></div>
<script>
function okTerms(){var t=document.getElementById("terms");if(t)t.remove();try{sessionStorage.setItem("gt","1")}catch(e){}}
try{if(sessionStorage.getItem("gt")==="1")okTerms()}catch(e){}
</script>

<form id="gate" onsubmit="return false">
<div class="gtop">
<svg id="logo1" class="logo" viewBox="0 0 64 64" aria-label="Ghostnet logo"><path fill="var(--hot)" d="M32 4C18 4 10 15 10 29v31l8-7 7 7 7-7 7 7 7-7 8 7V29C54 15 46 4 32 4z"/><path fill="var(--bg)" d="M18 24l11 5-2 6-8-3zM46 24l-11 5 2 6 8-3z"/></svg>
<div><span id="keeper1" class="kbadge">👻 GHOST KEEPER</span> <span id="ver1" class="ver">v2.0</span></div>
</div>
<h1>GHOSTNET</h1>
<p>Off-grid RAM chat. Pull the plug and it is gone.</p>
<div class="tabs">
<button type="button" id="mGlob" class="on">Global (Public)</button>
<button type="button" id="mPriv">Private Room</button>
</div>
<div id="gNote" class="notice"><b>Public: anyone here can read this.</b><br>Global means everyone within reach of this board (local Wi-Fi only, no internet). No invite or room phrase needed.</div>
<div id="pBox" style="display:none;flex-direction:column;gap:8px">
<input id="key" type="password" placeholder="Secret room phrase (8+ chars)" autocomplete="off">
<div class="notice priv">Everyone who types the same phrase can read each other.</div>
</div>
<input id="nick" placeholder="Your codename" maxlength="16" autocomplete="off">
<input id="code" style="display:none" placeholder="Invite code (blank to create new room)" maxlength="6" autocomplete="off">
<button id="goBtn" type="submit">Join Global Chat</button>
<p id="err" role="alert"></p>
</form>

<div id="chat">
<header>
<svg id="logo2" class="logo" viewBox="0 0 64 64" aria-label="Ghostnet logo"><path fill="var(--hot)" d="M32 4C18 4 10 15 10 29v31l8-7 7 7 7-7 7 7 7-7 8 7V29C54 15 46 4 32 4z"/><path fill="var(--bg)" d="M18 24l11 5-2 6-8-3zM46 24l-11 5 2 6 8-3z"/></svg>
<b>GHOSTNET</b>
<span id="keeper2" class="kbadge">👻 KEEPER</span>
<span id="ver2" class="ver">v2.0</span>
<button id="inv" type="button" class="sm">Invite</button>
<span id="st" class="st">linking…</span>
</header>
<div id="banner" class="pub">
<span id="bTxt">PUBLIC · Anyone here can read this</span>
<button id="swRoom" type="button" class="ghost">Private Room</button>
</div>
<div id="fuse" title="Total board RAM slots used"></div>
<div id="log"></div>
<form id="bar" onsubmit="return false">
<button id="pollBtn" type="button" title="Create Ghost Poll" aria-label="Create Ghost Poll">👻</button>
<input id="txt" placeholder="Say something in Global (/boo, /blackout)" maxlength="200" autocomplete="off">
<button type="submit">Send</button>
</form>
</div>

<div id="pollBox" class="modal" role="dialog" aria-label="Create Ghost Poll">
<form id="pollForm" class="card" onsubmit="return false">
<h2>👻 Drop a Ghost Poll</h2>
<p style="font-size:12px">One vote per member seat · Totals only · Vanishes in 3 min or on power off.</p>
<input id="pq" placeholder="Ask a question (e.g. Pizza or momos?)" maxlength="80" autocomplete="off">
<div id="popts" style="display:flex;flex-direction:column;gap:6px"></div>
<div class="row">
<button id="addOpt" type="button" class="ghost">+ Add option</button>
<button id="cancelPoll" type="button" class="ghost">Cancel</button>
<button type="submit">Launch Poll</button>
</div>
<p id="pErr" style="font-size:12px;color:var(--ice)"></p>
</form>
</div>

<div id="roomBox" class="modal" role="dialog" aria-label="Switch room">
<form id="roomForm" class="card" onsubmit="return false">
<h2>Switch Room</h2>
<p style="font-size:12px">Keep your seat on the board and move between Global and private phrase rooms.</p>
<button id="goGlob" type="button">🌍 Switch to Global (Public: anyone here can read)</button>
<hr style="border:0;border-top:1px solid var(--line)">
<input id="swKey" type="password" placeholder="Private room phrase (8+ chars)" autocomplete="off">
<input id="swCode" style="display:none" placeholder="Invite code (required for existing room)" maxlength="6" autocomplete="off">
<div class="row">
<button id="cancelRoom" type="button" class="ghost">Cancel</button>
<button type="submit">🔒 Enter Private Room</button>
</div>
<p id="rErr" style="font-size:12px;color:var(--ice)"></p>
</form>
</div>

<div id="vault" class="modal" role="dialog" aria-label="The Ghost Vault">
<div id="vaultCard" class="card">
<div class="row" style="justify-content:space-between"><h2 style="flex:none">🗝️ The Ghost Vault</h2><span id="huntStat" class="ver">Hunt 0/3</span></div>
<p style="font-size:12px">Chamber II · Secrets live only while the board stays awake.</p>
<div class="riddle">
I turn plain whispers into scrambled sight;<br>
Only a shared phrase sets my words aright.<br>
Speak this six-letter word in Global chat<br>
To wake the next clue where the spirits sat.
</div>
<div id="hintTxt" style="display:none;font-size:12px;color:var(--ice)">Hint: Starts with C, ends with R — another word for an encryption code.</div>
<div id="clue2Vault" style="display:none;font-size:12px;padding:8px;border:1px solid var(--ice);color:var(--ink)">
Clue II active: Tap the version number (<b>v2.0</b>) 7 times to enter Phantom Mode and claim the Relic Word inside!
</div>
<div class="row">
<button id="hintBtn" type="button" class="ghost">Hint</button>
<button id="vSecretBtn" type="button" class="ghost" style="display:none">🎮 V2 Secret</button>
<button id="closeVault" type="button">Close Vault</button>
</div>
</div>
</div>

<div id="dev" class="modal" role="dialog" aria-label="Phantom Developer Panel">
<div class="card">
<h2>👁️ Phantom Panel</h2>
<p style="font-size:12px">Live ESP8266 hardware &amp; RAM telemetry.</p>
<div class="kv">
<span>Firmware</span><b id="dVer">v2.0</b>
<span>Uptime</span><b id="dUp">--</b>
<span>Free RAM</span><b id="dRam">--</b>
<span>Connected Devices</span><b id="dDev">--</b>
<span>Member Seats</span><b id="dSeats">--</b>
<span>RAM Slots / Polls</span><b id="dSlots">--</b>
</div>
<div id="relicBox" style="font-size:12px;padding:8px;background:var(--bg);border-left:3px solid var(--hot)"></div>
<div class="row">
<button id="openSec" type="button" class="ghost">🎮 V2 Secret</button>
<button id="refDev" type="button" class="ghost">Refresh</button>
<button id="closeDev" type="button">Close</button>
</div>
</div>
</div>

<div id="v2sec" class="modal" role="dialog" aria-label="GHOSTNET V2 Secret">
<div class="card">
<h2>👻 V2 Secret: Ectoplasm Arcade</h2>
<p style="font-size:12px">Version surprise! Pick a visual theme or catch ghosts on the radar.</p>
<div class="tabs" id="themeBtns">
<button type="button" data-th="">Crimson</button>
<button type="button" data-th="ecto">Ectoplasm</button>
<button type="button" data-th="cyan">Spectral</button>
<button type="button" data-th="amber">Amber</button>
</div>
<div class="row" style="font-size:12px;color:var(--ice)">
<span>Score: <b id="gScore">0</b></span>
<span>Time: <b id="gTime">15s</b></span>
<span style="text-align:right">Best: <b id="gBest">0</b></span>
</div>
<div id="arena"></div>
<div class="row">
<button id="gStart" type="button">Start 15s Hunt</button>
<button id="closeSec" type="button" class="ghost">Close</button>
</div>
</div>
</div>

<div id="toast"></div>
<div id="booFx" aria-hidden="true">
<svg width="56" height="56" viewBox="0 0 64 64"><path fill="var(--hot)" d="M32 4C18 4 10 15 10 29v31l8-7 7 7 7-7 7 7 7-7 8 7V29C54 15 46 4 32 4z"/><path fill="var(--bg)" d="M18 24l11 5-2 6-8-3zM46 24l-11 5 2 6 8-3z"/></svg>
<span>BOO!</span>
</div>
<div id="blackout" aria-hidden="true">
<div class="eyes"><div class="eye"></div><div class="eye r"></div></div>
<div class="peek">tap anywhere to peek</div>
</div>

<script>
const $=i=>document.getElementById(i),E=new TextEncoder,D=new TextDecoder;
window.onerror=(m,u,l)=>{const e=$("err");if(e)e.textContent="Script error L"+l+": "+m};
const GLOBAL="GLOBAL00";
// SHA-256 (WebCrypto is unavailable on plain http, so it lives here)
const P=[];for(let n=2;P.length<64;n++)if(P.every(p=>n%p))P.push(n);
const frac=x=>((x%1)*4294967296)>>>0;
const K=P.map(p=>frac(Math.cbrt(p))),H0=P.slice(0,8).map(p=>frac(Math.sqrt(p)));
const rr=(x,n)=>(x>>>n)|(x<<(32-n));
function sha(m){
 const len=((m.length+72)>>6)<<6,b=new Uint8Array(len),v=new DataView(b.buffer),h=H0.slice(),w=new Int32Array(64);
 b.set(m);b[m.length]=128;v.setUint32(len-4,m.length*8);
 for(let o=0;o<len;o+=64){
  for(let i=0;i<64;i++){
   if(i<16)w[i]=v.getInt32(o+i*4);
   else{const x=w[i-15],y=w[i-2];w[i]=w[i-16]+(rr(x,7)^rr(x,18)^(x>>>3))+w[i-7]+(rr(y,17)^rr(y,19)^(y>>>10))|0}
  }
  let[a,c,d,e,f,g,i2,j]=h;
  for(let i=0;i<64;i++){
   const t1=j+(rr(f,6)^rr(f,11)^rr(f,25))+((f&g)^(~f&i2))+K[i]+w[i]|0;
   const t2=(rr(a,2)^rr(a,13)^rr(a,22))+((a&c)^(a&d)^(c&d))|0;
   j=i2;i2=g;g=f;f=e+t1|0;e=d;d=c;c=a;a=t1+t2|0;
  }
  [a,c,d,e,f,g,i2,j].forEach((x,i)=>h[i]=h[i]+x|0);
 }
 const out=new Uint8Array(32),ov=new DataView(out.buffer);h.forEach((x,i)=>ov.setInt32(i*4,x));return out;
}
const cat=(...a)=>{const r=new Uint8Array(a.reduce((s,x)=>s+x.length,0));let o=0;for(const x of a){r.set(x,o);o+=x.length}return r};
function hmac(k,m){const i=new Uint8Array(64).fill(54),o=new Uint8Array(64).fill(92);k.forEach((x,n)=>{i[n]^=x;o[n]^=x});return sha(cat(o,sha(cat(i,m))))}
function chacha(key,nonce,data){
 const s=new Uint32Array(16),k=new DataView(key.buffer),n=new DataView(nonce.buffer,nonce.byteOffset),out=new Uint8Array(data.length);
 s.set([0x61707865,0x3320646e,0x79622d32,0x6b206574]);
 for(let i=0;i<8;i++)s[4+i]=k.getUint32(i*4,true);
 for(let i=0;i<3;i++)s[13+i]=n.getUint32(i*4,true);
 for(let p=0,c=1;p<data.length;p+=64,c++){
  s[12]=c;const x=s.slice();
  const q=(a,b,c,d)=>{
   x[a]+=x[b];x[d]=rr(x[d]^x[a],16);x[c]+=x[d];x[b]=rr(x[b]^x[c],20);
   x[a]+=x[b];x[d]=rr(x[d]^x[a],24);x[c]+=x[d];x[b]=rr(x[b]^x[c],25)};
  for(let r=0;r<10;r++){q(0,4,8,12);q(1,5,9,13);q(2,6,10,14);q(3,7,11,15);q(0,5,10,15);q(1,6,11,12);q(2,7,8,13);q(3,4,9,14)}
  for(let i=0;i<64&&p+i<data.length;i++)out[p+i]=data[p+i]^((x[i>>2]+s[i>>2])>>>((i%4)*8));
 }
 return out;
}
function b64e(u){let s="";for(let i=0;i<u.length;i++)s+=String.fromCharCode(u[i]);return btoa(s)}
function b64d(s){const r=atob(s),u=new Uint8Array(r.length);for(let i=0;i<r.length;i++)u[i]=r.charCodeAt(i);return u}
function randBytes(n){const u=new Uint8Array(n);if(window.crypto&&crypto.getRandomValues)crypto.getRandomValues(u);else for(let i=0;i<n;i++)u[i]=(Math.random()*256)|0;return u}
function hex8(u){return Array.from(u.slice(0,4),b=>b.toString(16).padStart(2,"0")).join("")}
function pubSeal(o){return b64e(E.encode(JSON.stringify(o)))}
function pubUnseal(s){try{return JSON.parse(D.decode(b64d(s)))}catch(e){return null}}
function seal(o){const n=randBytes(12),body=cat(n,chacha(ek,n,E.encode(JSON.stringify(o))));return b64e(cat(body,hmac(mk,body).slice(0,16)))}
function unseal(s){
 try{
  const r=b64d(s),body=r.slice(0,-16),tag=hmac(mk,body);
  if(!r.slice(-16).every((x,i)=>x===tag[i]))return null;
  return JSON.parse(D.decode(chacha(ek,body.slice(0,12),body.slice(12))));
 }catch(e){return null}
}
function pack(o){return curRoom===GLOBAL?pubSeal(o):seal(o)}
function unpack(s){return curRoom===GLOBAL?pubUnseal(s):unseal(s)}
function roomIdOf(phrase){return hex8(sha(E.encode("room:"+phrase)))}
function deriveRoom(phrase){
 let h=E.encode("ghostnet:"+phrase);
 for(let i=0;i<20000;i++)h=sha(h);
 ek=sha(cat(h,E.encode("enc")));mk=sha(cat(h,E.encode("mac")));
 curRoom=roomIdOf(phrase);
}

const getS=k=>{try{return sessionStorage.getItem(k)||""}catch(e){return""}};
const setS=(k,v)=>{try{sessionStorage.setItem(k,v)}catch(e){}};
let tok=getS("gk"),ek=null,mk=null,nick="ghost",curRoom=GLOBAL,gateMode="global";
let last=0,boot="",busy=false,pollTimer=null,devTimer=null,gateVault=false;
let lastFxId=-1,boTimer=null,booTimer=null,toastTimer=null;
let hunt=+(getS("ghunt")||0),phantom=getS("gph")==="1",bestScore=+(getS("gbest")||0);

function applyTheme(t){
 if(t)document.body.setAttribute("data-theme",t);else document.body.removeAttribute("data-theme");
 setS("gth",t||"");
 [...$("themeBtns").children].forEach(b=>b.classList.toggle("on",b.dataset.th===(t||"")));
}
applyTheme(getS("gth"));

function syncBadges(){
 const k=hunt>=4;
 $("keeper1").classList.toggle("on",k);
 $("keeper2").classList.toggle("on",k);
 $("ver1").classList.toggle("ph",phantom);
 $("ver2").classList.toggle("ph",phantom);
 $("ver1").textContent=phantom?"v2.0 · PHANTOM":"v2.0";
 $("ver2").textContent=phantom?"v2.0 · PHANTOM":"v2.0";
 $("huntStat").textContent=k?"Ghost Keeper":("Hunt "+Math.min(hunt,3)+"/3");
 $("clue2Vault").style.display=hunt>=2&&hunt<4?"block":"none";
 $("vSecretBtn").style.display=(phantom||k)?"inline-block":"none";
 const rb=$("relicBox");
 if(hunt>=3){
  rb.innerHTML='Phantom Relic: <b style="color:var(--ice)">AFTERGLOW</b><br><span style="color:var(--dim)">'+(k?'Ghost Keeper seal claimed!':'Speak this word in Global chat to earn the Ghost Keeper badge.')+'</span>';
 }else{
  rb.innerHTML='🔒 <b>Phantom Relic Sealed</b><br><span style="color:var(--dim)">Follow the Ghost Vault hunt to reveal what lives here.</span>';
 }
}
syncBadges();

async function advanceHunt(step,word=""){
 if(!tok){
  if(step===1&&hunt<1){hunt=1;setS("ghunt","1");syncBadges()}
  return step===1;
 }
 try{
  const r=await fetch("/hunt?k="+tok+"&step="+step+(word?"&w="+encodeURIComponent(word):""),{method:"POST"});
  if(!r.ok)return false;
  const b=+(await r.text());
  if(b>hunt){hunt=b;setS("ghunt",String(hunt))}
  syncBadges();return true;
 }catch(e){return false}
}

function toast(msg,ms=2400){
 const t=$("toast");t.textContent=msg;t.style.display="block";
 clearTimeout(toastTimer);toastTimer=setTimeout(()=>t.style.display="none",ms);
}

// Hold logo 3 seconds -> Ghost Vault
function attachHold(el){
 let tm=null;
 const start=e=>{
  if(e.button&&e.button!==0)return;
  el.classList.add("holding");
  clearTimeout(tm);
  tm=setTimeout(()=>{el.classList.remove("holding");openVault()},3000);
 };
 const stop=()=>{clearTimeout(tm);el.classList.remove("holding")};
 if(window.PointerEvent){
  el.addEventListener("pointerdown",start);
  ["pointerup","pointerleave","pointercancel"].forEach(ev=>el.addEventListener(ev,stop));
 }else{
  el.addEventListener("mousedown",start);el.addEventListener("touchstart",start);
  ["mouseup","mouseleave","touchend","touchcancel"].forEach(ev=>el.addEventListener(ev,stop));
 }
 el.addEventListener("contextmenu",e=>e.preventDefault());
}
attachHold($("logo1"));attachHold($("logo2"));

function openVault(){
 if(hunt<1){hunt=1;gateVault=true;setS("ghunt","1");if(tok)advanceHunt(1)}
 syncBadges();
 $("vault").classList.add("open");
 const c=$("vaultCard");c.classList.remove("glitch");void c.offsetWidth;c.classList.add("glitch");
}
$("hintBtn").onclick=()=>{$("hintTxt").style.display="block"};
$("closeVault").onclick=()=>$("vault").classList.remove("open");
$("vSecretBtn").onclick=()=>{$("vault").classList.remove("open");openSec()};

// Tap version 7 times -> Phantom panel
let vTaps=0,vLast=0;
function tapVer(){
 if(phantom){openDev();return}
 const now=Date.now();
 if(now-vLast>2600)vTaps=0;
 vLast=now;vTaps++;
 if(vTaps>=4&&vTaps<7)toast((7-vTaps)+" taps left to become a Phantom",1200);
 if(vTaps>=7){
  phantom=true;setS("gph","1");syncBadges();
  toast("You are now a Phantom.",2800);
  openDev();
 }
}
$("ver1").onclick=tapVer;$("ver2").onclick=tapVer;

function fmtUp(sec){
 const h=Math.floor(sec/3600),m=Math.floor((sec%3600)/60),s=sec%60;
 return (h?h+"h ":"")+m+"m "+s+"s";
}
async function loadSys(){
 try{
  const r=await fetch("/sys",{cache:"no-store"});
  if(!r.ok)throw 0;
  const[ver,up,ram,dev,j,seats,u,slots,pu]=(await r.text()).trim().split(" ");
  $("dVer").textContent=ver;
  $("dUp").textContent=fmtUp(+up);
  $("dRam").textContent=(+ram/1024).toFixed(1)+" KB ("+ram+" B)";
  $("dDev").textContent=dev+" Wi-Fi";
  $("dSeats").textContent=j+" / "+seats;
  $("dSlots").textContent=u+"/"+slots+" msgs · "+pu+" polls";
 }catch(e){$("dUp").textContent="offline"}
}
async function openDev(){
 if(phantom&&hunt===2&&tok)await advanceHunt(3);
 syncBadges();
 $("dev").classList.add("open");loadSys();
 clearInterval(devTimer);devTimer=setInterval(loadSys,2000);
}
function closeDev(){$("dev").classList.remove("open");clearInterval(devTimer)}
$("refDev").onclick=loadSys;$("closeDev").onclick=closeDev;
$("openSec").onclick=()=>{closeDev();openSec()};

// V2 Secret Mini-game & Themes
let gTimer=null,gSpawn=null,gScore=0,gLeft=0;
function openSec(){
 $("gBest").textContent=bestScore;$("v2sec").classList.add("open");
}
function stopGame(){
 clearInterval(gTimer);clearInterval(gSpawn);$("arena").textContent="";
}
$("closeSec").onclick=()=>{stopGame();$("v2sec").classList.remove("open")};
$("themeBtns").onclick=e=>{if(e.target.dataset.th!==undefined)applyTheme(e.target.dataset.th)};
$("gStart").onclick=()=>{
 stopGame();gScore=0;gLeft=15;$("gScore").textContent="0";$("gTime").textContent="15s";
 const ar=$("arena");
 const spawn=()=>{
  if(gLeft<=0)return;
  const g=document.createElement("div");g.className="target";
  g.innerHTML='<svg viewBox="0 0 64 64"><path fill="var(--hot)" d="M32 4C18 4 10 15 10 29v31l8-7 7 7 7-7 7 7 7-7 8 7V29C54 15 46 4 32 4z"/><path fill="var(--bg)" d="M18 24l11 5-2 6-8-3zM46 24l-11 5 2 6 8-3z"/></svg>';
  const w=Math.max(40,ar.clientWidth-44),h=Math.max(40,ar.clientHeight-44);
  g.style.left=Math.floor(Math.random()*w)+"px";g.style.top=Math.floor(Math.random()*h)+"px";
  const hit=ev=>{
   ev.stopPropagation();if(g.dataset.hit)return;g.dataset.hit="1";
   gScore++;$("gScore").textContent=gScore;
   if(gScore>bestScore){bestScore=gScore;setS("gbest",String(bestScore));$("gBest").textContent=bestScore}
   g.style.transform="scale(1.3)";setTimeout(()=>g.remove(),90);
  };
  g.addEventListener("pointerdown",hit);if(!window.PointerEvent)g.onclick=hit;
  ar.append(g);setTimeout(()=>{if(g.parentNode)g.remove()},1150);
 };
 spawn();gSpawn=setInterval(spawn,650);
 gTimer=setInterval(()=>{
  gLeft--;$("gTime").textContent=gLeft+"s";
  if(gLeft<=0){stopGame();toast("Arcade score: "+gScore)}
 },1000);
};

// Gate mode toggle
function setGateMode(m){
 gateMode=m;const priv=m==="private";
 $("mGlob").classList.toggle("on",!priv);$("mPriv").classList.toggle("on",priv);
 $("gNote").style.display=priv?"none":"block";
 $("pBox").style.display=priv?"flex":"none";
 $("code").style.display=priv?"block":"none";
 $("goBtn").textContent=priv?"Enter Private Room":"Join Global Chat";
 $("err").textContent="";
}
$("mGlob").onclick=()=>setGateMode("global");
$("mPriv").onclick=()=>setGateMode("private");

function updateRoomUI(){
 const pub=curRoom===GLOBAL;
 $("banner").className=pub?"pub":"priv";
 $("bTxt").textContent=pub?"PUBLIC · Anyone here can read this (local Wi-Fi only)":"🔒 PRIVATE · Encrypted room ("+curRoom.slice(0,4)+")";
 $("swRoom").textContent=pub?"Private Room":"Global (Public)";
 $("txt").placeholder=pub?"Say something in Global (/boo, /blackout)":"Whisper in private room…";
}

function sysMsg(text,keeper=false){
 const d=document.createElement("div");
 d.className="m sys"+(keeper?" keeper":"");
 d.textContent=text;
 $("log").append(d);$("log").scrollTop=$("log").scrollHeight;
}

function showMsg(id,s){
 const m=unpack(s),d=document.createElement("div"),who=document.createElement("small"),t=document.createElement("div");
 let hue=0;if(m)for(const c of String(m.n))hue=(hue*31+c.charCodeAt(0))%360;
 d.className="m"+(!m?" bad":m.n===nick?" me":"");d.dataset.id=id;
 d.style.setProperty("--c",m?`hsl(${hue} 100% 70%)`:"#666");
 who.textContent=m?(m.n+(m.b?" 👻":"")):"unknown";
 t.textContent=m?m.t:"🔒 locked with a different phrase";
 d.append(who,t);$("log").append(d);
}

function fmtLeft(s){const m=Math.floor(s/60),r=s%60;return m?(m+"m "+r+"s"):(r+"s")}

function syncPolls(pLines){
 const log=$("log"),seen=new Set();
 for(const pl of pLines){
  const p=pl.split(" "),pid=+p[1],optCount=+p[2],rem=+p[3],myVote=+p[4],counts=p[5].split(",").map(Number),data=p[6];
  seen.add(String(pid));
  const dec=unpack(data);
  let card=log.querySelector('.poll[data-pid="'+pid+'"]');
  if(!dec){
   if(!card){
    card=document.createElement("div");card.className="poll bad";card.dataset.pid=pid;
    log.append(card);
   }
   card.textContent="🔒 locked Ghost Poll ("+fmtLeft(rem)+" left)";
   continue;
  }
  const total=counts.slice(0,optCount).reduce((a,b)=>a+b,0);
  if(!card){
   card=document.createElement("div");card.className="poll";card.dataset.pid=pid;
   const hdr=document.createElement("div");hdr.className="phdr";
   const q=document.createElement("div");q.className="pq";q.textContent=dec.q;
   card.append(hdr,q);
   for(let i=0;i<optCount;i++){
    const btn=document.createElement("button");btn.type="button";btn.className="popt";
    const fill=document.createElement("div");fill.className="pfill";
    const lbl=document.createElement("span");lbl.textContent=dec.o[i]||("Option "+(i+1));
    const cnt=document.createElement("span");cnt.className="pcnt";
    btn.append(fill,lbl,cnt);
    btn.onclick=()=>castVote(pid,i);
    card.append(btn);
   }
   log.append(card);
  }
  const hdr=card.firstChild;
  hdr.innerHTML='<span>👻 POLL by '+(dec.n||"ghost").replace(/[<>&]/g,"")+'</span><span>'+total+' vote'+(total===1?'':'s')+' · '+fmtLeft(rem)+'</span>';
  const btns=card.querySelectorAll(".popt");
  btns.forEach((b,i)=>{
   const c=counts[i]||0,pct=total?Math.round(c*100/total):0;
   b.querySelector(".pfill").style.width=pct+"%";
   b.querySelector(".pcnt").textContent=c+" ("+pct+"%)";
   b.disabled=myVote>0;
   b.classList.toggle("picked",myVote===i+1);
  });
 }
 for(const c of [...log.querySelectorAll(".poll")])if(!seen.has(c.dataset.pid))c.remove();
}

async function castVote(pid,opt){
 try{
  const r=await fetch("/vote?k="+tok+"&p="+pid+"&v="+opt,{method:"POST"});
  if(r.status===409)toast("One vote per seat — already voted");
  poll();
 }catch(e){toast("Vote failed, try again")}
}

function playBoo(label="BOO!"){
 const b=$("booFx");b.querySelector("span").textContent=label;
 b.classList.remove("fly");void b.offsetWidth;b.classList.add("fly");
 clearTimeout(booTimer);booTimer=setTimeout(()=>b.classList.remove("fly"),2700);
}
function playBlackout(ms=5000){
 const b=$("blackout");b.classList.add("on");
 clearTimeout(boTimer);boTimer=setTimeout(()=>b.classList.remove("on"),ms);
}
$("blackout").onclick=()=>{$("blackout").classList.remove("on");clearTimeout(boTimer)};

async function poll(){
 if(busy)return;busy=true;
 try{
  const r=await fetch("/m?since="+last+"&r="+curRoom+"&k="+tok,{cache:"no-store"});
  if(r.status===401){
   tok="";try{sessionStorage.removeItem("gk");sessionStorage.removeItem("ghunt");sessionStorage.removeItem("gph")}catch(e){}
   if(!boot){clearInterval(pollTimer);$("chat").style.display="none";$("gate").style.display="flex";$("err").textContent="Session expired — please enter again.";busy=false;return}
   location.reload();return;
  }
  if(!r.ok)throw 0;
  const lines=(await r.text()).trim().split("\n");
  const h=lines.shift().split(" ");
  const b=h[1],first=+h[2],slots=+h[4],used=+h[5],fx=+h[6],fxT=+h[7],fxRem=+h[8],bh=+h[10],idsStr=h[11];
  if(bh>hunt){hunt=bh;setS("ghunt",String(hunt));syncBadges()}
  if(b!==boot){
   $("log").textContent="";const fresh=!boot;boot=b;last=0;
   if(lastFxId<0)lastFxId=fxRem>500?fx-1:fx;
   if(!fresh){busy=false;return poll()}
  }
  if(lastFxId<0)lastFxId=fxRem>500?fx-1:fx;
  if(fx>lastFxId){
   lastFxId=fx;
   if(fxT===1&&fxRem>0)playBoo("BOO!");
   else if(fxT===2&&fxRem>0)playBlackout(Math.max(3000,Math.min(5000,fxRem)));
  }
  const log=$("log"),stick=log.scrollHeight-log.scrollTop-log.clientHeight<70;
  const mLines=[],pLines=[];
  for(const l of lines){
   if(l.startsWith("M "))mLines.push(l);
   else if(l.startsWith("P "))pLines.push(l);
  }
  for(const l of mLines){const p=l.split(" "),id=+p[1];if(id>last){showMsg(id,p[2]);last=id}}
  const alive=new Set(idsStr&&idsStr!=="-"?idsStr.split(",").filter(Boolean):[]);
  for(const d of [...log.querySelectorAll(".m[data-id]")]){
   if(!alive.has(d.dataset.id))d.remove();
   else d.classList.toggle("dying",used>=slots&&+d.dataset.id<first+4);
  }
  syncPolls(pLines);
  if(stick)log.scrollTop=log.scrollHeight;
  $("fuse").innerHTML=Array.from({length:slots},(_,i)=>`<i class="${i<used?"on":""}"></i>`).join("");
  $("fuse").className=used>=slots-4?"full":"";
  $("st").textContent=used+"/"+slots+" RAM";
 }catch(e){$("st").textContent="signal lost"}
 busy=false;
}

function enterChat(){
 $("gate").style.display="none";$("chat").style.display="flex";
 updateRoomUI();syncBadges();poll();
 clearInterval(pollTimer);pollTimer=setInterval(poll,1500);
}

$("gate").onsubmit=async e=>{
 e.preventDefault();$("err").textContent="";
 const n=$("nick").value.trim()||"ghost",privKey=$("key").value;
 if(gateMode==="private"&&privKey.length<8){$("err").textContent="Private phrase must be at least 8 characters.";return}
 if(gateMode==="global"){
  try{
   const oldTok=tok;
   const r=await fetch("/join?mode=global&k="+tok,{method:"POST"});
   if(!r.ok){$("err").textContent="Could not join Global chat. Check Wi-Fi.";return}
   tok=(await r.text()).trim();setS("gk",tok);
   if(oldTok&&oldTok!==tok){hunt=gateVault?1:0;phantom=false;setS("ghunt",String(hunt));setS("gph","0");syncBadges()}
  }catch(x){$("err").textContent="No signal. Check the Wi-Fi.";return}
  ek=null;mk=null;curRoom=GLOBAL;
 }else{
  try{
   const oldTok=tok,rTag=roomIdOf(privKey);
   const r=await fetch("/join?mode=private&r="+rTag+"&k="+tok,{method:"POST",headers:{"Content-Type":"text/plain"},body:$("code").value.trim().toUpperCase()});
   if(r.status===429){$("err").textContent="Please wait a second and try again.";return}
   if(!r.ok){$("err").textContent="Invite not accepted. Ask a member for a new code.";return}
   tok=(await r.text()).trim();setS("gk",tok);
   if(oldTok&&oldTok!==tok){hunt=gateVault?1:0;phantom=false;setS("ghunt",String(hunt));setS("gph","0");syncBadges()}
  }catch(x){$("err").textContent="No signal. Check the Wi-Fi.";return}
  deriveRoom(privKey);$("key").value="";
 }
 if(hunt>=1)await advanceHunt(1);
 nick=n;enterChat();
};

$("inv").onclick=async()=>{
 const r=await fetch("/new?k="+tok);
 $("inv").textContent=r.ok?"Code "+await r.text():"Failed";
};

// Switch rooms inside chat
$("swRoom").onclick=()=>{
 if(curRoom===GLOBAL){$("rErr").textContent="";$("swKey").value="";$("swCode").value="";$("swCode").style.display="none";$("roomBox").classList.add("open")}
 else switchRoom(GLOBAL);
};
$("cancelRoom").onclick=()=>$("roomBox").classList.remove("open");
$("goGlob").onclick=()=>{$("roomBox").classList.remove("open");switchRoom(GLOBAL)};
$("roomForm").onsubmit=async e=>{
 e.preventDefault();$("rErr").textContent="";
 const k=$("swKey").value;
 if(k.length<8){$("rErr").textContent="Phrase must be at least 8 characters.";return}
 try{
  const rTag=roomIdOf(k);
  const r=await fetch("/join?mode=private&r="+rTag+"&k="+tok,{method:"POST",headers:{"Content-Type":"text/plain"},body:$("swCode").value.trim().toUpperCase()});
  if(r.status===429){$("rErr").textContent="Please wait a second and try again.";return}
  if(!r.ok){$("swCode").style.display="block";$("rErr").textContent="Room already exists — enter an invite code from a member.";return}
  tok=await r.text();setS("gk",tok);
 }catch(x){$("rErr").textContent="No signal. Check the Wi-Fi.";return}
 deriveRoom(k);$("swKey").value="";$("swCode").value="";$("swCode").style.display="none";$("roomBox").classList.remove("open");
 switchRoom(curRoom);
};
function switchRoom(r){
 curRoom=r;if(r===GLOBAL){ek=null;mk=null}
 last=0;$("log").textContent="";updateRoomUI();poll();
}

// Ghost Poll Composer
function resetPollForm(){
 $("pq").value="";$("pErr").textContent="";
 const box=$("popts");box.textContent="";
 addOptField();addOptField();
}
function addOptField(){
 const box=$("popts"),n=box.children.length;
 if(n>=4)return;
 const row=document.createElement("div");row.className="optrow";
 const inp=document.createElement("input");inp.placeholder="Option "+(n+1);inp.maxLength=36;inp.autocomplete="off";
 row.append(inp);
 if(n>=2){
  const rm=document.createElement("button");rm.type="button";rm.className="ghost sm";rm.textContent="×";
  rm.onclick=()=>{row.remove();$("addOpt").style.display="inline-block"};
  row.append(rm);
 }
 box.append(row);
 $("addOpt").style.display=box.children.length>=4?"none":"inline-block";
}
$("pollBtn").onclick=()=>{resetPollForm();$("pollBox").classList.add("open")};
$("addOpt").onclick=addOptField;
$("cancelPoll").onclick=()=>$("pollBox").classList.remove("open");
$("pollForm").onsubmit=async e=>{
 e.preventDefault();$("pErr").textContent="";
 const q=$("pq").value.trim(),opts=[...$("popts").querySelectorAll("input")].map(i=>i.value.trim()).filter(Boolean);
 if(!q){$("pErr").textContent="Enter a question.";return}
 if(opts.length<2||opts.length>4){$("pErr").textContent="Add 2 to 4 options.";return}
 const s=pack({n:nick,q,o:opts});
 if(s.length>512){$("pErr").textContent="Poll too long — shorten question or options.";return}
 try{
  const r=await fetch("/poll?k="+tok+"&r="+curRoom+"&o="+opts.length,{method:"POST",headers:{"Content-Type":"text/plain"},body:s});
  if(!r.ok)throw 0;$("pollBox").classList.remove("open");poll();
 }catch(x){$("pErr").textContent="Could not drop poll, try again."}
};

async function sendFx(t){
 try{
  const r=await fetch("/fx?k="+tok+"&r="+curRoom+"&t="+t,{method:"POST"});
  if(r.status===429){const w=await r.text();sysMsg("⏳ Blackout cooling down — wait "+(w||"a few")+"s.");return}
  if(r.ok){$("txt").value="";poll()}
 }catch(e){$("st").textContent="signal lost"}
}

$("bar").onsubmit=async e=>{
 e.preventDefault();const t=$("txt").value.trim();if(!t)return;
 const lc=t.toLowerCase();
 if(lc==="/boo"||lc==="/blackout"){
  if(curRoom!==GLOBAL){sysMsg("Switch to Global chat to use "+lc+" with everyone on the board.");$("txt").value="";return}
  sendFx(lc.slice(1));return;
 }
 if(lc==="/help"){
  sysMsg("Commands in Global: /boo (fly a ghost), /blackout (5s darkness), /help. Tap 👻 to launch a Ghost Poll.");
  $("txt").value="";return;
 }
 if(curRoom===GLOBAL&&lc==="cipher"){
  $("txt").value="";
  if(hunt<1){
   sysMsg("🔒 The Vault sleeps. Awaken the first chamber before speaking that word.");
   return;
  }
  if(hunt>=2){
   sysMsg("🔮 Clue II already unlocked — tap v2.0 7 times to enter Phantom Mode.");
   return;
  }
  if(await advanceHunt(2,"cipher")){
   sysMsg("🔮 CLUE II UNLOCKED: The Vault recognized 'CIPHER'. Tap the version number (v2.0) 7 times to wake Phantom Mode—inside the Phantom Panel hides the Relic Word. Speak it in Global chat to claim the Ghost Keeper badge!");
  }
  return;
 }
 if(curRoom===GLOBAL&&lc==="afterglow"){
  $("txt").value="";
  if(hunt<3){
   sysMsg("🔒 You haven't completed the treasure chain yet (Vault → Clue II → Phantom Panel). Follow the clues in order!");
   return;
  }
  if(hunt>=4){
   sysMsg("👻 You already hold the Ghost Keeper badge!");
   return;
  }
  if(await advanceHunt(4,"afterglow")){
   sysMsg("🏅 GHOST KEEPER AWARDED: You solved the GHOSTNET V2 Vault Hunt! Your messages now carry the 👻 Keeper mark, and the V2 Secret Arcade is unlocked in the Vault & Phantom Panel.",true);
   playBoo("KEEPER!");
  }
  return;
 }
 const msg={n:nick,t};if(hunt>=4)msg.b=1;
 const s=pack(msg);
 if(s.length>640){$("st").textContent="too long, shorten it";return}
 try{
  const r=await fetch("/s?k="+tok+"&r="+curRoom,{method:"POST",headers:{"Content-Type":"text/plain"},body:s});
  if(!r.ok)throw 0;$("txt").value="";poll();
 }catch(x){$("st").textContent="not sent, try again"}
};
</script></body></html>)HTML";


int memberSeat() {
  uint32_t k = strtoul(server.arg("k").c_str(), nullptr, 16);
  for (int i = 0; i < SEATS; i++) {
    if (k && members[i] == k) {
      seatSeen[i] = millis();
      return i;
    }
  }
  server.send(401, "text/plain", "no");
  return -1;
}

bool validRoom(const String& r) {
  if (r.length() != 8) return false;
  for (unsigned i = 0; i < 8; i++) if (!isalnum((unsigned char)r[i])) return false;
  return true;
}

bool validB64(const String& body) {
  for (unsigned i = 0; i < body.length(); i++) {
    char c = body[i];
    if (!isalnum((unsigned char)c) && c != '+' && c != '/' && c != '=') return false;
  }
  return true;
}

int findPrivRoom(const String& r) {
  for (int i = 0; i < SEATS; i++)
    if (privRooms[i].membersMask && r == privRooms[i].room) return i;
  return -1;
}

int allocSeat() {
  if (joined < SEATS) return joined++;
  int seat = 0;                                 // recycle least-recently-active seat
  for (int i = 1; i < SEATS; i++)
    if ((int32_t)(seatSeen[i] - seatSeen[seat]) < 0) seat = i;
  huntStep[seat] = 0;
  for (int p = 0; p < MAX_POLLS; p++) polls[p].votes[seat] = 0;
  for (int i = 0; i < SEATS; i++) {
    privRooms[i].membersMask &= ~(1U << seat);
    if (privRooms[i].membersMask == 0) memset(&privRooms[i], 0, sizeof(PrivRoom));
  }
  return seat;
}

void handleJoin() {
  bool isGlobal = (server.arg("mode") == "global");
  uint32_t curK = strtoul(server.arg("k").c_str(), nullptr, 16);
  int existingSeat = -1;
  if (curK) {
    for (int i = 0; i < SEATS; i++) {
      if (members[i] == curK) { existingSeat = i; seatSeen[i] = millis(); break; }
    }
  }
  if (isGlobal) {
    int seat = existingSeat >= 0 ? existingSeat : allocSeat();
    if (existingSeat < 0) {
      members[seat] = RANDOM_REG32 | 1;
      seatSeen[seat] = millis();
    }
    server.send(200, "text/plain", String(members[seat], HEX));
    return;
  }

  const String room = server.arg("r");
  if (!validRoom(room) || room == "GLOBAL00") { server.send(400, "text/plain", "bad room"); return; }
  int prIdx = findPrivRoom(room);
  uint32_t code = strtoul(server.arg("plain").c_str(), nullptr, 16);
  int invIdx = -1;
  for (int i = 0; i < SEATS; i++)
    if (code && invites[i] == code) { invIdx = i; break; }

  bool ok = (prIdx < 0) || (invIdx >= 0) || (existingSeat >= 0 && (privRooms[prIdx].membersMask & (1U << existingSeat)));
  if (!ok) {
    static uint32_t lastFail = 0;               // slows down invite code guessing
    if (millis() - lastFail < 1000) { server.send(429, "text/plain", "wait"); return; }
    lastFail = millis();
    server.send(403, "text/plain", "no");
    return;
  }
  if (invIdx >= 0) invites[invIdx] = 0;         // single use

  int seat = existingSeat >= 0 ? existingSeat : allocSeat();
  if (existingSeat < 0) {
    members[seat] = RANDOM_REG32 | 1;
    seatSeen[seat] = millis();
  }
  if (prIdx < 0) {
    prIdx = 0;
    for (int i = 0; i < SEATS; i++) {
      if (privRooms[i].membersMask == 0) { prIdx = i; break; }
      if ((int32_t)(privRooms[i].at - privRooms[prIdx].at) < 0) prIdx = i;
    }
    memset(&privRooms[prIdx], 0, sizeof(PrivRoom));
    memcpy(privRooms[prIdx].room, room.c_str(), 8);
  }
  privRooms[prIdx].membersMask |= (1U << seat);
  privRooms[prIdx].at = millis();
  server.send(200, "text/plain", String(members[seat], HEX));
}

void handleInvite() {
  if (memberSeat() < 0) return;
  uint32_t code = (RANDOM_REG32 & 0xFFFFFF) | 0x100000;
  invites[made++ % SEATS] = code;
  String out = String(code, HEX);
  out.toUpperCase();
  server.send(200, "text/plain", out);
}

void wipe() {
  memset(members, 0, sizeof(members));
  memset(invites, 0, sizeof(invites));
  memset(seatSeen, 0, sizeof(seatSeen));
  memset(privRooms, 0, sizeof(privRooms));
  memset(huntStep, 0, sizeof(huntStep));
  joined = made = 0;
  memset(box, 0, sizeof(box));
  memset(polls, 0, sizeof(polls));
  fxId = fxAt = lastBoo = lastBlackout = 0;
  fxType = 0;
  booUsed = blackoutUsed = false;
  bootId = RANDOM_REG32 | 1;                    // tells every screen to clear too
  nextId = 1;
  nextPollId = 1;
}

void expire() {
  uint32_t now = millis();
  for (int i = 0; i < SLOTS; i++)
    if (box[i].id && now - box[i].at > LIFE_MS) memset(&box[i], 0, sizeof(Msg));
  for (int i = 0; i < MAX_POLLS; i++)
    if (polls[i].id && now - polls[i].at > POLL_LIFE_MS) memset(&polls[i], 0, sizeof(Poll));
  if (fxType == 1 && now - fxAt > BOO_LIFE_MS) fxType = 0;
  if (fxType == 2 && now - fxAt > BLACKOUT_LIFE_MS) fxType = 0;
}

void handleList() {
  int seat = memberSeat();
  if (seat < 0) return;
  expire();
  const String room = server.arg("r");
  if (!validRoom(room)) { server.send(400, "text/plain", "bad room"); return; }
  uint32_t since = strtoul(server.arg("since").c_str(), nullptr, 10);

  uint32_t first = nextId;
  int used = 0;
  for (int i = 0; i < SLOTS; i++) {
    if (box[i].id) {
      used++;
      if (box[i].id < first) first = box[i].id;
    }
  }

  uint32_t now = millis(), fxRem = 0, coolSec = 0;
  if (fxType == 1 && now - fxAt < BOO_LIFE_MS) fxRem = BOO_LIFE_MS - (now - fxAt);
  else if (fxType == 2 && now - fxAt < BLACKOUT_LIFE_MS) fxRem = BLACKOUT_LIFE_MS - (now - fxAt);
  if (blackoutUsed && now - lastBlackout < BLACKOUT_COOL_MS)
    coolSec = (BLACKOUT_COOL_MS - (now - lastBlackout) + 999UL) / 1000UL;

  server.setContentLength(CONTENT_LENGTH_UNKNOWN);
  server.send(200, "text/plain", "");

  char buf[112];
  snprintf(buf, sizeof(buf), "H %u %u %u %d %d %u %u %u %u %u ",
           bootId, first, nextId - 1, SLOTS, used, fxId, fxType, fxRem, coolSec, huntStep[seat]);
  server.sendContent(buf);

  bool anyId = false;
  for (uint32_t id = first; id < nextId; id++) {
    Msg& m = box[id % SLOTS];
    if (m.id != id || room != m.room) continue;
    snprintf(buf, sizeof(buf), "%s%u", anyId ? "," : "", id);
    server.sendContent(buf);
    anyId = true;
  }
  server.sendContent(anyId ? "\n" : "-\n");

  for (uint32_t id = first; id < nextId; id++) {
    Msg& m = box[id % SLOTS];
    if (m.id != id || id <= since || room != m.room) continue;
    snprintf(buf, sizeof(buf), "M %u ", id);
    server.sendContent(buf);
    server.sendContent(m.data);
    server.sendContent("\n");
  }

  uint32_t startP = nextPollId > MAX_POLLS ? nextPollId - MAX_POLLS : 1;
  for (uint32_t pid = startP; pid < nextPollId; pid++) {
    Poll& p = polls[pid % MAX_POLLS];
    if (p.id != pid || room != p.room) continue;
    uint32_t elapsed = now - p.at;
    uint32_t remSec = elapsed < POLL_LIFE_MS ? (POLL_LIFE_MS - elapsed + 999UL) / 1000UL : 0;
    if (remSec == 0) continue;
    snprintf(buf, sizeof(buf), "P %u %u %u %u %u,%u,%u,%u ",
             p.id, p.optCount, remSec, p.votes[seat],
             p.counts[0], p.counts[1], p.counts[2], p.counts[3]);
    server.sendContent(buf);
    server.sendContent(p.data);
    server.sendContent("\n");
  }
  server.sendContent("");
}

void handleSend() {
  if (memberSeat() < 0) return;
  const String room = server.arg("r");
  if (!validRoom(room)) { server.send(400, "text/plain", "bad room"); return; }
  const String& body = server.arg("plain");
  size_t minLen = (room == "GLOBAL00") ? 12 : 40;
  if (body.length() < minLen || body.length() > MAXLEN) { server.send(400, "text/plain", "bad size"); return; }
  if (!validB64(body)) { server.send(400, "text/plain", "bad data"); return; }

  Msg& m = box[nextId % SLOTS];                 // overwrites the oldest
  memset(&m, 0, sizeof(Msg));
  m.id = nextId++;
  m.at = millis();
  memcpy(m.room, room.c_str(), 8);
  memcpy(m.data, body.c_str(), body.length());
  server.send(200, "text/plain", "ok");
}

void handlePollCreate() {
  if (memberSeat() < 0) return;
  expire();
  const String room = server.arg("r");
  if (!validRoom(room)) { server.send(400, "text/plain", "bad room"); return; }
  int optCount = server.arg("o").toInt();
  if (optCount < 2 || optCount > 4) { server.send(400, "text/plain", "bad opts"); return; }
  const String& body = server.arg("plain");
  size_t minLen = (room == "GLOBAL00") ? 12 : 40;
  if (body.length() < minLen || body.length() > POLL_MAXLEN) { server.send(400, "text/plain", "bad size"); return; }
  if (!validB64(body)) { server.send(400, "text/plain", "bad data"); return; }

  Poll& p = polls[nextPollId % MAX_POLLS];
  memset(&p, 0, sizeof(Poll));
  p.id = nextPollId++;
  p.at = millis();
  memcpy(p.room, room.c_str(), 8);
  p.optCount = (uint8_t)optCount;
  memcpy(p.data, body.c_str(), body.length());
  server.send(200, "text/plain", String(p.id));
}

void handleVote() {
  int seat = memberSeat();
  if (seat < 0) return;
  expire();
  uint32_t pid = strtoul(server.arg("p").c_str(), nullptr, 10);
  int opt = server.arg("v").toInt();
  Poll& p = polls[pid % MAX_POLLS];
  if (!pid || p.id != pid) { server.send(404, "text/plain", "gone"); return; }
  if (opt < 0 || opt >= (int)p.optCount) { server.send(400, "text/plain", "bad opt"); return; }
  if (p.votes[seat] != 0) { server.send(409, "text/plain", "voted"); return; }
  p.votes[seat] = (uint8_t)(opt + 1);
  p.counts[opt]++;
  server.send(200, "text/plain", "ok");
}

void handleFx() {
  if (memberSeat() < 0) return;
  const String room = server.arg("r");
  if (room != "GLOBAL00") { server.send(400, "text/plain", "global only"); return; }
  const String t = server.arg("t");
  uint32_t now = millis();
  if (t == "boo") {
    if (booUsed && now - lastBoo < BOO_COOL_MS) { server.send(429, "text/plain", "wait"); return; }
    fxId++; fxType = 1; fxAt = now; lastBoo = now; booUsed = true;
    server.send(200, "text/plain", "ok");
  } else if (t == "blackout") {
    if (blackoutUsed && now - lastBlackout < BLACKOUT_COOL_MS) {
      uint32_t rem = (BLACKOUT_COOL_MS - (now - lastBlackout) + 999UL) / 1000UL;
      server.send(429, "text/plain", String(rem));
      return;
    }
    fxId++; fxType = 2; fxAt = now; lastBlackout = now; blackoutUsed = true;
    server.send(200, "text/plain", "ok");
  } else {
    server.send(400, "text/plain", "bad fx");
  }
}

void handleSys() {
  expire();
  int used = 0, pused = 0;
  for (int i = 0; i < SLOTS; i++) if (box[i].id) used++;
  for (int i = 0; i < MAX_POLLS; i++) if (polls[i].id) pused++;
  char buf[128];
  snprintf(buf, sizeof(buf), "%s %lu %u %u %d %d %d %d %d",
           FW_VER,
           (unsigned long)(millis() / 1000UL),
           (unsigned)ESP.getFreeHeap(),
           (unsigned)WiFi.softAPgetStationNum(),
           joined, SEATS, used, SLOTS, pused);
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "text/plain", buf);
}

void handleHunt() {
  int seat = memberSeat();
  if (seat < 0) return;
  int step = server.arg("step").toInt();
  String w = server.arg("w");
  w.toLowerCase();
  bool ok = false;
  if (step == 1 && huntStep[seat] == 0) {
    huntStep[seat] = 1; ok = true;
  } else if (step == 2 && huntStep[seat] == 1 && w == "cipher") {
    huntStep[seat] = 2; ok = true;
  } else if (step == 3 && huntStep[seat] == 2) {
    huntStep[seat] = 3; ok = true;
  } else if (step == 4 && huntStep[seat] == 3 && w == "afterglow") {
    huntStep[seat] = 4; ok = true;
  } else if (step >= 1 && step <= 4 && huntStep[seat] >= step) {
    ok = true;
  }
  if (!ok) { server.send(403, "text/plain", "locked"); return; }
  server.send(200, "text/plain", String(huntStep[seat]));
}

void sendPage() {                               // flow-controlled 512B chunks so lwIP never drops bytes
  size_t len = strlen_P(PAGE);
  server.sendHeader("Cache-Control", "no-store");
  server.setContentLength(len);
  server.send(200, "text/html; charset=utf-8", "");
  WiFiClient client = server.client();
  char buf[512];
  uint32_t lastOk = millis();
  for (size_t at = 0; at < len && client.connected(); ) {
    size_t chunk = len - at;
    if (chunk > sizeof(buf)) chunk = sizeof(buf);
    memcpy_P(buf, PAGE + at, chunk);
    size_t sent = client.write((const uint8_t*)buf, chunk);
    if (sent > 0) {
      at += sent;
      lastOk = millis();
      delay(2);
    } else {
      if (millis() - lastOk > 4000) break;
      delay(5);
    }
    yield();
  }
}

void setup() {
  pinMode(0, INPUT_PULLUP);                     // FLASH button
  WiFi.persistent(false);                       // don't write Wi-Fi settings to flash
  WiFi.mode(WIFI_AP);
  WiFi.softAP(SSID_NAME, WIFI_PASS, 6, false, 8);
  wipe();
  dns.start(53, "*", WiFi.softAPIP());          // any address opens the chat
  server.on("/", sendPage);
  server.on("/join", HTTP_POST, handleJoin);
  server.on("/new", handleInvite);
  server.on("/m", HTTP_GET, handleList);
  server.on("/s", HTTP_POST, handleSend);
  server.on("/poll", HTTP_POST, handlePollCreate);
  server.on("/vote", HTTP_POST, handleVote);
  server.on("/fx", HTTP_POST, handleFx);
  server.on("/hunt", HTTP_POST, handleHunt);
  server.on("/sys", HTTP_GET, handleSys);
  server.onNotFound([]() {
    server.sendHeader("Location", "http://192.168.4.1/");
    server.send(302, "text/plain", "");
  });
  server.begin();
}

void loop() {
  dns.processNextRequest();
  server.handleClient();
  static uint32_t tick = 0;
  if (millis() - tick > 10000) { tick = millis(); expire(); }
  if (digitalRead(0) == LOW) { wipe(); delay(500); }
}
