#pragma once
// First-time set-up page, served at /setup without a browser login (captive-portal sheets on
// phones can't show one). Picks a Wi-Fi network, optional admin password and time zone, then
// tries the network live and shows the gateway's new address.

static const char SETUP_PAGE_HTML[] PROGMEM = R"HTML(<!doctype html>
<html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Set up Tempest gateway</title>
<style>
:root{--bg:#f4f5f2;--card:#fff;--ink:#1d2321;--mute:#66706c;--line:#dde1dd;--acc:#1f6f5c;--accink:#fff;--bad:#b3412e;--ok:#2d7d46;--sel:#e7f2ee}
@media (prefers-color-scheme:dark){:root{--bg:#141816;--card:#1d2220;--ink:#e6ebe8;--mute:#93a09a;--line:#2e3532;--acc:#5cc2a4;--accink:#0d1311;--bad:#e2775f;--ok:#6cc488;--sel:#1f302a}}
*{box-sizing:border-box}html{-webkit-text-size-adjust:100%}
body{margin:0;background:var(--bg);color:var(--ink);font:16px/1.45 system-ui,-apple-system,Segoe UI,Roboto,sans-serif}
main{max-width:460px;margin:0 auto;padding:22px 16px 40px}
.brand{display:flex;align-items:center;gap:12px;margin-bottom:18px}
.brand svg{flex:none}
h1{font-size:21px;line-height:1.2;margin:0}
.sub{color:var(--mute);font-size:14px}
.card{background:var(--card);border:1px solid var(--line);border-radius:14px;padding:16px;margin-bottom:14px}
.card h2{font-size:13px;text-transform:uppercase;letter-spacing:.06em;color:var(--mute);margin:0 0 10px;display:flex;justify-content:space-between;align-items:center}
.link{background:none;border:0;color:var(--acc);font:inherit;font-size:14px;padding:4px 0;cursor:pointer;text-transform:none;letter-spacing:0}
.link:disabled{color:var(--mute);cursor:default}
.nets{list-style:none;margin:0 -6px;padding:0;max-height:300px;overflow:auto}
.nets li{display:flex;align-items:center;gap:10px;padding:11px 8px;border-radius:9px;cursor:pointer;user-select:none}
.nets li:hover{background:var(--sel)}
.nets li.on{background:var(--sel);box-shadow:inset 0 0 0 2px var(--acc)}
.nets .nm{flex:1;min-width:0;overflow:hidden;text-overflow:ellipsis;white-space:nowrap}
.nets .lk{color:var(--mute);flex:none}
.empty{color:var(--mute);font-size:14px;padding:10px 2px}
label{display:block;font-size:13px;color:var(--mute);margin:12px 0 4px}
.pw{position:relative}
input,select{width:100%;font:inherit;padding:11px 12px;border:1px solid var(--line);border-radius:9px;background:var(--bg);color:var(--ink)}
input:focus,select:focus{outline:2px solid var(--acc);outline-offset:-1px;border-color:transparent}
.pw input{padding-right:60px}
.pw button{position:absolute;right:6px;top:50%;transform:translateY(-50%);background:none;border:0;color:var(--acc);font:inherit;font-size:14px;padding:6px 8px;cursor:pointer}
.hint{font-size:13px;color:var(--mute);margin-top:5px}
.go{display:block;width:100%;margin-top:4px;padding:14px;border:0;border-radius:11px;background:var(--acc);color:var(--accink);font:600 17px system-ui,-apple-system,Segoe UI,Roboto,sans-serif;cursor:pointer}
.go:disabled{opacity:.45;cursor:default}
.err{color:var(--bad);font-size:14px;margin:10px 0 0;min-height:1em}
.foot{text-align:center;font-size:13px;color:var(--mute);margin-top:18px}
.foot a{color:var(--acc)}
.state{text-align:center;padding:28px 16px}
.state h2{justify-content:center;font-size:20px;color:var(--ink);text-transform:none;letter-spacing:0;margin:14px 0 6px}
.state p{margin:6px 0;color:var(--mute)}
.addr{font:600 19px ui-monospace,SFMono-Regular,Menlo,monospace;color:var(--ink);margin:12px 0 4px;word-break:break-all}
.spin{width:44px;height:44px;margin:0 auto;border:4px solid var(--line);border-top-color:var(--acc);border-radius:50%;animation:s 0.9s linear infinite}
@keyframes s{to{transform:rotate(360deg)}}
.badge{width:56px;height:56px;margin:0 auto;border-radius:50%;display:flex;align-items:center;justify-content:center}
.badge.ok{background:var(--ok)}.badge.bad{background:var(--bad)}
.btn2{display:inline-block;margin-top:14px;padding:11px 18px;border-radius:10px;border:1px solid var(--line);background:var(--card);color:var(--ink);font:inherit;text-decoration:none;cursor:pointer}
.cur{font-size:14px;color:var(--mute);margin:-4px 0 10px}
[hidden]{display:none!important}
.secret{-webkit-text-security:disc}.secret.shown{-webkit-text-security:none}
</style></head><body><main>
<div class="brand">
<svg width="44" height="44" viewBox="0 0 44 44" aria-hidden="true"><rect width="44" height="44" rx="11" fill="var(--acc)"/>
<circle cx="18" cy="18" r="6" fill="#ffd166"/><path d="M14 31h17a6 6 0 0 0 0-12 8 8 0 0 0-15.3 2.6A4.7 4.7 0 0 0 14 31z" fill="#fff"/></svg>
<div><h1>Set up your weather gateway</h1><div class="sub" id="who">&nbsp;</div></div></div>

<div id="form">
<div class="card">
<h2>Wi-Fi network <button type="button" class="link" id="rescan">Refresh</button></h2>
<div class="cur" id="cur" hidden></div>
<ul class="nets" id="nets"><li class="empty">Looking for networks…</li></ul>
<div id="other" hidden><label for="ossid">Network name</label><input id="ossid" autocomplete="off" autocapitalize="none" spellcheck="false" maxlength="32"></div>
<div id="pwrow" hidden><label for="pass">Wi-Fi password</label>
<div class="pw"><input id="pass" class="secret" type="text" autocomplete="off" autocorrect="off" autocapitalize="none" spellcheck="false" data-1p-ignore data-lpignore="true" maxlength="63"><button type="button" data-eye="pass">Show</button></div></div>
<div class="hint">2.4 GHz networks only. Use the same network as your Tempest hub.</div>
</div>

<div class="card" id="admincard">
<h2 id="adminh">Admin password</h2>
<div id="needadmin" hidden><label for="admin">Current admin password</label>
<div class="pw"><input id="admin" class="secret" type="text" autocomplete="off" autocorrect="off" autocapitalize="none" spellcheck="false" data-1p-ignore data-lpignore="true" maxlength="15"><button type="button" data-eye="admin">Show</button></div></div>
<div id="newadmin" hidden><label for="nadmin">New admin password <span style="font-weight:400">(recommended)</span></label>
<div class="pw"><input id="nadmin" class="secret" type="text" autocomplete="off" autocorrect="off" autocapitalize="none" spellcheck="false" data-1p-ignore data-lpignore="true" maxlength="15"><button type="button" data-eye="nadmin">Show</button></div>
<div class="hint">8–15 characters, no spaces. Protects this page, mesh admin and the set-up hotspot. Leave blank to keep <b>password</b>.</div></div>
</div>

<div class="card">
<h2>Time zone</h2>
<select id="tz"></select>
<div class="hint" id="tzhint"></div>
</div>

<button class="go" id="go" disabled>Connect</button>
<p class="err" id="err"></p>
</div>

<div id="busy" class="card state" hidden><div class="spin"></div><h2>Connecting…</h2><p id="busyp"></p></div>

<div id="done" class="card state" hidden>
<div class="badge ok"><svg width="30" height="30" viewBox="0 0 24 24"><path d="M5 12.5l4.2 4.2L19 7" fill="none" stroke="#fff" stroke-width="2.6" stroke-linecap="round" stroke-linejoin="round"/></svg></div>
<h2>You're connected</h2><p id="donep"></p>
<div class="addr" id="addr"></div><p class="hint" id="addr2"></p>
<p style="margin-top:14px">Rejoin <b id="dssid"></b> on this phone, then open that address to finish setting up the Tempest and weather replies.</p>
<p class="hint">The set-up hotspot turns off in about 2 minutes.</p>
</div>

<div id="lost" class="card state" hidden>
<div class="badge bad"><svg width="30" height="30" viewBox="0 0 24 24"><path d="M12 7v6M12 17h.01" fill="none" stroke="#fff" stroke-width="2.6" stroke-linecap="round"/></svg></div>
<h2>Lost touch with the gateway</h2><p>That's normal while it switches networks. Its screen shows how it went: an address means it worked.</p>
<button class="btn2" onclick="location.reload()">Start over</button></div>

<div class="foot" id="foot"><a href="/?full">All settings</a> · log in as <b>admin</b></div>
</main>
<script>
const $=s=>document.querySelector(s);
// time zones: label, POSIX rule, IANA names that map to it
const TZS=[['Eastern (Detroit, New York)','EST5EDT,M3.2.0,M11.1.0','America/New_York America/Detroit America/Toronto America/Indiana/Indianapolis America/Kentucky/Louisville'],
['Central (Chicago)','CST6CDT,M3.2.0,M11.1.0','America/Chicago America/Winnipeg America/Menominee'],
['Mountain (Denver)','MST7MDT,M3.2.0,M11.1.0','America/Denver America/Edmonton America/Boise'],['Arizona (no DST)','MST7','America/Phoenix'],
['Pacific (Los Angeles)','PST8PDT,M3.2.0,M11.1.0','America/Los_Angeles America/Vancouver'],['Alaska','AKST9AKDT,M3.2.0,M11.1.0','America/Anchorage America/Juneau'],
['Hawaii','HST10','Pacific/Honolulu'],['Atlantic (Halifax)','AST4ADT,M3.2.0,M11.1.0','America/Halifax'],['Newfoundland','NST3:30NDT,M3.2.0,M11.1.0','America/St_Johns'],
['UK / Ireland','GMT0BST,M3.5.0/1,M10.5.0','Europe/London Europe/Dublin'],
['Central Europe','CET-1CEST,M3.5.0,M10.5.0/3','Europe/Berlin Europe/Paris Europe/Amsterdam Europe/Brussels Europe/Madrid Europe/Rome Europe/Vienna Europe/Zurich Europe/Stockholm Europe/Oslo Europe/Copenhagen Europe/Prague Europe/Warsaw'],
['Eastern Europe','EET-2EEST,M3.5.0/3,M10.5.0/4','Europe/Helsinki Europe/Athens Europe/Kiev Europe/Kyiv Europe/Bucharest Europe/Sofia'],
['Australia East (Sydney)','AEST-10AEDT,M10.1.0,M4.1.0/3','Australia/Sydney Australia/Melbourne Australia/Hobart Australia/Canberra'],['Australia (Brisbane)','AEST-10','Australia/Brisbane'],
['New Zealand','NZST-12NZDT,M9.5.0,M4.1.0/3','Pacific/Auckland'],['UTC','UTC0','UTC Etc/UTC']];
let info={},sel=null,nets=[],other=false;
// Masked text fields, not password fields: phones otherwise offer to invent and save a "strong
// password" for what is just someone else's Wi-Fi password. Browsers without the masking style
// fall back to real password fields.
const MASK=window.CSS&&CSS.supports('-webkit-text-security','disc');
document.querySelectorAll('.secret').forEach(i=>{if(!MASK)i.type='password'});
document.querySelectorAll('[data-eye]').forEach(b=>b.onclick=()=>{const i=$('#'+b.dataset.eye);
 const show=MASK?!i.classList.contains('shown'):i.type=='password';
 if(MASK)i.classList.toggle('shown',show);else i.type=show?'text':'password';b.textContent=show?'Hide':'Show'});
function bars(r){const n=r>-55?4:r>-67?3:r>-78?2:1;let s='<svg width="20" height="16" viewBox="0 0 20 16" aria-hidden="true">';
 for(let i=0;i<4;i++){const h=4+i*4;s+=`<rect x="${i*5}" y="${16-h}" width="3.4" height="${h}" rx="1" fill="${i<n?'var(--acc)':'var(--line)'}"/>`}return s+'</svg>'}
const LOCK='<svg class="lk" width="14" height="16" viewBox="0 0 14 16" aria-hidden="true"><rect x="1" y="7" width="12" height="8.5" rx="2" fill="currentColor"/><path d="M4 7V5a3 3 0 0 1 6 0v2" fill="none" stroke="currentColor" stroke-width="1.8"/></svg>';
const esc=s=>s.replace(/[&<>"]/g,c=>({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;'}[c]));
function drawNets(scanning){const ul=$('#nets');
 let h=nets.map((n,i)=>`<li data-i="${i}" class="${!other&&sel&&sel.ssid==n.ssid?'on':''}">${bars(n.rssi)}<span class="nm">${esc(n.ssid)}</span>${n.open?'':LOCK}</li>`).join('');
 if(!nets.length)h=`<li class="empty">${scanning?'Looking for networks…':'No networks found. Tap Refresh, or enter one below.'}</li>`;
 h+=`<li data-i="-1" class="${other?'on':''}"><svg width="20" height="16" viewBox="0 0 20 16" aria-hidden="true"><path d="M10 3v10M5 8h10" stroke="var(--acc)" stroke-width="2" stroke-linecap="round"/></svg><span class="nm">Other network…</span></li>`;
 ul.innerHTML=h;ul.querySelectorAll('li[data-i]').forEach(li=>li.onclick=()=>pick(+li.dataset.i))}
function pick(i){other=i<0;sel=other?null:nets[i];$('#other').hidden=!other;$('#pwrow').hidden=!(other||!sel.open);
 drawNets(false);if(other)$('#ossid').focus();else if(!sel.open)$('#pass').focus();check()}
let scanTimer=null;
// fetch that gives up after a few seconds (the radio hops channels while scanning, so a request can stall)
async function getJson(u,ms=4000){const c=new AbortController(),t=setTimeout(()=>c.abort(),ms);
 try{return await (await fetch(u,{signal:c.signal,cache:'no-store'})).json()}finally{clearTimeout(t)}}
function scanBtn(busy){const b=$('#rescan');b.textContent=busy?'Scanning…':'Refresh';b.disabled=busy}
async function scan(refresh){clearTimeout(scanTimer);
 try{const r=await getJson('/api/setup/scan'+(refresh?'?refresh=1':''));
  nets=(r.nets||[]).sort((a,b)=>b.rssi-a.rssi);drawNets(r.scanning);scanBtn(r.scanning);
  if(r.scanning)scanTimer=setTimeout(()=>scan(false),1000)}
 catch(e){scanBtn(true);scanTimer=setTimeout(()=>scan(refresh),1000)}}
$('#rescan').onclick=()=>{scanBtn(true);scan(true)};
function ssid(){return other?$('#ossid').value.trim():(sel?sel.ssid:'')}
function check(){const p=$('#pass').value,na=$('#nadmin').value;let ok=!!ssid();
 if(!$('#pwrow').hidden&&p&&p.length<8)ok=false;if(!$('#needadmin').hidden&&!$('#admin').value)ok=false;
 if(na&&(na.length<8||/\s/.test(na)))ok=false;$('#go').disabled=!ok}
['#ossid','#pass','#admin','#nadmin'].forEach(s=>$(s).addEventListener('input',check));
$('#pass').addEventListener('keydown',e=>{if(e.key=='Enter'&&!$('#go').disabled)$('#go').click()});
function show(id){['form','busy','done','lost'].forEach(x=>$('#'+x).hidden=x!=id);$('#foot').hidden=id!='form'}
$('#go').onclick=async()=>{const body={ssid:ssid(),pass:$('#pwrow').hidden?'':$('#pass').value,admin:$('#admin').value,new_admin:$('#nadmin').value,tz:$('#tz').value};
 $('#err').textContent='';$('#go').disabled=true;
 try{const r=await fetch('/api/setup/connect',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify(body)});const j=await r.json();
  if(!j.ok){$('#err').textContent=j.error||'Something went wrong';check();return}}
 catch(e){$('#err').textContent='Couldn\'t reach the gateway. Are you still on its hotspot?';check();return}
 $('#busyp').textContent='Joining '+body.ssid+'. This takes up to 30 seconds.';show('busy');poll(body.ssid,Date.now())};
async function poll(name,t0){let j=null;
 try{j=await (await fetch('/api/setup/status',{cache:'no-store'})).json()}catch(e){}
 if(j&&j.state=='ok'){$('#addr').textContent='http://'+j.ip;$('#addr2').textContent='or http://'+j.host;$('#dssid').textContent=name;
  $('#donep').textContent='Your gateway joined '+name+'.';show('done');return}
 if(j&&j.state=='fail'){show('form');$('#err').textContent='Couldn\'t join '+name+'. Check the password and that it\'s a 2.4 GHz network.';$('#pass').select();check();return}
 if(!j&&Date.now()-t0>45000){show('lost');return}
 setTimeout(()=>poll(name,t0),1200)}
(async()=>{
 const sz=$('#tz');sz.innerHTML=TZS.map(([l,v])=>`<option value="${v}">${l}</option>`).join('');
 let det='';try{det=Intl.DateTimeFormat().resolvedOptions().timeZone||''}catch(e){}
 try{info=await (await fetch('/api/setup/info')).json()}catch(e){}
 $('#who').textContent=info.node?`${info.node} · v${info.version}`:'Tempest Weather Gateway';
 const hit=TZS.find(t=>t[2].split(' ').includes(det));
 if(hit){sz.value=hit[1];$('#tzhint').textContent='Matched to this phone\'s time zone.'}
 else if(info.tz&&TZS.some(t=>t[1]==info.tz))sz.value=info.tz;
 else if(info.tz){sz.insertAdjacentHTML('afterbegin',`<option value="${esc(info.tz)}">Current: ${esc(info.tz)}</option>`);sz.value=info.tz}
 $('#needadmin').hidden=!info.need_admin;$('#newadmin').hidden=!info.admin_default;
 if(!info.need_admin&&!info.admin_default)$('#admincard').hidden=true;
 if(info.connected&&info.ssid){$('#cur').hidden=false;$('#cur').textContent='Now on '+info.ssid+'. Pick a network to switch.'}
 drawNets(true);scanBtn(true);scan(false);check()})();
</script>
</body></html>)HTML";
