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
label{display:block;font-size:12px;line-height:16px;color:var(--mute);margin-bottom:3px}
input,select{width:100%;padding:7px 8px;border:1px solid var(--line);border-radius:6px;background:var(--bg);color:var(--ink);font:inherit}
input[type=checkbox]{width:auto}
input:disabled,select:disabled{opacity:.55;cursor:not-allowed}
.form{display:grid;grid-template-columns:repeat(auto-fill,minmax(200px,1fr));gap:10px 14px;align-items:end}
.form>div:not(.chk){display:flex;flex-direction:column;justify-content:flex-end;min-width:0}
.form>.chk{min-height:37px}
.chk{display:flex;align-items:center;gap:8px;font-size:14px;color:var(--ink)}
button{font:inherit;padding:8px 14px;border-radius:6px;border:1px solid var(--acc);background:var(--acc);color:#fff;cursor:pointer}
button.ghost{background:transparent;color:var(--acc)}
.bar{display:flex;flex-wrap:wrap;gap:10px;align-items:center;margin-top:12px}
#msg{font-size:14px}.err{color:var(--bad)}.okm{color:var(--ok)}
.note{font-size:12px;color:var(--mute);margin:8px 0 0}
td input,td select{min-width:70px}td.n{width:28px;color:var(--mute)}
#con{background:var(--bg);border:1px solid var(--line);border-radius:6px;padding:8px 10px;height:220px;overflow-y:auto;font:13px/1.45 ui-monospace,Menlo,Consolas,monospace;white-space:pre-wrap;word-break:break-word}
#con .c{color:var(--acc)}#con .r{color:var(--ink)}#con .h{color:var(--mute)}
.crow{display:flex;gap:8px;margin-top:8px}.crow input{font-family:ui-monospace,Menlo,Consolas,monospace}
.chips{display:flex;flex-wrap:wrap;gap:6px;margin-top:8px}.chips button{padding:3px 9px;font-size:13px}
details.slot{border:1px solid var(--line);border-radius:8px;margin-top:8px}
details.slot>summary{list-style:none;cursor:pointer;display:flex;align-items:center;gap:10px;padding:9px 12px;flex-wrap:wrap}
details.slot>summary::-webkit-details-marker{display:none}
details.slot[open]>summary{border-bottom:1px solid var(--line)}
.dot{width:10px;height:10px;border-radius:50%;background:var(--line);flex:none}
.dot.connected{background:var(--ok)}.dot.connecting,.dot.waiting{background:#d39b2a}.dot.error{background:var(--bad)}
.sn{font-weight:600;min-width:9ch}.sh{color:var(--mute);font-size:13px;flex:1;min-width:12ch;overflow:hidden;text-overflow:ellipsis;white-space:nowrap}
.st{font-size:13px;white-space:nowrap}.st.error{color:var(--bad)}.st.connected{color:var(--ok)}
.slotbody{padding:12px}
.mem{font-size:13px;color:var(--mute)}
.tpl{margin-top:10px}.tpl textarea{width:100%;min-height:54px;padding:7px 8px;border:1px solid var(--line);border-radius:6px;background:var(--bg);color:var(--ink);font:13px/1.4 ui-monospace,Menlo,Consolas,monospace;resize:vertical}
.toks{display:flex;flex-wrap:wrap;gap:4px;margin:6px 0}.toks button{padding:2px 7px;font-size:12px;font-family:ui-monospace,Menlo,Consolas,monospace}
.prev{font-size:13px;background:var(--bg);border:1px dashed var(--line);border-radius:6px;padding:6px 8px;word-break:break-word}.prev .n{float:right;color:var(--mute);margin-left:8px}.prev .n.over{color:var(--bad)}
footer{font-size:12px;color:var(--mute);text-align:center;margin:8px 0 24px}a{color:var(--acc)}
.tip{display:inline-flex;align-items:center;justify-content:center;width:14px;height:14px;margin-left:4px;border-radius:50%;border:1px solid var(--mute);color:var(--mute);font-size:10px;font-weight:700;line-height:1;cursor:help;vertical-align:-2px;text-transform:none;letter-spacing:0}
.tip:hover,.tip:focus{border-color:var(--acc);color:var(--acc);outline:none}
#tipbox{position:fixed;z-index:50;max-width:min(280px,90vw);padding:8px 10px;border-radius:6px;background:var(--ink);color:var(--bg);font-size:13px;line-height:1.4;box-shadow:0 4px 14px rgba(0,0,0,.25);pointer-events:none;display:none}
</style></head><body><main>
<header><h1 id="node">Tempest gateway</h1><span id="wifi" class="pill">Wi-Fi</span><span id="tp" class="pill">Tempest</span><span id="mq" class="pill">MQTT</span><span id="clk" class="pill">Clock</span></header>

<section><h2>Weather now</h2><div class="grid" id="wx"><div class="c">Waiting for data…</div></div>
<p class="note" id="wxnote"></p></section>

<section><h2>MQTT values</h2><div class="scroll"><table><thead><tr><th>Topic</th><th>Key</th><th>Type</th><th>Ch</th><th>Value</th><th>Age</th></tr></thead><tbody id="mqv"></tbody></table></div></section>

<form id="mf">
<section><h2>Mesh node</h2><div class="form">
<div><label>Node name</label><input name="name" maxlength="31"></div>
<div><label>Radio preset</label><select id="preset"><option value="">Custom</option></select></div>
<div><label>Frequency, MHz</label><input name="freq" type="number" step="0.001"></div>
<div><label>Bandwidth, kHz</label><select name="bw"><option>7.8</option><option>10.4</option><option>15.6</option><option>20.8</option><option>31.25</option><option>41.7</option><option>62.5</option><option>125</option><option>250</option><option>500</option></select></div>
<div><label>Spreading factor</label><select name="sf"><option>5</option><option>6</option><option>7</option><option>8</option><option>9</option><option>10</option><option>11</option><option>12</option></select></div>
<div><label>Coding rate (4/x)</label><select name="cr"><option>5</option><option>6</option><option>7</option><option>8</option></select></div>
<div><label>TX power, dBm</label><input name="tx" type="number" min="-9" max="22"></div>
<div><label>Latitude</label><input name="lat" type="number" step="0.000001"></div>
<div><label>Longitude</label><input name="lon" type="number" step="0.000001"></div>
<div><button type="button" class="ghost" id="mapbtn">Pick on map</button></div>
<div><label>Local advert, min</label><input name="advert_interval" type="number" min="0" max="240"></div>
<div><label>Flood advert, hours</label><input name="flood_advert_interval" type="number" min="0" max="168"></div>
<div><label>Guest password</label><input name="guest_password" maxlength="15"></div>
<div><label>Path hash size</label><select name="path_hash_mode"><option value="0">1 byte</option><option value="1">2 bytes (default)</option><option value="2">3 bytes</option></select></div>
<div><label>New admin password</label><input name="admin_password" type="password" maxlength="15" placeholder="leave blank to keep"></div>
</div>
<div class="bar"><button type="submit">Apply mesh settings</button><button type="button" class="ghost" id="adv">Send advert</button><span id="mmsg"></span></div>
<p class="note">Radio changes take effect after a reboot. A new admin password also changes the web login and the set-up hotspot password.</p></section>
</form>

<section><h2>Console</h2>
<div id="con"><span class="h">Any MeshCore command works here, same as the serial monitor. Try: ver, get radio, neighbors, clock, wx, wifi</span>
</div>
<form id="cf" class="crow"><input id="ci" autocomplete="off" autocapitalize="off" spellcheck="false" placeholder="command"><button type="submit">Run</button></form>
<div class="chips"><button type="button" class="ghost" data-c="ver">ver</button><button type="button" class="ghost" data-c="get radio">get radio</button><button type="button" class="ghost" data-c="get tx">get tx</button><button type="button" class="ghost" data-c="clock">clock</button><button type="button" class="ghost" data-c="advert">advert</button><button type="button" class="ghost" data-c="wx">wx</button><button type="button" class="ghost" data-c="stats-radio">stats-radio</button><button type="button" class="ghost" data-c="region">region</button><button type="button" class="ghost" data-c="reboot">reboot</button></div>
</section>

<form id="f">
<section><h2>Wi-Fi</h2><div class="form">
<div><label>Network name (SSID)</label><input name="wifi_ssid" maxlength="32"></div>
<div><label>Password<span id="wpset"></span></label><input name="wifi_pass" type="password" maxlength="64" placeholder="leave blank to keep"></div>
<div><label>Time zone</label><select id="tzsel"></select></div>
<div id="tzcustom"><label>Time zone (POSIX string)</label><input name="tz" maxlength="47"></div>
<div><label>NTP server 1</label><input name="ntp1" maxlength="63" placeholder="pool.ntp.org"></div>
<div><label>NTP server 2 (optional)</label><input name="ntp2" maxlength="63" placeholder="time.nist.gov"></div>
</div></section>

<section><h2>Weather station</h2><div class="form">
<div class="chk"><input type="checkbox" name="tempest_enabled" id="te"><label for="te" style="margin:0;color:var(--ink)">Listen for Tempest UDP</label></div>
<div class="chk"><input type="checkbox" name="station_enabled" id="se"><label for="se" style="margin:0;color:var(--ink)">Accept station uploads</label></div>
<div><label>Upload-only port</label><input name="station_port" type="number" min="0" max="65535"></div>
<div><label>First LPP channel</label><input name="tempest_channel" type="number" min="2" max="250"></div>
<div><label>Wind units</label><select name="wind_units"><option value="0">mph</option><option value="1">m/s</option><option value="2">km/h</option><option value="3">knots</option></select></div>
<div><label>Rain units</label><select name="rain_units"><option value="0">inches</option><option value="1">mm</option></select></div>
<div><label>Station elevation, m</label><input name="elevation_m" type="number" step="0.1"></div>
<div><label>Stale after, min</label><input name="stale_minutes" type="number" min="1" max="1440"></div>
<div class="chk"><input type="checkbox" name="guest_access" id="ga"><label for="ga" style="margin:0;color:var(--ink)">Guests see readings</label></div>
</div>
<p class="note" id="chmap"></p></section>

<section><h2>Weather replies</h2><div class="form">
<div><label>Location name ({loc})</label><input name="location" maxlength="31" placeholder="node name"></div>
<div><label>Temperature</label><select name="temp_units"><option value="0">°F</option><option value="1">°C</option></select></div>
<div><label>Pressure</label><select name="pressure_units"><option value="0">inHg</option><option value="1">hPa</option></select></div>
<div class="chk"><input type="checkbox" name="dm_enabled" id="dme"><label for="dme" style="margin:0;color:var(--ink)">Answer DMs</label></div>
</div>
<div class="tpl" id="dmtpl" data-label="DM reply"></div>
<h2 style="margin-top:16px">Channel bots</h2>
<div id="bots"></div>
<p class="note">Tokens fill in live values. "<b>wx coleman</b>" only gets stations whose location or name contains "coleman". Replies wait a random 2–8 s. For a private channel, paste its 32-hex key from your app. Reply region "Same as request" falls back to the node's default region.</p></section>

<section><h2>Screen</h2><div class="form">
<div><label>Info page, s</label><input name="oled_info_s" type="number" min="1" max="255"></div>
<div><label>Weather page, s</label><input name="oled_page_s" type="number" min="1" max="60"></div>
<div><label>Scroll for, min</label><input name="oled_scroll_min" type="number" min="0" max="240"></div>
<div><label>Dimmed brightness</label><input name="oled_dim" type="number" min="1" max="255"></div>
</div>
<p class="note">Wakes on the Wi-Fi / IP / radio page at full brightness, then dims and cycles temperature, humidity, pressure, wind, rain, UV and lightning, then blanks. Press <b>PRG</b> once to start over; hold it to power off.</p></section>

<section><h2>MQTT broker</h2><div class="form">
<div class="chk"><input type="checkbox" name="mqtt_enabled" id="me"><label for="me" style="margin:0;color:var(--ink)">Enable MQTT</label></div>
<div><label>Host</label><input name="mqtt_host" maxlength="63"></div>
<div><label>Port</label><input name="mqtt_port" type="number" min="1" max="65535"></div>
<div><label>Username</label><input name="mqtt_user" maxlength="32"></div>
<div><label>Password<span id="mpset"></span></label><input name="mqtt_pass" type="password" maxlength="64" placeholder="leave blank to keep"></div>
<div><label>Client ID</label><input name="mqtt_client_id" maxlength="32"></div>
</div>
<h2 style="margin-top:16px">Topic → telemetry mappings</h2>
<div class="scroll"><table><thead><tr><th></th><th>On</th><th>Topic (+/# ok)</th><th>JSON key</th><th>LPP type</th><th>Channel</th><th>Scale</th><th>Offset</th></tr></thead><tbody id="maps"></tbody></table></div>
<p class="note">Leave JSON key blank if the payload is just a number (or ON/OFF). Use dots for nested keys, e.g. <code>sensor.temp</code> or <code>values.0</code>. Value sent = raw × scale + offset. Each channel+type pair must be unique.</p>
</section>

<div class="bar"><button type="submit">Save &amp; reboot</button><button type="button" class="ghost" id="rb">Reboot</button><span id="msg"></span></div>
</form>

<form id="of">
<section><h2>Packet observer</h2>
<div class="form">
<div class="chk"><input type="checkbox" name="enabled" id="oe"><label for="oe" style="margin:0;color:var(--ink)">Report received packets</label></div>
<div><label>IATA code <a id="iatalink" style="float:right;color:var(--acc)" href="https://meshmapper.net" target="_blank" rel="noopener">MeshMapper ↗</a></label><input name="iata" maxlength="7" style="text-transform:uppercase"></div>
<div><label>Status every, min</label><input name="status_minutes" type="number" min="0" max="120"></div>
<div><label>Owner public key</label><input name="owner_key" maxlength="64" placeholder="your companion's 64-hex key"></div>
<div><label>Owner email</label><input name="owner_email" maxlength="63"></div>
</div>
<p class="mem" id="omem"></p>
<div id="slots"></div>
<div class="bar"><button type="submit">Save observer &amp; reboot</button><span id="omsg"></span></div>
<p class="note">Publishes to <code>meshcore/{IATA}/{PUBLIC_KEY}/packets</code> and <code>…/status</code> (same as meshcoretomqtt), so LetsMesh, MeshMapper, RF Lab and tools like CoreScope read it. Each secure (TLS/WSS) host needs ~40 KB of RAM; if one can't fit it shows a low-memory error.</p>
</section>
</form>
<section><h2>Reset</h2>
<div class="bar" style="margin-top:0"><button type="button" class="ghost" id="rsg">Reset gateway settings</button><button type="button" class="ghost" id="rsa" style="color:var(--bad);border-color:var(--bad)">Factory reset everything</button><span id="rsmsg"></span></div>
<p class="note"><b>Gateway settings</b>: Wi-Fi, Tempest, MQTT, bots, observer, screen. Keeps the node's identity, contacts and passwords. <b>Everything</b>: also the mesh side, so the node gets a new identity, name, radio settings, admin password (<code>password</code>) and guest password (<code>wx</code>), like a fresh install. Either way it reboots into the <code>Tempest-GW-XXXX</code> set-up hotspot.</p></section>
<footer><span id="ver">Tempest gateway</span> · Firmware update: <a href="/update">/update</a> · login <code>admin</code> / node admin password</footer>
<div id="mapdlg" style="display:none;position:fixed;inset:0;z-index:40;background:rgba(0,0,0,.5);align-items:center;justify-content:center;padding:12px">
<div style="background:var(--card);border-radius:10px;width:min(900px,100%);max-height:100%;display:flex;flex-direction:column;overflow:hidden">
<div class="bar" style="margin:0;padding:10px 12px;flex-wrap:wrap"><input id="mapq" placeholder="Search a place" style="flex:1;min-width:160px"><button type="button" class="ghost" id="mapgo">Search</button>
<button type="button" class="ghost" id="maplayer">Satellite</button></div>
<div id="map" style="height:min(60vh,520px)"></div>
<div class="bar" style="margin:0;padding:10px 12px;flex-wrap:wrap"><span id="mappos" class="note" style="flex:1;margin:0">Click the map to set the location.</span>
<button type="button" class="ghost" id="mapcancel">Cancel</button><button type="button" id="mapuse" disabled>Use this spot</button></div></div></div>
</main>
<script>
// Tooltips: a "?" after each label that has an entry here. Keys are the label's opening words;
// "Section|Label" picks a tip for one section only. New rows (bots, observer slots) get them automatically.
const TIPS={
// section headings
'Mesh node':'Name and radio. Pick a preset and a name; the rest can stay as is.',
'Console':'Type MeshCore commands, same as the serial monitor. Try "wx", "ver" or "rain".',
'Wi-Fi':'Needed for Tempest data, MQTT, the clock and the observer.',
'Weather station':'Where the weather comes from: a Tempest on your network, or a console that uploads here. Use one.',
'Weather now':'Latest readings from your Tempest or weather console. Updates on its own.',
'Channel bots':'Up to 4 bots, each with its own channel, trigger word and reply.',
'Topic → telemetry mappings':'Each row turns one MQTT value into a telemetry reading.',
'Weather replies':'Answers "wx" on mesh channels. Start with one bot on a channel your friends use.',
'Screen':'PRG shows the next page; a double press shows the Wi-Fi and radio info. The defaults are fine.',
'MQTT broker':'Optional. Adds values from your own broker (e.g. Home Assistant) to the telemetry.',
'MQTT values':'Latest values from the MQTT topics mapped below.',
'Packet observer':'Optional. Sends what this node hears to community coverage maps. Uses memory; turn it off if the page gets slow.',
// mesh node
'Node name':'How this node shows up on the mesh and in contact lists.',
'Radio preset':'Pick your area\'s preset; it fills in the radio fields. Every node must match to hear each other.',
'Frequency':'Must match the other nodes in your mesh. Set by the preset.',
'Bandwidth':'Set by the preset. Change only if your local mesh uses something different.',
'Spreading factor':'Set by the preset. Change only if your local mesh uses something different.',
'Coding rate':'Set by the preset. Change only if your local mesh uses something different.',
'TX power':'Transmit power. Higher reaches farther; stay within your legal limit.',
'Latitude':'Where the node shows on maps. Leave 0 to keep the location private.',
'Path hash size':'How many bytes each repeater adds to a message\'s path. New units use 2 bytes, which avoids mix-ups in big meshes. Pick 1 byte if your area\'s repeaters don\'t support 2.',
'Longitude':'Where the node shows on maps. Leave 0 to keep the location private.',
'Local advert':'How often to announce itself to nodes in direct range. 0 = off.',
'Flood advert':'How often to announce itself across the whole mesh. Keep it rare (12 h or more) to save airtime. 0 = off.',
'Guest password':'Lets anyone with it log in and read the weather telemetry. New units start with wx. Blank = no guest logins.',
'New admin password':'For this page and full admin over the mesh. Blank keeps the current one. Also the set-up hotspot password if 8+ characters.',
// wi-fi & time
'Network name':'Your Wi-Fi network. 2.4 GHz only.',
'Wi-Fi|Password':'Blank keeps the saved password.',
'Time zone (POSIX':'Only for zones not in the list, e.g. EST5EDT,M3.2.0,M11.1.0',
'Time zone':'Used for the clock and to restart the rain total at midnight.',
'NTP server 1':'Where the clock gets the time. pool.ntp.org is fine.',
'NTP server 2':'Backup time server.',
// tempest
'Listen for Tempest':'The Tempest hub broadcasts on your local network. The gateway must be on the same network.',
'Accept station uploads':'For Ecowitt and Ambient consoles (and others that upload like Weather Underground). In the console\'s Customized server settings, enter this gateway\'s IP, the upload port (or 80), path /data/report?, and any of those protocols.',
'Upload-only port':'Takes weather uploads and nothing else, so it is the one to port-forward if a console sends from another house. Port 80 also takes uploads on your own network. 0 = off. Takes effect after a reboot.',
'First LPP channel':'Tempest telemetry uses 7 channel numbers starting here. Leave at 10 unless something else uses them.',
'Wind units':'Used on this page, the screen, replies and telemetry.',
'Rain units':'Used on this page, the screen, replies and telemetry.',
'Station elevation':'Height above sea level, to show sea-level pressure like forecasts do. 0 shows raw station pressure.',
'Stale after':'Stop reporting Tempest values if no report arrives for this long.',
'Guests see readings':'Lets guest logins read the weather and MQTT telemetry. Off = admin only.',
// replies
'Location name':'Starts each reply, so people can tell stations apart on #wx. Also what "wx <town>" matches. New units start with mytown: change it.',
'Weather replies|Temperature':'Used on this page, the screen, replies and telemetry.',
'Weather replies|Pressure':'Used on this page, the screen, replies and telemetry.',
'Answer DMs':'Replies to logged-in users who message the node "wx", "weather" or a bot\'s trigger word. Most phone apps can\'t message a sensor, so channel bots reach more people.',
'Enabled':'Turns this bot on.',
'Weather replies|Channel':'Where the bot listens and replies. #wx is the shared weather channel: keep it so anyone on linked meshes can ask every station. Or #name, Public, or a private channel (paste its key below).',
'Private key':'32 hex characters from your app\'s channel share screen. Blank for #hashtag channels and Public.',
'Trigger word':'The bot answers messages starting with this word. Keep wx so every gateway answers the same word. "wx Coleman" only gets the station named Coleman.',
'Reply region':'Limits how far the reply spreads. "Same as request" is right unless your mesh uses regions.',
'Region name':'A region set up on your repeaters.',
'Min seconds':'Keeps the bot from flooding the channel when lots of people ask.',
'Only answer region':'Ignore requests sent without a region.',
// screen
'Info page':'How long the Wi-Fi and radio page shows after a double press of PRG. The screen also stays bright this long after waking.',
'Weather page':'Seconds per page while scrolling. A page you pick with PRG stays at least 10 s.',
'Scroll for':'Then the screen turns off to save the display. Press PRG to wake it. 0 = never blank.',
'Dimmed brightness':'Brightness while scrolling, 1–255. Full is 207.',
// mqtt
'Enable MQTT':'Connect to your broker to pull in extra values. Leave off if you don\'t use MQTT.',
'MQTT broker|Host':'Your broker\'s address, e.g. 192.168.1.10.',
'MQTT broker|Port':'Usually 1883.',
'MQTT broker|Username':'Only if your broker needs a login.',
'MQTT broker|Password':'Blank keeps the saved password.',
'Client ID':'Any name not used by another device on your broker.',
'Topic (':'The MQTT topic to read. + and # wildcards work.',
'JSON key':'If the payload is JSON, the field to read. Blank for a plain number.',
'LPP type':'How the value is labelled in telemetry (temperature, humidity, ...).',
'MQTT broker|Channel':'Telemetry channel number. 20–27 are free by default.',
'Scale':'Multiply the value by this. 1 = unchanged.',
'Offset':'Then add this. 0 = unchanged.',
// observer
'Report received packets':'Turns on the observer. Each server below gets a copy of every packet this node hears.',
'IATA code':'Your mesh region\'s code, which groups your node on the maps. Use your local mesh\'s code if it has one (the link checks whether MeshMapper has a map for it); otherwise your nearest airport\'s 3-letter code, e.g. MBS.',
'Status every':'How often to tell the servers this observer is online. 0 = only when it connects.',
'Owner public key':'Optional. Your companion\'s public key, to link this observer to your LetsMesh account.',
'Owner email':'Optional. Links this observer to your LetsMesh account.',
'Packet observer|Enabled':'Send packets to this server.',
'Preset':'Pick a known server and it fills in the rest. Custom for your own.',
'Packet observer|Name':'Just a label for you.',
'Server':'The server\'s address.',
'Packet observer|Port':'Filled in by the preset.',
'Transport':'WSS and TLS are encrypted and need about 40 KB of memory each. TCP and WS need much less.',
'WebSocket path':'The part of the address after the host, e.g. /mqtt.',
'Login':'Token: signed with this node\'s key (LetsMesh, MeshMapper, RF Lab). Password: a normal username and password.',
'Token audience':'Leave blank (uses the server name).',
'Packet observer|Username':'Only for password logins.',
'Packet observer|Password':'Only for password logins.',
'Status topic':'Leave as is unless the server\'s instructions say otherwise.',
'Packets topic':'Leave as is unless the server\'s instructions say otherwise.'};
function tipFor(el){const t=(el.childNodes[0]&&el.childNodes[0].nodeType==3?el.childNodes[0].textContent:el.textContent).trim();
 if(!t)return null;const sec=(el.closest('section')?.querySelector('h2')?.firstChild?.textContent||'').trim();
 if(/template/.test(t)&&el.tagName=='LABEL')return 'Write your own reply. Click a token to insert it; blank uses the default.';
 let best=null,bl=0;for(const k in TIPS){const [s2,l]=k.includes('|')?k.split('|'):[null,k];
  if(s2&&s2!==sec)continue;const sc=(t===l?1000:0)+(s2?100:0)+l.length;if((t===l||(el.tagName!='H2'&&t.startsWith(l)))&&sc>bl){best=TIPS[k];bl=sc}}return best}
function addTips(root){root.querySelectorAll('label:not([data-tipped]),h2:not([data-tipped]),th:not([data-tipped])').forEach(el=>{el.dataset.tipped=1;
 if(el.tagName=='LABEL'&&el.querySelector('input[type=checkbox]'))return addTipAfter(el,el.lastChild);const tip=tipFor(el);if(!tip)return;
 const i=document.createElement('span');i.className='tip';i.tabIndex=0;i.textContent='?';i.dataset.tip=tip;
 const first=el.childNodes[0];first&&first.nodeType==3?first.after(i):el.appendChild(i)})}
function addTipAfter(el){const tip=tipFor({childNodes:[{nodeType:3,textContent:el.textContent}],textContent:el.textContent,tagName:'LABEL',closest:s=>el.closest(s)});
 if(!tip)return;const i=document.createElement('span');i.className='tip';i.tabIndex=0;i.textContent='?';i.dataset.tip=tip;el.appendChild(i)}
const tipbox=document.createElement('div');tipbox.id='tipbox';document.body.appendChild(tipbox);
function showTip(e){const t=e.target.closest?.('.tip');if(!t)return;tipbox.textContent=t.dataset.tip;tipbox.style.display='block';
 const r=t.getBoundingClientRect(),w=tipbox.offsetWidth,h=tipbox.offsetHeight;let x=Math.min(Math.max(8,r.left+r.width/2-w/2),innerWidth-w-8);
 let y=r.bottom+6;if(y+h>innerHeight-8)y=r.top-h-6;tipbox.style.left=x+'px';tipbox.style.top=y+'px'}
function hideTip(e){if(e.target.closest?.('.tip'))tipbox.style.display='none'}
document.addEventListener('mouseover',showTip);document.addEventListener('mouseout',hideTip);
document.addEventListener('focusin',showTip);document.addEventListener('focusout',hideTip);
document.addEventListener('click',e=>{const t=e.target.closest?.('.tip');if(t){e.preventDefault();t.focus();showTip({target:t})}},true);
addEventListener('scroll',()=>tipbox.style.display='none',{passive:true});
new MutationObserver(()=>addTips(document)).observe(document.querySelector('main'),{childList:true,subtree:true});
addTips(document);
</script>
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
 if(s.version)$('#ver').textContent=`Tempest gateway v${s.version} (MeshCore ${s.meshcore_version||''})`;
 const w=s.wifi;pill($('#wifi'),w.connected?`Wi-Fi ${w.ssid} · ${w.ip} · ${w.rssi} dBm`:(w.ap?`Set-up AP ${w.ap}`:'Wi-Fi down'),w.connected);
 const t=s.tempest,on=t.enabled||t.station_enabled,src=t.source=='station'?'Station':'Tempest';
 pill($('#tp'),!on?'Weather off':t.fresh?`${src} ${t.serial||''}`:'Weather: no data',on?t.fresh:null);
 pill($('#clk'),s.time?`${s.local_time||new Date(s.time*1000).toLocaleString()}`:`Clock not set (NTP ${s.ntp||'?'})`,s.time?true:false);
 const m=s.mqtt;pill($('#mq'),!m.enabled?'MQTT off':m.connected?'MQTT connected':'MQTT disconnected',m.enabled?m.connected:null);
 if(t.temp_c!=null){const wu=s.wind_units,ru=s.rain_units,F=t.temp_c*9/5+32;
  $('#wx').innerHTML=tile('Temperature',fmt(F,1),'°F',fmt(t.temp_c,1)+' °C')+tile('Humidity',fmt(t.humidity,0),'%')+
  tile('Pressure',fmt(t.pressure_hpa,1),'hPa',fmt(t.pressure_hpa*0.02953,2)+' inHg'+(t.pressure_trend?` · ${t.pressure_trend} (${t.pressure_change_3h>0?'+':''}${fmt(t.pressure_change_3h,1)}/3h)`:' · trend after 1 h'))+
  tile('Wind',fmt(t.wind_avg,1),wu,`${comp(t.wind_dir)} ${fmt(t.wind_dir,0)}° · gust ${fmt(t.wind_gust,1)}`)+
  tile('Wind now',fmt(t.wind_now,1),wu,comp(t.wind_now_dir||0))+tile('Rain today',fmt(t.rain_today,ru=='in'?2:1),ru)+
  tile('UV',fmt(t.uv,1),'')+tile('Light',Math.round(t.lux||0).toLocaleString(),'lux',fmt(t.solar_wm2,0)+' W/m²')+
  (t.has_lightning?tile('Lightning',t.strikes_hour,'/hr',t.strikes_hour?fmt(t.last_strike_km,0)+' km last':''):'')+
  (t.battery_v>0?tile(t.source=='station'?'Sensor batt':'Tempest batt',fmt(t.battery_v,2),'V'):t.batt_low>=0?tile('Sensor batt',t.batt_low?'Low':'OK',''):'');
  }
 const notes=[];if(t.temp_c!=null)notes.push(`Last report ${age(t.age_s)} ago · LPP channels ${t.channel}–${t.channel+6}`);
 if(t.station_uploads)notes.push(`${t.station_uploads} station uploads, last from ${t.station_from} (${t.station_kind.trim()})`);
 if(t.enabled)notes.push(t.udp_packets?`${t.udp_packets} UDP packets heard, last "${t.udp_last_type}" from ${t.udp_last_from}`:'No Tempest UDP packets heard yet (port 50222)');
 if(t.station_enabled&&!t.station_uploads)notes.push(`No station uploads yet: point the console at ${s.wifi.ip||'this IP'}, port ${t.station_port||80}, path /data/report?`);
 $('#wxnote').textContent=notes.join(' · ');
 $('#mqv').innerHTML=(m.values||[]).map(v=>`<tr><td>${esc(v.topic)}</td><td>${esc(v.key)}</td><td>${v.type}</td><td>${v.channel}</td><td>${v.value==null?'–':fmt(v.value,2)}</td><td class="${v.fresh===false?'err':''}">${age(v.age_s)}</td></tr>`).join('')||'<tr><td colspan="6" class="c">No mappings enabled</td></tr>';
 }catch(e){pill($('#wifi'),'Offline?',false)}
}
function mapRow(m,i){return `<tr><td class="n">${i+1}</td><td><input type="checkbox" data-k="enabled" ${m.enabled?'checked':''}></td>
<td><input data-k="topic" value="${esc(m.topic)}" maxlength="95"></td><td><input data-k="json_key" value="${esc(m.json_key)}" maxlength="47"></td>
<td><select data-k="type">${types.map(t=>`<option ${t==m.type?'selected':''}>${t}</option>`).join('')}</select></td>
<td><input data-k="channel" type="number" min="2" max="255" value="${m.channel}"></td>
<td><input data-k="scale" type="number" step="any" value="${m.scale}"></td><td><input data-k="offset" type="number" step="any" value="${m.offset}"></td></tr>`}
const TZS=[['Eastern (Detroit, New York)','EST5EDT,M3.2.0,M11.1.0'],['Central (Chicago)','CST6CDT,M3.2.0,M11.1.0'],['Mountain (Denver)','MST7MDT,M3.2.0,M11.1.0'],
['Arizona (no DST)','MST7'],['Pacific (Los Angeles)','PST8PDT,M3.2.0,M11.1.0'],['Alaska','AKST9AKDT,M3.2.0,M11.1.0'],['Hawaii','HST10'],['Atlantic (Halifax)','AST4ADT,M3.2.0,M11.1.0'],
['Newfoundland','NST3:30NDT,M3.2.0,M11.1.0'],['UK / Ireland','GMT0BST,M3.5.0/1,M10.5.0'],['Central Europe','CET-1CEST,M3.5.0,M10.5.0/3'],['Eastern Europe','EET-2EEST,M3.5.0/3,M10.5.0/4'],
['Australia East (Sydney)','AEST-10AEDT,M10.1.0,M4.1.0/3'],['Australia (Brisbane)','AEST-10'],['New Zealand','NZST-12NZDT,M9.5.0,M4.1.0/3'],['UTC','UTC0']];
const tzsel=$('#tzsel');tzsel.innerHTML=TZS.map(([l,v])=>`<option value="${v}">${l}</option>`).join('')+'<option value="">Custom…</option>';
function syncTz(){const v=f.tz.value;tzsel.value=TZS.some(t=>t[1]==v)?v:'';$('#tzcustom').style.display=tzsel.value?'none':''}
tzsel.addEventListener('change',()=>{if(tzsel.value)f.tz.value=tzsel.value;$('#tzcustom').style.display=tzsel.value?'none':''});
function chmap(){const c=+f.tempest_channel.value;$('#chmap').innerHTML=`Ch ${c}: air (temp, humidity, pressure) · ${c+1}: wind (direction + avg speed) · ${c+2}: gust · ${c+3}: rain today · ${c+4}: UV + lux · ${c+5}: lightning count (+ km) · ${c+6}: sensor battery (if reported)`}
const TOKS=['loc','temp','tempf','tempc','rh','dew','pres','trend','pchange','wind','speed','gust','dir','deg','rain','uv','lux','solar','lightning','strikes','batt','time','age','node','mqtt1','mqtt2','mqtt3','mqtt4','mqtt5','mqtt6','mqtt7','mqtt8'];
function tplHtml(label,val,ph){return `<label>${label} template (blank = default)</label><textarea data-t maxlength="159" placeholder="${esc(ph)}">${esc(val)}</textarea>
 <div class="toks">${TOKS.map(t=>`<button type="button" class="ghost" data-tok="${t}">{${t}}</button>`).join('')}</div><div class="prev"><span class="n"></span><span class="pt">…</span></div>`}
let pvTimer=new Map();
function wireTpl(box){const ta=box.querySelector('[data-t]');
 box.querySelectorAll('[data-tok]').forEach(b=>b.onclick=()=>{const t='{'+b.dataset.tok+'}',i=ta.selectionStart??ta.value.length;ta.value=ta.value.slice(0,i)+t+ta.value.slice(ta.selectionEnd??i);ta.focus();ta.selectionStart=ta.selectionEnd=i+t.length;preview(box)});
 ta.addEventListener('input',()=>{clearTimeout(pvTimer.get(box));pvTimer.set(box,setTimeout(()=>preview(box),400))});preview(box);}
async function preview(box){const ta=box.querySelector('[data-t]');try{const r=await fetch('/api/preview',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({tmpl:ta.value})});const j=await r.json();
 box.querySelector('.pt').textContent=j.text;const n=box.querySelector('.n');n.textContent=`${j.len}/${j.max}`;n.className='n'+(j.len>j.max?' over':'');}catch(e){}}
