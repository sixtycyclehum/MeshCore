#pragma once
// Single-page web UI for the Tempest/MQTT gateway. Served at "/".

static const char WEB_PAGE_HTML[] PROGMEM = R"HTML(<!doctype html>
<html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Tempest gateway</title>
<style>
:root{--bg:#f4f5f2;--card:#fff;--ink:#1d2321;--mute:#66706c;--line:#dde1dd;--acc:#1f6f5c;--bad:#b3412e;--ok:#2d7d46}
@media (prefers-color-scheme:dark){:root{--bg:#141816;--card:#1d2220;--ink:#e6ebe8;--mute:#93a09a;--line:#2e3532;--acc:#5cc2a4;--bad:#e2775f;--ok:#6cc488}}
*{box-sizing:border-box}body{margin:0;background:var(--bg);color:var(--ink);font:15px/1.45 system-ui,-apple-system,Segoe UI,Roboto,sans-serif}
main{max-width:920px;margin:0 auto;padding:16px}
header{display:flex;flex-wrap:wrap;align-items:baseline;gap:8px 16px;margin:4px 0 16px}
h1{font-size:20px;margin:0}h2{font-size:15px;margin:0 0 10px;text-transform:uppercase;letter-spacing:.06em;color:var(--mute)}
.pill{font-size:12px;padding:2px 8px;border-radius:99px;border:1px solid var(--line);color:var(--mute)}
.pill.ok{color:var(--ok);border-color:var(--ok)}.pill.bad{color:var(--bad);border-color:var(--bad)}
section{background:var(--card);border:1px solid var(--line);border-radius:10px;padding:14px 16px;margin-bottom:14px}
.grid{display:grid;grid-template-columns:repeat(auto-fill,minmax(130px,1fr));gap:10px}
.tile{border:1px solid var(--line);border-radius:8px;padding:8px 10px}
.tile .k{font-size:12px;color:var(--mute)}.tile .v{font-size:22px;font-variant-numeric:tabular-nums}.tile .u{font-size:12px;color:var(--mute);margin-left:3px}
.tile .c{font-size:11px;color:var(--mute)}
table{width:100%;border-collapse:collapse;font-size:14px}th,td{text-align:left;padding:6px 4px;border-bottom:1px solid var(--line);vertical-align:middle}
th{font-size:12px;color:var(--mute);font-weight:600}
.scroll{overflow-x:auto}
label{display:block;font-size:12px;color:var(--mute);margin-bottom:3px}
input,select{width:100%;padding:7px 8px;border:1px solid var(--line);border-radius:6px;background:var(--bg);color:var(--ink);font:inherit}
input[type=checkbox]{width:auto}
.form{display:grid;grid-template-columns:repeat(auto-fill,minmax(200px,1fr));gap:10px 14px}
.chk{display:flex;align-items:center;gap:8px;font-size:14px;color:var(--ink)}
button{font:inherit;padding:8px 14px;border-radius:6px;border:1px solid var(--acc);background:var(--acc);color:#fff;cursor:pointer}
button.ghost{background:transparent;color:var(--acc)}
.bar{display:flex;flex-wrap:wrap;gap:10px;align-items:center;margin-top:12px}
#msg{font-size:14px}.err{color:var(--bad)}.okm{color:var(--ok)}
.note{font-size:12px;color:var(--mute);margin:8px 0 0}
td input,td select{min-width:70px}td.n{width:28px;color:var(--mute)}
footer{font-size:12px;color:var(--mute);text-align:center;margin:8px 0 24px}a{color:var(--acc)}
</style></head><body><main>
<header><h1 id="node">Tempest gateway</h1><span id="wifi" class="pill">Wi-Fi</span><span id="tp" class="pill">Tempest</span><span id="mq" class="pill">MQTT</span></header>

<section><h2>Tempest now</h2><div class="grid" id="wx"><div class="c">Waiting for data…</div></div>
<p class="note" id="wxnote"></p></section>

<section><h2>MQTT values</h2><div class="scroll"><table><thead><tr><th>Topic</th><th>Key</th><th>Type</th><th>Ch</th><th>Value</th><th>Age</th></tr></thead><tbody id="mqv"></tbody></table></div></section>

<form id="f">
<section><h2>Wi-Fi</h2><div class="form">
<div><label>Network name (SSID)</label><input name="wifi_ssid" maxlength="32"></div>
<div><label>Password <span id="wpset"></span></label><input name="wifi_pass" type="password" maxlength="64" placeholder="leave blank to keep"></div>
<div><label>Time zone (POSIX)</label><input name="tz" maxlength="47"></div>
</div></section>

<section><h2>Tempest</h2><div class="form">
<div class="chk"><input type="checkbox" name="tempest_enabled" id="te"><label for="te" style="margin:0;color:var(--ink)">Listen for Tempest UDP</label></div>
<div><label>Base LPP channel (uses 5)</label><input name="tempest_channel" type="number" min="2" max="250"></div>
<div><label>Wind units</label><select name="wind_units"><option value="0">mph</option><option value="1">m/s</option><option value="2">km/h</option><option value="3">knots</option></select></div>
<div><label>Rain units</label><select name="rain_units"><option value="0">inches</option><option value="1">mm</option></select></div>
<div><label>Station elevation, m (0 = station pressure)</label><input name="elevation_m" type="number" step="0.1"></div>
<div><label>Drop readings older than (min)</label><input name="stale_minutes" type="number" min="1" max="1440"></div>
<div class="chk"><input type="checkbox" name="guest_access" id="ga"><label for="ga" style="margin:0;color:var(--ink)">Guests get weather/MQTT values</label></div>
</div>
<p class="note" id="chmap"></p></section>

<section><h2>MQTT broker</h2><div class="form">
<div class="chk"><input type="checkbox" name="mqtt_enabled" id="me"><label for="me" style="margin:0;color:var(--ink)">Enable MQTT</label></div>
<div><label>Host</label><input name="mqtt_host" maxlength="63"></div>
<div><label>Port</label><input name="mqtt_port" type="number" min="1" max="65535"></div>
<div><label>Username</label><input name="mqtt_user" maxlength="32"></div>
<div><label>Password <span id="mpset"></span></label><input name="mqtt_pass" type="password" maxlength="64" placeholder="leave blank to keep"></div>
<div><label>Client ID</label><input name="mqtt_client_id" maxlength="32"></div>
</div>
<h2 style="margin-top:16px">Topic → telemetry mappings</h2>
<div class="scroll"><table><thead><tr><th></th><th>On</th><th>Topic (+/# ok)</th><th>JSON key</th><th>LPP type</th><th>Channel</th><th>Scale</th><th>Offset</th></tr></thead><tbody id="maps"></tbody></table></div>
<p class="note">Leave JSON key blank if the payload is just a number (or ON/OFF). Use dots for nested keys, e.g. <code>sensor.temp</code> or <code>values.0</code>. Value sent = raw × scale + offset. Each channel+type pair must be unique.</p>
</section>

<div class="bar"><button type="submit">Save &amp; reboot</button><button type="button" class="ghost" id="rb">Reboot</button><span id="msg"></span></div>
</form>
<footer>Firmware update: <a href="/update">/update</a> · login <code>admin</code> / node admin password</footer>
</main>
<script>
const $=s=>document.querySelector(s),f=$('#f');let types=[],cfg=null;
const esc=s=>String(s??'').replace(/[&<>"]/g,c=>({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;'}[c]));
const comp=d=>['N','NNE','NE','ENE','E','ESE','SE','SSE','S','SSW','SW','WSW','W','WNW','NW','NNW'][Math.round(d/22.5)&15];
const fmt=(v,n)=>v==null?'–':Number(v).toFixed(n);
const age=s=>s==null?'–':s<90?s+'s':s<5400?Math.round(s/60)+'m':Math.round(s/3600)+'h';
function pill(el,txt,ok){el.textContent=txt;el.className='pill '+(ok===true?'ok':ok===false?'bad':'')}
function tile(k,v,u,c){return `<div class="tile"><div class="k">${k}</div><div class="v">${v}<span class="u">${u||''}</span></div>${c?`<div class="c">${c}</div>`:''}</div>`}
async function status(){
 try{const r=await fetch('/api/status');const s=await r.json();
 $('#node').textContent=s.node||'Tempest gateway';
 const w=s.wifi;pill($('#wifi'),w.connected?`Wi-Fi ${w.ssid} · ${w.ip} · ${w.rssi} dBm`:(w.ap?`Set-up AP ${w.ap}`:'Wi-Fi down'),w.connected);
 const t=s.tempest;pill($('#tp'),!t.enabled?'Tempest off':t.fresh?`Tempest ${t.serial||''}`:'Tempest: no data',t.enabled?t.fresh:null);
 const m=s.mqtt;pill($('#mq'),!m.enabled?'MQTT off':m.connected?'MQTT connected':'MQTT disconnected',m.enabled?m.connected:null);
 if(t.temp_c!=null){const wu=s.wind_units,ru=s.rain_units,F=t.temp_c*9/5+32;
  $('#wx').innerHTML=tile('Temperature',fmt(F,1),'°F',fmt(t.temp_c,1)+' °C')+tile('Humidity',fmt(t.humidity,0),'%')+
  tile('Pressure',fmt(t.pressure_hpa,1),'hPa',fmt(t.pressure_hpa*0.02953,2)+' inHg')+
  tile('Wind',fmt(t.wind_avg,1),wu,`${comp(t.wind_dir)} ${fmt(t.wind_dir,0)}° · gust ${fmt(t.wind_gust,1)}`)+
  tile('Wind now',fmt(t.wind_now,1),wu,comp(t.wind_now_dir||0))+tile('Rain today',fmt(t.rain_today,ru=='in'?2:1),ru)+
  tile('UV',fmt(t.uv,1),'')+tile('Light',Math.round(t.lux||0).toLocaleString(),'lux',fmt(t.solar_wm2,0)+' W/m²')+
  tile('Lightning',t.strikes_hour,'/hr',t.strikes_hour?fmt(t.last_strike_km,0)+' km last':'')+tile('Tempest batt',fmt(t.battery_v,2),'V');
  $('#wxnote').textContent=`Last report ${age(t.age_s)} ago · LPP channels ${t.channel}–${t.channel+4}`;}
 $('#mqv').innerHTML=(m.values||[]).map(v=>`<tr><td>${esc(v.topic)}</td><td>${esc(v.key)}</td><td>${v.type}</td><td>${v.channel}</td><td>${v.value==null?'–':fmt(v.value,2)}</td><td class="${v.fresh===false?'err':''}">${age(v.age_s)}</td></tr>`).join('')||'<tr><td colspan="6" class="c">No mappings enabled</td></tr>';
 }catch(e){pill($('#wifi'),'Offline?',false)}
}
function mapRow(m,i){return `<tr><td class="n">${i+1}</td><td><input type="checkbox" data-k="enabled" ${m.enabled?'checked':''}></td>
<td><input data-k="topic" value="${esc(m.topic)}" maxlength="95"></td><td><input data-k="json_key" value="${esc(m.json_key)}" maxlength="47"></td>
<td><select data-k="type">${types.map(t=>`<option ${t==m.type?'selected':''}>${t}</option>`).join('')}</select></td>
<td><input data-k="channel" type="number" min="2" max="255" value="${m.channel}"></td>
<td><input data-k="scale" type="number" step="any" value="${m.scale}"></td><td><input data-k="offset" type="number" step="any" value="${m.offset}"></td></tr>`}
function chmap(){const c=+f.tempest_channel.value;$('#chmap').innerHTML=`Ch ${c}: temp, humidity, pressure, wind dir, Tempest battery, wind avg (analog) · ${c+1}: gust · ${c+2}: rain today · ${c+3}: UV (analog) + lux (generic) · ${c+4}: strikes/hr (generic) + last strike km`}
async function load(){
 const r=await fetch('/api/config');cfg=await r.json();types=cfg.types;
 for(const el of f.elements){if(!el.name||!(el.name in cfg))continue;
  if(el.type=='checkbox')el.checked=!!cfg[el.name];else el.value=cfg[el.name];}
 $('#wpset').textContent=cfg.wifi_pass_set?'(set)':'';$('#mpset').textContent=cfg.mqtt_pass_set?'(set)':'';
 $('#maps').innerHTML=cfg.maps.map(mapRow).join('');chmap();
}
f.tempest_channel.addEventListener('input',chmap);
f.addEventListener('submit',async e=>{e.preventDefault();const b={};
 for(const el of f.elements){if(!el.name)continue;
  b[el.name]=el.type=='checkbox'?el.checked:el.type=='number'?Number(el.value):el.value;}
 b.maps=[...document.querySelectorAll('#maps tr')].map(tr=>{const o={};
  tr.querySelectorAll('[data-k]').forEach(el=>{o[el.dataset.k]=el.type=='checkbox'?el.checked:el.type=='number'?Number(el.value):el.value});return o});
 const m=$('#msg');m.className='';m.textContent='Saving…';
 try{const r=await fetch('/api/config',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify(b)});const j=await r.json();
  if(j.ok){m.className='okm';m.textContent='Saved. Rebooting — reload in ~15 s.'}else{m.className='err';m.textContent=j.error||'Save failed'}}
 catch(e){m.className='err';m.textContent='Save failed'}});
$('#rb').onclick=async()=>{await fetch('/api/restart',{method:'POST'});$('#msg').textContent='Rebooting…'};
load();status();setInterval(status,5000);
</script></body></html>)HTML";