function botHtml(b,i){return `<details class="slot" data-b="${i}"><summary><span class="dot ${b.enabled?'connected':''}"></span><span class="sn">${i+1}. <span class="bch">${esc(b.channel||'(no channel)')}</span></span>
 <span class="sh">trigger "<span class="btr">${esc(b.trigger)}</span>"</span><span class="st">${b.enabled?'on':'off'}</span></summary><div class="slotbody"><div class="form">
 <div class="chk"><input type="checkbox" data-k="enabled" id="be${i}" ${b.enabled?'checked':''}><label for="be${i}" style="margin:0;color:var(--ink)">Enabled</label></div>
 <div><label>Channel</label><input data-k="channel" maxlength="31" value="${esc(b.channel)}"></div>
 <div><label>Private key</label><input data-k="key_hex" maxlength="32" value="${esc(b.key_hex)}" autocomplete="off" spellcheck="false"></div>
 <div><label>Trigger word</label><input data-k="trigger" maxlength="15" value="${esc(b.trigger)}"></div>
 <div><label>Reply region</label><select data-k="scope_mode"><option value="0">Same as request</option><option value="1">Node default</option><option value="2">This region:</option><option value="3">No region</option></select></div>
 <div class="breg"><label>Region name</label><input data-k="region" maxlength="31" value="${esc(b.region)}" placeholder="e.g. us-mi"></div>
 <div><label>Min seconds between replies</label><input data-k="cooldown_s" type="number" min="0" max="3600" value="${b.cooldown_s}"></div>
 <div class="chk"><input type="checkbox" data-k="region_only" id="bro${i}" ${b.region_only?'checked':''}><label for="bro${i}" style="margin:0;color:var(--ink)">Only answer region-scoped requests</label></div>
 </div><div class="tpl">${tplHtml('Reply',b.tmpl,cfg.default_template)}</div></div></details>`}
function buildBots(){$('#dmtpl').innerHTML=tplHtml('DM reply',cfg.dm_template||'',cfg.default_template);wireTpl($('#dmtpl'));
 $('#bots').innerHTML=(cfg.bots||[]).map(botHtml).join('');
 document.querySelectorAll('details[data-b]').forEach(d=>{const i=+d.dataset.b,sm=d.querySelector('[data-k=scope_mode]');sm.value=cfg.bots[i].scope_mode;
  const reg=()=>d.querySelector('.breg').style.display=sm.value=='2'?'':'none';sm.addEventListener('change',reg);reg();
  d.querySelector('[data-k=channel]').addEventListener('input',e=>d.querySelector('.bch').textContent=e.target.value||'(no channel)');
  d.querySelector('[data-k=trigger]').addEventListener('input',e=>d.querySelector('.btr').textContent=e.target.value);
  d.querySelector('[data-k=enabled]').addEventListener('change',e=>{d.querySelector('.dot').className='dot '+(e.target.checked?'connected':'');d.querySelector('.st').textContent=e.target.checked?'on':'off'});
  wireTpl(d.querySelector('.tpl'));});}
function collectBots(){return [...document.querySelectorAll('details[data-b]')].map(d=>{const o={};d.querySelectorAll('[data-k]').forEach(el=>{const k=el.dataset.k;
 o[k]=el.type=='checkbox'?el.checked:(el.type=='number'||k=='scope_mode')?Number(el.value):el.value.trim()});o.tmpl=d.querySelector('[data-t]').value;return o})}
async function load(){
 const r=await fetch('/api/config');cfg=await r.json();types=cfg.types;
 for(const el of f.elements){if(!el.name||!(el.name in cfg))continue;
  if(el.type=='checkbox')el.checked=!!cfg[el.name];else el.value=cfg[el.name];}
 $('#wpset').textContent=cfg.wifi_pass_set?' (set)':'';$('#mpset').textContent=cfg.mqtt_pass_set?' (set)':'';
 $('#maps').innerHTML=cfg.maps.map(mapRow).join('');chmap();syncTz();buildBots();
}
f.tempest_channel.addEventListener('input',chmap);
f.addEventListener('submit',async e=>{e.preventDefault();const b={};
 for(const el of f.elements){if(!el.name)continue;
  b[el.name]=el.type=='checkbox'?el.checked:(el.type=='number'||(el.tagName=='SELECT'&&/^-?\d+$/.test(el.value)))?Number(el.value):el.value;}
 b.maps=[...document.querySelectorAll('#maps tr')].map(tr=>{const o={};
  tr.querySelectorAll('[data-k]').forEach(el=>{o[el.dataset.k]=el.type=='checkbox'?el.checked:el.type=='number'?Number(el.value):el.value});return o});
 b.bots=collectBots();b.dm_template=$('#dmtpl [data-t]').value;
 const m=$('#msg');m.className='';m.textContent='Saving…';
 try{const r=await fetch('/api/config',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify(b)});const j=await r.json();
  if(j.ok){m.className='okm';m.textContent='Saved. Rebooting — reload in ~15 s.'}else{m.className='err';m.textContent=j.error||'Save failed'}}
 catch(e){m.className='err';m.textContent='Save failed'}});
$('#rb').onclick=async()=>{await fetch('/api/restart',{method:'POST'});$('#msg').textContent='Rebooting…'};
const con=$('#con');
function conAdd(cls,txt){const d=document.createElement('div');d.className=cls;d.textContent=txt;con.appendChild(d);con.scrollTop=con.scrollHeight}
const sleep=ms=>new Promise(r=>setTimeout(r,ms));
async function runCli(cmd){
 const r=await fetch('/api/cli',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({cmd})});const j=await r.json();
 if(!j.ok)return '! '+(j.error||'error');
 for(let i=0;i<40;i++){await sleep(150);const q=await (await fetch('/api/cli?id='+j.id)).json();if(q.done)return q.reply}
 return '(no reply yet - the node may be rebooting)';
}
const hist=[];let hi=0;
$('#cf').addEventListener('submit',async e=>{e.preventDefault();const c=$('#ci').value.trim();if(!c)return;
 hist.push(c);hi=hist.length;$('#ci').value='';conAdd('c','> '+c);conAdd('r',await runCli(c));});
$('#ci').addEventListener('keydown',e=>{if(e.key=='ArrowUp'&&hi>0){$('#ci').value=hist[--hi];e.preventDefault()}
 else if(e.key=='ArrowDown'){hi=Math.min(hist.length,hi+1);$('#ci').value=hist[hi]||'';e.preventDefault()}});
document.querySelectorAll('[data-c]').forEach(b=>b.onclick=async()=>{const c=b.dataset.c;
 if(c=='reboot'&&!confirm('Reboot the node?'))return;conAdd('c','> '+c);conAdd('r',await runCli(c))});
const mf=$('#mf');
// same list as the MeshCore app (api.meshcore.nz config): name, MHz, kHz, SF, CR
const PRESETS=[['USA',910.525,62.5,7,5],['USA - Southern California',927.875,62.5,7,5],['Canada',910.525,62.5,7,5],['Costa Rica',910.525,125,11,5],
['Australia',915.8,250,10,5],['Australia (Narrow)',916.575,62.5,7,7],['Australia (Mid)',915.075,125,9,5],['Australia: SA, WA',923.125,62.5,8,8],['Australia: QLD',923.125,62.5,8,5],
['Brazil',923.125,62.5,8,8],['EU/UK (Narrow)',869.618,62.5,8,8],['EU/UK (Deprecated)',869.525,250,11,5],['Czech Republic (Narrow)',869.432,62.5,7,5],
['EU 433MHz (Long Range)',433.65,250,11,5],['EU 433MHz (Narrow)',433.65,62.5,8,8],['Hungary',869.618,62.5,7,5],['Netherlands',869.618,62.5,7,5],['Netherlands (Limburg)',869.618,62.5,8,8],
['New Zealand (Narrow)',917.375,62.5,7,5],['New Zealand (Gisborne)',917.375,250,11,5],['Portugal 433',433.375,62.5,9,6],['Portugal 868',869.618,62.5,7,6],
['Slovakia',869.618,62.5,7,5],['Switzerland',869.618,62.5,8,8],['Thailand',921,62.5,7,5],['Vietnam (Narrow)',920.25,62.5,8,5],['Vietnam (Deprecated)',920.25,250,11,5]];
const ps=$('#preset');PRESETS.forEach((p,i)=>{const o=document.createElement('option');o.value=i;o.textContent=`${p[0]}  (${p[1].toFixed(3)} · ${p[2]} · SF${p[3]} · CR${p[4]})`;ps.appendChild(o)});
function setSel(el,v){for(const o of el.options)if(+o.text==+v){el.value=o.value;return}}
function matchPreset(){const f=+mf.freq.value,b=+mf.bw.value,sf=+mf.sf.value,cr=+mf.cr.value;
 const pref=['USA','EU/UK (Narrow)'];   // when several presets share values, show the common one
 let hit=-1;PRESETS.forEach((p,i)=>{if(Math.abs(p[1]-f)<0.0005&&p[2]==b&&p[3]==sf&&p[4]==cr&&(hit<0||pref.includes(p[0])))hit=i});
 ps.value=hit<0?'':String(hit);}
ps.addEventListener('change',()=>{if(ps.value==='')return;const p=PRESETS[+ps.value];
 mf.freq.value=p[1].toFixed(3);setSel(mf.bw,p[2]);setSel(mf.sf,p[3]);setSel(mf.cr,p[4]);});
['freq','bw','sf','cr'].forEach(n=>mf[n].addEventListener('input',matchPreset));
// ---- map picker
let lmap=null,lmark=null,lbase=null,lsat=null,lsatLabels=null,lpick=null;
function loadCss(h){const l=document.createElement('link');l.rel='stylesheet';l.href=h;document.head.appendChild(l)}
function loadJs(h){return new Promise((ok,no)=>{const s=document.createElement('script');s.src=h;s.onload=ok;s.onerror=no;document.head.appendChild(s)})}
function mapSet(ll){lpick=ll;if(lmark)lmark.setLatLng(ll);else lmark=L.circleMarker(ll,{radius:8,weight:3,color:'#fff',fillColor:'#e2775f',fillOpacity:1}).addTo(lmap);
 $('#mappos').textContent=`${ll.lat.toFixed(5)}, ${ll.lng.toFixed(5)}`;$('#mapuse').disabled=false}
$('#mapbtn').onclick=async()=>{const dlg=$('#mapdlg');dlg.style.display='flex';
 if(!window.L){$('#mappos').textContent='Loading map…';
  try{loadCss('https://cdnjs.cloudflare.com/ajax/libs/leaflet/1.9.4/leaflet.min.css');await loadJs('https://cdnjs.cloudflare.com/ajax/libs/leaflet/1.9.4/leaflet.min.js')}
  catch(e){$('#mappos').textContent='The map needs internet on this computer or phone. Type the coordinates instead.';return}}
 const lat=+mf.lat.value,lon=+mf.lon.value,has=lat||lon;
 if(!lmap){lmap=L.map('map');
  lbase=L.tileLayer('https://tile.openstreetmap.org/{z}/{x}/{y}.png',{maxZoom:19,attribution:'© OpenStreetMap'}).addTo(lmap);
  lsat=L.tileLayer('https://server.arcgisonline.com/ArcGIS/rest/services/World_Imagery/MapServer/tile/{z}/{y}/{x}',{maxZoom:19,attribution:'Imagery © Esri'});
  lsatLabels=L.tileLayer('https://server.arcgisonline.com/ArcGIS/rest/services/Reference/World_Boundaries_and_Places/MapServer/tile/{z}/{y}/{x}',{maxZoom:19});
  lmap.on('click',e=>mapSet(e.latlng))}
 if(lmark){lmark.remove();lmark=null}lpick=null;$('#mapuse').disabled=true;
 lmap.setView(has?[lat,lon]:[39,-95],has?14:4);if(has)mapSet(L.latLng(lat,lon));else $('#mappos').textContent='Click the map to set the location.';
 setTimeout(()=>lmap.invalidateSize(),50)};
$('#maplayer').onclick=()=>{if(!lmap)return;const sat=lmap.hasLayer(lsat);
 if(sat){lsat.remove();lsatLabels.remove();lbase.addTo(lmap);$('#maplayer').textContent='Satellite'}
 else{lbase.remove();lsat.addTo(lmap);lsatLabels.addTo(lmap);$('#maplayer').textContent='Map'}};
async function mapSearch(){const q=$('#mapq').value.trim();if(!q||!lmap)return;
 try{const r=await (await fetch('https://nominatim.openstreetmap.org/search?format=json&limit=1&q='+encodeURIComponent(q))).json();
  if(!r.length){$('#mappos').textContent='Not found.';return}lmap.setView([+r[0].lat,+r[0].lon],14)}catch(e){$('#mappos').textContent='Search failed.'}}
$('#mapgo').onclick=mapSearch;$('#mapq').addEventListener('keydown',e=>{if(e.key=='Enter'){e.preventDefault();mapSearch()}});
$('#mapcancel').onclick=()=>$('#mapdlg').style.display='none';
$('#mapdlg').addEventListener('click',e=>{if(e.target.id=='mapdlg')e.target.style.display='none'});
$('#mapuse').onclick=()=>{if(!lpick)return;mf.lat.value=lpick.lat.toFixed(6);mf.lon.value=lpick.lng.toFixed(6);$('#mapdlg').style.display='none';
 const m=$('#mmsg');m.className='';m.textContent='Location set. Click Apply mesh settings to save.'};
async function loadMesh(){const m=await (await fetch('/api/mesh')).json();
 for(const el of mf.elements){if(!el.name||!(el.name in m))continue;
  if(el.name=='path_hash_mode'){el.value=String(m.path_hash_mode);continue}
  if(el.tagName=='SELECT'){const v=String(+m[el.name]);for(const o of el.options)if(+o.text==+v)el.value=o.value}
  else el.value=el.name=='freq'?Number(m.freq).toFixed(3):m[el.name];}
 mf.admin_password.value='';matchPreset();}
mf.addEventListener('submit',async e=>{e.preventDefault();const b={};
 for(const el of mf.elements){if(!el.name)continue;b[el.name]=(el.type=='number'||el.tagName=='SELECT')?Number(el.value):el.value}
 const m=$('#mmsg');m.className='';m.textContent='Applying…';
 const r=await fetch('/api/mesh',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify(b)});const j=await r.json();
 if(!j.ok){m.className='err';m.textContent=j.error||'Failed';return}
 if(!j.ids.length){m.textContent='Nothing changed.';return}
 let bad=false;
 for(const id of j.ids){let q;for(let i=0;i<40;i++){await sleep(150);q=await (await fetch('/api/cli?id='+id)).json();if(q.done)break}
  conAdd('r',q.reply);if(/err/i.test(q.reply))bad=true}
 m.className=bad?'err':'okm';m.textContent=bad?'Some settings were rejected - see the console.':(j.reboot_needed?'Saved. Reboot to apply the radio change.':'Saved.');
 loadMesh();status();});
$('#adv').onclick=async()=>{conAdd('c','> advert');conAdd('r',await runCli('advert'))};
// ---------- observer ----------
const of=$('#of');let ocfg=null;
const TR=[['tcp','TCP'],['tls','TLS'],['ws','WebSocket'],['wss','WebSocket + TLS']],AU=[['none','None'],['password','Username / password'],['token','MeshCore token']];
const opt=(list,v)=>list.map(([k,l])=>`<option value="${k}" ${k==v?'selected':''}>${l}</option>`).join('');
function slotHtml(s,i){const pre=ocfg.presets.map((p,j)=>p.hidden?'':`<option value="${j}" ${j==s.preset?'selected':''}>${esc(p.label)}</option>`).join('');
 return `<details class="slot" data-i="${i}"><summary><span class="dot" id="od${i}"></span><span class="sn">${i+1}. <span class="snm">${esc(s.name||'Host '+(i+1))}</span></span>
 <span class="sh">${esc(s.host)}</span><span class="st" id="os${i}">${s.enabled?'…':'off'}</span></summary><div class="slotbody"><div class="form">
 <div class="chk"><input type="checkbox" data-k="enabled" id="se${i}" ${s.enabled?'checked':''}><label for="se${i}" style="margin:0;color:var(--ink)">Enabled</label></div>
 <div><label>Preset</label><select data-k="preset">${pre}</select></div>
 <div><label>Name</label><input data-k="name" maxlength="23" value="${esc(s.name)}"></div>
 <div><label>Server</label><input data-k="host" data-fixed maxlength="63" value="${esc(s.host)}"></div>
 <div><label>Port</label><input data-k="port" data-fixed type="number" min="1" max="65535" value="${s.port}"></div>
 <div><label>Transport</label><select data-k="transport" data-fixed>${opt(TR,s.transport)}</select></div>
 <div><label>WebSocket path</label><input data-k="path" data-fixed maxlength="23" value="${esc(s.path)}"></div>
 <div><label>Login</label><select data-k="auth" data-fixed>${opt(AU,s.auth)}</select></div>
 <div><label>Token audience</label><input data-k="audience" data-fixed maxlength="63" value="${esc(s.audience)}"></div>
 <div><label>Username</label><input data-k="username" maxlength="47" value="${esc(s.username)}"></div>
 <div><label>Password ${s.password_set?'(set)':''}</label><input data-k="password" type="password" maxlength="71" placeholder="leave blank to keep"></div>
 <div><label>Status topic</label><input data-k="topic_status" maxlength="95" value="${esc(s.topic_status)}" placeholder="${esc(ocfg.default_topic_status)}"></div>
 <div><label>Packets topic</label><input data-k="topic_packets" maxlength="95" value="${esc(s.topic_packets)}" placeholder="${esc(ocfg.default_topic_packets)}"></div>
 </div></div></details>`}
function lockPreset(d){const p=+d.querySelector('[data-k=preset]').value;
 d.querySelectorAll('[data-fixed]').forEach(el=>el.disabled=p>0);
 const a=d.querySelector('[data-k=auth]').value;
 d.querySelector('[data-k=username]').closest('div').style.display=a=='password'?'':'none';
 d.querySelector('[data-k=password]').closest('div').style.display=a=='password'?'':'none';
 d.querySelector('[data-k=audience]').closest('div').style.display=a=='token'?'':'none';
 const t=d.querySelector('[data-k=transport]').value;d.querySelector('[data-k=path]').closest('div').style.display=(t=='ws'||t=='wss')?'':'none';}
function wireSlot(d){const ps=d.querySelector('[data-k=preset]');
 ps.addEventListener('change',()=>{const p=ocfg.presets[+ps.value];if(+ps.value>0){
  d.querySelector('[data-k=host]').value=p.host;d.querySelector('[data-k=port]').value=p.port;d.querySelector('[data-k=transport]').value=p.transport;
  d.querySelector('[data-k=path]').value=p.path;d.querySelector('[data-k=auth]').value=p.auth;d.querySelector('[data-k=audience]').value=p.host;
  const nm=d.querySelector('[data-k=name]');if(!nm.value||ocfg.presets.some(q=>q.label==nm.value))nm.value=p.label;}
  d.querySelector('.sh').textContent=d.querySelector('[data-k=host]').value;d.querySelector('.snm').textContent=d.querySelector('[data-k=name]').value;lockPreset(d)});
 ['auth','transport'].forEach(k=>d.querySelector(`[data-k=${k}]`).addEventListener('change',()=>lockPreset(d)));
 d.querySelector('[data-k=host]').addEventListener('input',e=>d.querySelector('.sh').textContent=e.target.value);
 d.querySelector('[data-k=name]').addEventListener('input',e=>d.querySelector('.snm').textContent=e.target.value||'Host');
 lockPreset(d);}
async function loadObs(){ocfg=await (await fetch('/api/observer')).json();
 for(const n of ['iata','status_minutes','owner_key','owner_email'])of[n].value=ocfg[n];of.enabled.checked=ocfg.enabled;iataLink();
 $('#slots').innerHTML=ocfg.slots.map(slotHtml).join('');document.querySelectorAll('details.slot[data-i]').forEach(wireSlot);obsStatus();}
const kb=n=>Math.round(n/1024)+' KB';
const dur=s=>s<120?s+'s':s<7200?Math.round(s/60)+'m':Math.round(s/3600)+'h';
async function obsStatus(){if(!ocfg)return;try{const s=await (await fetch('/api/observer/status')).json();
 $('#omem').textContent=`Free memory ${kb(s.free_heap)} (largest block ${kb(s.largest_block)}) · ${s.rx} packets heard since boot`;
 s.slots.forEach((x,i)=>{const dot=$('#od'+i),st=$('#os'+i);if(!dot)return;dot.className='dot '+x.state;st.className='st '+x.state;
  st.textContent=x.state=='connected'?`Connected ${dur(x.up_s)} · ${x.sent} sent${x.dropped?' · '+x.dropped+' dropped':''}`:
   x.state=='off'?'off':x.state=='connecting'?'Connecting…':(x.text||x.state)+(x.sent?` · ${x.sent} sent`:'');});
 }catch(e){}}
// MeshMapper regions live at <code>.meshmapper.net: the link opens the map for the code typed
function iataLink(){const c=of.iata.value.trim().toLowerCase(),a=$('#iatalink');
 if(/^[a-z]{3,4}$/.test(c)){a.href=`https://${c}.meshmapper.net`;a.textContent=`${c.toUpperCase()} on MeshMapper ↗`}
 else{a.href='https://meshmapper.net';a.textContent='MeshMapper ↗'}}
of.iata.addEventListener('input',iataLink);
of.addEventListener('submit',async e=>{e.preventDefault();const b={enabled:of.enabled.checked,iata:of.iata.value.trim(),status_minutes:+of.status_minutes.value,owner_key:of.owner_key.value.trim(),owner_email:of.owner_email.value.trim()};
 b.slots=[...document.querySelectorAll('details.slot[data-i]')].map(d=>{const o={};d.querySelectorAll('[data-k]').forEach(el=>{const k=el.dataset.k;
  o[k]=el.type=='checkbox'?el.checked:(el.type=='number'||k=='preset')?Number(el.value):el.value});return o});
 const m=$('#omsg');m.className='';m.textContent='Saving…';
 try{const r=await fetch('/api/observer',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify(b)});const j=await r.json();
  if(j.ok){m.className='okm';m.textContent='Saved. Rebooting — reload in ~15 s.'}else{m.className='err';m.textContent=j.error||'Save failed'}}catch(e){m.className='err';m.textContent='Save failed'}});
async function factoryReset(scope){const what=scope=='all'?'erase EVERYTHING, including the node identity':'reset all gateway settings';
 const c=prompt(`This will ${what} and reboot. Type RESET to confirm.`);if(c!=='RESET')return;
 const m=$('#rsmsg');try{const r=await fetch('/api/factory-reset',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({scope,confirm:c})});const j=await r.json();
  m.className=j.ok?'okm':'err';m.textContent=j.ok?'Resetting… join the Tempest-GW hotspot in ~20 s.':(j.error||'Failed')}catch(e){m.className='err';m.textContent='Failed'}}
$('#rsg').onclick=()=>factoryReset('gateway');$('#rsa').onclick=()=>factoryReset('all');
load();loadMesh();loadObs();status();setInterval(status,5000);setInterval(obsStatus,3000);
</script></body></html>)HTML";
