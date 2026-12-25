#pragma once
// Single-page web UI for the Sensor gateway. Served at "/".

static const char WEB_PAGE_HTML[] PROGMEM = R"HTML(<!doctype html>
<html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Sensor gateway</title>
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
input:disabled,select:disabled{opacity:.55;cursor:not-allowed}
.form{display:grid;grid-template-columns:repeat(auto-fill,minmax(200px,1fr));gap:10px 14px}
.chk{display:flex;align-items:center;gap:8px;font-size:14px;color:var(--ink)}
button{font:inherit;padding:8px 14px;border-radius:6px;border:1px solid var(--acc);background:var(--acc);color:#fff;cursor:pointer}
button.ghost{background:transparent;color:var(--acc)}
.bar{display:flex;flex-wrap:wrap;gap:10px;align-items:center;margin-top:12px}
#msg{font-size:14px}.err{color:var(--bad)}.okm{color:var(--ok)}
.says td:first-child{width:45%}.says code{font-weight:600;white-space:nowrap}
.kw{overflow-wrap:anywhere}@media(max-width:640px){.kw .src{display:none}}
.unsaved{color:#b07a10;font-weight:600}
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
nav{display:flex;flex-wrap:wrap;gap:4px;margin:0 0 14px;border-bottom:1px solid var(--line)}
nav button{background:none;border:0;border-bottom:2px solid transparent;border-radius:0;color:var(--mute);padding:8px 12px}
nav button.on{color:var(--ink);border-color:var(--acc);font-weight:600}
.tab{display:none}.tab.on{display:block}
.gc{width:34px;padding-right:0}.grip{background:none;border:0;padding:10px 8px;margin:0 0 0 -8px;color:var(--mute);cursor:grab;touch-action:none;line-height:0;border-radius:6px}.grip:hover{color:var(--ink)}.grip:focus-visible{outline:2px solid var(--acc)}
.sorting{user-select:none;-webkit-user-select:none}.sorting tr{transition:transform .16s;box-shadow:0 1px var(--line)}.sorting td{border-color:transparent}.sorting .grip{cursor:grabbing}.sorting tr.lift{transition:none;position:relative;z-index:2;background:var(--card);box-shadow:0 4px 16px rgba(0,0,0,.28)}
.pubw{border:2px solid var(--bad);border-radius:8px;padding:12px 14px;margin:0 0 14px;background:color-mix(in srgb,var(--bad) 10%,var(--card))}.pubw b{display:block;color:var(--bad);font-size:18px;margin-bottom:4px}.st.pub{color:var(--bad);font-weight:700}
.warn{border-color:#d39b2a}.warn b{color:#b07a10}
.kw{font:13px ui-monospace,Menlo,Consolas,monospace;color:var(--mute)}
.state{font-weight:600;white-space:nowrap}.old{color:var(--mute);font-weight:400}
.acts{display:flex;flex-wrap:wrap;gap:4px}.acts button,button.sm{padding:3px 10px;font-size:13px}.acts input{width:80px;min-width:0;padding:3px 6px}
.res{font-size:12px;color:var(--mute);min-height:1em}
fieldset{border:1px solid var(--line);border-radius:8px;margin:14px 0 0;padding:10px 12px 12px}legend{font-size:13px;font-weight:600;padding:0 4px}
.cmd{border-top:1px solid var(--line);padding:12px 0}.cmd:first-child{border-top:0;padding-top:2px}
.checks{display:flex;flex-wrap:wrap;gap:6px 16px}
button.del{border-color:var(--bad);background:none;color:var(--bad)}
button:focus-visible,input:focus-visible,select:focus-visible,summary:focus-visible{outline:2px solid var(--acc);outline-offset:1px}
code{font:12.5px ui-monospace,Menlo,Consolas,monospace}
</style></head><body><main>
<header><h1 id="node">Sensor gateway</h1><span id="wifi" class="pill">Wi-Fi</span><span id="hap" class="pill">Home Assistant</span><span id="mq" class="pill">MQTT</span><span id="bat" class="pill" hidden>Battery</span><span id="clk" class="pill">Clock</span></header>
<section class="pubw" id="pubwarn" hidden><b>A bot is running on the Public channel</b>Its replies go to everyone in range and use airtime the whole mesh shares. Please move it to a private or #hashtag channel. <a href="#bots" id="pubgo">Go to the bots</a></section>
<section class="warn" id="pwwarn" hidden><b>Set a new admin password.</b> It's still "password", so commands from the mesh are refused. Change it under Settings, Mesh node.</section>
<nav role="tablist"><button data-tab="ents">Entities</button><button data-tab="bots">Channel bots</button><button data-tab="people">People</button><button data-tab="log">Command log</button><button data-tab="cons">Console</button><button data-tab="settings">Settings</button></nav>

<div class="tab" id="t-ents">
<section><h2>Entities</h2>
<div class="scroll"><table><thead><tr><th class="gc"></th><th>Name</th><th>State</th><th>Test</th><th></th></tr></thead><tbody id="elist"></tbody></table></div>
<p class="note" id="ordnote" hidden>Drag the dots to change the order. The screen on the board follows it.</p>
<div class="bar"><button type="button" id="hanew">Add from Home Assistant</button><button type="button" class="ghost" id="enew">Add a pin or MQTT topic</button><button type="button" class="ghost" id="cnew" hidden>Combine entities</button><span class="note" id="ecount" style="margin:0"></span></div>
</section>
<section id="hap2" hidden><h2>Add from Home Assistant</h2>
<div id="hasetup"><p class="note" style="margin-top:0">Connect to Home Assistant once, under Settings, and then you can pick entities here. No topics or automations needed.</p><div class="bar"><button type="button" id="hago">Go to settings</button></div></div>
<div id="hapick"><div class="form">
<div><label>Search by name (blank = everything)</label><input id="haq" maxlength="39" autocapitalize="off" spellcheck="false" placeholder="tree"></div>
<div><label>Show</label><select id="hak"><option value="control">Things to control</option><option value="read">Sensors and states</option><option value="">Everything</option></select></div>
<div><label>Who can control what I add</label><select id="haw"></select></div>
<div><label>Also put it on channel</label><select id="hab"></select></div>
</div><p class="note" id="hawn"></p>
<div class="bar"><button type="button" id="hafind">Search</button><button type="button" class="ghost" id="haclose">Close</button><span id="hamsg" role="status"></span></div>
<div class="scroll"><table><tbody id="halist"></tbody></table></div></div>
</section>
<form id="ef" hidden><section><h2 id="etitle">Entity</h2>
<div class="form">
<div><label>Connected to</label><select name="source"><option value="ha">Home Assistant</option><option value="mqtt">An MQTT topic</option><option value="pin">A pin on this board</option><option value="combo">Other entities, combined</option></select></div>
<div id="tybox"><label>Type</label><select name="type"><option>switch</option><option>lock</option><option>sensor</option><option>number</option><option>cover</option><option>button</option><option>voltage</option></select></div>
<div><label>Keyword (what people send)</label><input name="keyword" maxlength="15" autocapitalize="off" spellcheck="false" placeholder="shoplights" required></div>
<div><label>Name (shown in replies)</label><input name="name" maxlength="23" placeholder="Shop lights"></div>
</div>
<fieldset id="pinset2"><legend>Pin</legend><div class="form">
<div><label>GPIO</label><select name="gpio"><option>2</option><option>4</option><option>5</option><option>6</option><option>7</option></select></div>
<div class="pvo"><label>Battery type</label><select name="battery"><option value="0">Not a battery, just volts</option><option value="1">12 V lead-acid or AGM</option><option value="2">12 V LiFePO4</option></select></div>
<div class="pvb"><label>Very low under (V)</label><input name="v_vlow" type="number" step="any" min="0"></div>
<div class="pvb"><label>Low under (V)</label><input name="v_low" type="number" step="any" min="0"></div>
<div class="pvb"><label>Charging from (V)</label><input name="v_chg" type="number" step="any" min="0"></div>
<div class="pvo"><label>What a multimeter reads now (V) <span id="calset"></span></label><input name="meter_v" type="number" step="any" min="0" max="100" placeholder="12.63"></div>
<div class="pno"><label id="lowl">On means</label><select name="pin_low"><option value="0"></option><option value="1"></option></select></div>
<div class="psw"><label>When the board starts</label><select name="pin_boot"><option value="0">Off</option><option value="1">On</option><option value="2">Same as before</option></select></div>
<div class="psw"><label>Turn off by itself after (seconds, 0 = never)</label><input name="auto_off_s" type="number" min="0" max="43200"></div>
<div class="pbt"><label>Press lasts (milliseconds)</label><input name="pulse_ms" type="number" min="50" max="10000"></div>
<div class="chk"><input type="checkbox" name="pin_share" id="psh"><label for="psh" style="margin:0;color:var(--ink)">Also share it with Home Assistant</label></div>
</div><p class="note" id="pnote"></p></fieldset>
<fieldset id="stset"><legend>State</legend><div class="form">
<div class="mq hq"><label id="stl">State topic</label><input name="state_topic" maxlength="95" autocapitalize="off" spellcheck="false"></div>
<div class="mq hq"><label id="jkl">JSON key (blank = whole payload)</label><input name="json_key" maxlength="47" autocapitalize="off" spellcheck="false" placeholder="state or sensor.temp"></div>
<div class="mq hq"><label>Units</label><input name="units" maxlength="7" placeholder="°F"></div>
<div class="mq hq"><label>Decimals</label><select name="decimals"><option value="-1">As received</option><option>0</option><option>1</option><option>2</option><option>3</option></select></div>
<div class="mq"><label>Mark as old after (min, 0 = never)</label><input name="stale_min" type="number" min="0" max="10080"></div>
<div id="sfbox"><label>State comes from</label><select name="state_from"></select></div>
<div><label>Who can read it</label><select name="read_level"></select></div>
</div></fieldset>
<fieldset id="ctl"><legend>Control</legend>
<div class="chk mq hq"><input type="checkbox" name="writable" id="ew"><label for="ew" style="margin:0;color:var(--ink)">Allow commands</label></div>
<div id="ctlbody"><div class="form" style="margin-top:10px">
<div class="mq"><label>Command topic</label><input name="cmd_topic" maxlength="95" autocapitalize="off" spellcheck="false"></div>
<div><label>Who can control it</label><select name="write_level"></select></div>
<div><label>Extra step</label><select name="guard"><option value="0">None</option><option value="1">PIN</option><option value="2">Confirm ("yes 42")</option></select></div>
<div id="pinbox"><label>PIN, 4–8 digits <span id="pinset"></span></label><input name="pin" inputmode="numeric" maxlength="8" autocomplete="off"></div>
<div class="mq hq" id="tmbox"><label>Wait for confirmation (seconds)</label><input name="timeout_s" type="number" min="2" max="60"></div>
<div class="num"><label>Lowest number</label><input name="num_min" type="number" step="any"></div>
<div class="num"><label>Highest number</label><input name="num_max" type="number" step="any"></div>
<div class="num"><label>Number payload (blank = just the number)</label><input name="num_payload" maxlength="47" autocapitalize="off" spellcheck="false" placeholder='{"brightness":{value}}'></div>
</div>
<p class="note" id="wnote"></p></div></fieldset>
<datalist id="stl2"></datalist><fieldset id="cset"><legend>Commands</legend><div id="cmds"></div>
<div class="bar" style="margin-top:0"><button type="button" class="ghost sm" id="cadd">Add command</button></div>
<p class="note">Leave a reply blank to answer with the state. {state} puts the state into your own words. If something goes wrong, people always get the standard message instead of yours.</p></fieldset>
<fieldset id="peep"><legend>Listed people for this entity</legend><div class="checks" id="epeople"></div></fieldset>
<fieldset id="vset"><legend id="vlegend">Values</legend><div class="scroll"><table><thead><tr><th>Word</th><th class="vp" id="vph">Payload to send</th><th>State when true</th><th class="vg">Extra step</th><th></th></tr></thead><tbody id="vals"></tbody></table></div>
<div class="bar" style="margin-top:8px"><button type="button" class="ghost sm" id="vadd">Add value</button></div><p class="note" id="vnote"></p></fieldset>
<fieldset><legend id="aslegend">Also show it</legend><div class="form">
<div class="chk"><input type="checkbox" name="oled" id="eo"><label for="eo" style="margin:0;color:var(--ink)">On the screen</label></div>
<div id="lppbox"><label>In telemetry as</label><select name="lpp_type"><option value="none">Not in telemetry</option><option>temperature</option><option>humidity</option><option>pressure</option><option>voltage</option><option>current</option><option>power</option><option>energy</option><option>percentage</option><option>luminosity</option><option>analog</option><option>generic</option><option>distance</option><option>direction</option><option>concentration</option><option>switch</option></select></div>
<div id="lppch"><label>Telemetry channel (2–255)</label><input name="lpp_channel" type="number" min="0" max="255"></div>
</div><p class="note" id="lppnote">Temperature is sent as °C and pressure as hPa; apps convert. Point the entity at a topic in those units.</p></fieldset>
<fieldset id="alset"><legend>Alerts</legend><div id="als"></div>
<div class="bar" style="margin-top:0"><button type="button" class="ghost sm" id="aladd">Add alert</button></div>
<p class="note">Sends a message by itself when the number crosses the limit. Blank message = name, state and limit. In your own text, {state}, {name} and {limit} get filled in. To message a person, add them under People first, and have them log in to this node once so it can tell whether the message arrived.</p></fieldset>
<div style="margin-top:14px"><label for="enote">Notes (only shown on this page)</label><input name="note" id="enote" maxlength="79" placeholder="Wiring, location, date fitted"></div>
<div class="bar"><button type="submit">Save entity</button><button type="button" class="ghost" id="ecancel">Cancel</button><button type="button" class="del" id="edel">Delete</button><span id="emsg"></span></div>
</section></form>
</div>

<div class="tab" id="t-bots"><section><h2>Channel bots</h2>
<p class="note" style="margin:0 0 6px">A bot listens on one channel. Tick the entities people there can use; each answers to its own keyword.</p>
<p class="note" style="margin:0 0 6px">On a channel nobody can prove who they are: the sender's name is just text. Use a private channel for control, and treat its key like a house key.</p>
<div id="bots"></div></section></div>

<div class="tab" id="t-people"><section><h2>People</h2>
<p class="note" style="margin:0 0 8px">Public keys that count as "listed people". They're recognised once logged in to this node, by DM or Command Line, never on a channel.</p>
<div class="scroll"><table><thead><tr><th>Name</th><th>Public key (64 hex)</th><th></th></tr></thead><tbody id="plist"></tbody></table></div>
<div class="bar"><button type="button" id="psave">Save people</button><button type="button" class="ghost" id="padd">Add person</button><span id="pmsg"></span></div></section></div>

<div class="tab" id="t-log"><section><h2>Command log</h2>
<div class="scroll"><table><thead><tr><th>When</th><th>Who</th><th>Command</th><th>Via</th><th>Result</th></tr></thead><tbody id="llist"></tbody></table></div>
<p class="note">The last 44 commands. Kept through reboots, not power cuts; Home Assistant can keep the full history from the "Last command" sensor. Names on channels are whatever the sender typed.</p></section></div>

<div class="tab" id="t-cons"><section><h2>Console</h2>
<div id="con"><span class="h">Any MeshCore command works here, same as the serial monitor. So do entity commands: list, shoplights, shoplights.on</span>
</div>
<form id="cf" class="crow"><input id="ci" autocomplete="off" autocapitalize="off" spellcheck="false" placeholder="command"><button type="submit">Run</button></form>
<div class="chips"><button type="button" class="ghost" data-c="ver">ver</button><button type="button" class="ghost" data-c="get radio">get radio</button><button type="button" class="ghost" data-c="get tx">get tx</button><button type="button" class="ghost" data-c="clock">clock</button><button type="button" class="ghost" data-c="advert">advert</button><button type="button" class="ghost" data-c="list">list</button><button type="button" class="ghost" data-c="mqtt">mqtt</button><button type="button" class="ghost" data-c="wifi">wifi</button><button type="button" class="ghost" data-c="stats-radio">stats-radio</button><button type="button" class="ghost" data-c="region">region</button><button type="button" class="ghost" data-c="reboot">reboot</button></div>
</section></div>

<div class="tab" id="t-settings">
<form id="f">
<section><h2>Wi-Fi</h2><div class="form">
<div><label>Network name (SSID)</label><input name="wifi_ssid" maxlength="32"></div>
<div><label>Password <span id="wpset"></span></label><input name="wifi_pass" type="password" maxlength="64" placeholder="leave blank to keep"></div>
<div><label>Time zone</label><select id="tzsel"></select></div>
<div id="tzcustom"><label>Time zone (POSIX string)</label><input name="tz" maxlength="47"></div>
<div><label>NTP server 1</label><input name="ntp1" maxlength="63" placeholder="pool.ntp.org"></div>
<div><label>NTP server 2 (optional)</label><input name="ntp2" maxlength="63" placeholder="time.nist.gov"></div>
</div>
<p class="note">For outages, point NTP server 1 at something in the house (your router or Home Assistant), so the clock is right after a power cut with no internet.</p></section>

<section id="s-ha"><h2>Home Assistant</h2><div class="form">
<div class="chk"><input type="checkbox" name="ha_enabled" id="hae"><label for="hae" style="margin:0;color:var(--ink)">Connect to Home Assistant</label></div>
<div><label>Address</label><input name="ha_host" maxlength="79" autocapitalize="off" spellcheck="false" placeholder="192.168.1.5:8123"></div>
<div><label>Access token <span id="htset"></span></label><input name="ha_token" type="password" maxlength="255" autocomplete="off" placeholder="leave blank to keep"></div>
</div><p class="note">To get a token, in Home Assistant: <b>1.</b> Settings → People → Users → Add user, say "Mesh gateway". Leave Administrator off and allow local access only. <b>2.</b> Log in as that user in a private window, click its name at the bottom left → Security → Long-lived access tokens → Create token. <b>3.</b> Paste it here. Your own token works too, but it would give this board everything you can do. Use the IP address, so it still works when the internet is down.</p></section>

<section><h2>MQTT broker (optional)</h2><p class="note" style="margin:0 0 10px">Only needed to share pins and this node's status with Home Assistant, or to use your own topics.</p><div class="form">
<div class="chk"><input type="checkbox" name="mqtt_enabled" id="me"><label for="me" style="margin:0;color:var(--ink)">Enable MQTT</label></div>
<div><label>Host</label><input name="mqtt_host" maxlength="63" placeholder="192.168.1.10"></div>
<div><label>Port</label><input name="mqtt_port" type="number" min="1" max="65535"></div>
<div><label>Username</label><input name="mqtt_user" maxlength="32" autocapitalize="off"></div>
<div><label>Password <span id="mpset"></span></label><input name="mqtt_pass" type="password" maxlength="64" placeholder="leave blank to keep"></div>
<div><label>Client ID</label><input name="mqtt_client_id" maxlength="32"></div>
<div><label>This node's base topic</label><input name="base_topic" maxlength="47"></div>
<div class="chk"><input type="checkbox" name="discovery" id="di"><label for="di" style="margin:0;color:var(--ink)">Show this node in Home Assistant</label></div>
<div><label>Discovery prefix</label><input name="disc_prefix" maxlength="23"></div>
</div><p class="note">Use the broker's IP address: names may not resolve when the internet is down. From the app's Command Line: <code>mqtt host 192.168.1.10</code>, <code>mqtt user</code>, <code>mqtt pass</code>, <code>mqtt on</code>, then <code>mqtt apply</code>.</p></section>

<section><h2>Mesh commands</h2><div class="form">
<div class="chk"><input type="checkbox" name="dm_enabled" id="dme"><label for="dme" style="margin:0;color:var(--ink)">Answer DMs from people logged in</label></div>
<div><label>Requests per minute, per person or channel</label><input name="rate_per_min" type="number" min="1" max="60"></div>
</div><p class="note">Some third-party software can send a DM to a sensor node. The official MeshCore app can't at the moment, so there admins use the Command Line and everyone else uses a channel bot.</p></section>

<section><h2>Screen</h2><div class="form">
<div><label>Info page after waking (seconds)</label><input name="oled_info_s" type="number" min="1" max="255"></div>
<div><label>Each entity (seconds)</label><input name="oled_page_s" type="number" min="1" max="60"></div>
<div><label>Cycle for (minutes, 0 = never blank)</label><input name="oled_scroll_min" type="number" min="0" max="240"></div>
<div><label>Dimmed brightness (1–255, full is 207)</label><input name="oled_dim" type="number" min="1" max="255"></div>
<div class="chk"><input type="checkbox" name="oled_control" id="oct"><label for="oct" style="margin:0;color:var(--ink)">Holding PRG switches what's on the screen</label></div>
</div><p class="note">Press <b>PRG</b> to wake the screen, then to step through your entities. Double-tap it for the Wi-Fi and battery page. Hold it to switch the one showing. On the Wi-Fi page, holding it powers the board off; RST starts it again. Untick the box if other people can reach the board.</p></section>
<div class="bar" style="margin:0 0 14px"><button type="submit">Save &amp; reboot</button><button type="button" class="ghost" id="rb">Reboot</button><span id="msg"></span></div>
</form>
<form id="mf">
<section><h2>Mesh node</h2><div class="form">
<div><label>Node name</label><input name="name" maxlength="31"></div>
<div><label>Radio preset</label><select id="preset"><option value="">Custom</option></select></div>
<div><label>Frequency, MHz</label><input name="freq" type="number" step="0.001"></div>
<div><label>Bandwidth, kHz</label><select name="bw"><option>7.8</option><option>10.4</option><option>15.6</option><option>20.8</option><option>31.25</option><option>41.7</option><option>62.5</option><option>125</option><option>250</option><option>500</option></select></div>
<div><label>Spreading factor</label><select name="sf"><option>5</option><option>6</option><option>7</option><option>8</option><option>9</option><option>10</option><option>11</option><option>12</option></select></div>
<div><label>Coding rate (4/x)</label><select name="cr"><option>5</option><option>6</option><option>7</option><option>8</option></select></div>
<div><label>TX power, dBm</label><input name="tx" type="number" min="-9" max="22"></div>
<div><label>Path hash size</label><select name="path_hash"><option value="1">1 byte</option><option value="2">2 bytes</option><option value="3">3 bytes</option></select></div>
<div><label>Latitude</label><input name="lat" type="number" step="0.000001"></div>
<div><label>Longitude</label><input name="lon" type="number" step="0.000001"></div>
<div><label>Local advert every (min, 0 = off)</label><input name="advert_interval" type="number" min="0" max="240"></div>
<div><label>Flood advert every (hours, 0 = off)</label><input name="flood_advert_interval" type="number" min="0" max="168"></div>
<div><label>Guest password (blank = none)</label><input name="guest_password" maxlength="15"></div>
<div><label>New admin password</label><input name="admin_password" type="password" maxlength="15" placeholder="leave blank to keep"></div>
</div>
<div class="bar"><button type="submit">Apply mesh settings</button><button type="button" class="ghost" id="adv">Send advert</button><span id="mmsg"></span></div>
<p class="note"><b>Path hash size</b> is how each repeater marks messages this node sends. Use what your mesh uses. 2 or 3 bytes tell repeaters apart better, but repeaters with firmware older than 1.14 drop those messages, and they can go fewer hops (1 byte: 64, 2 bytes: 32, 3 bytes: 21).</p>
<p class="note">Radio changes take effect after a reboot. A new admin password also changes the web login and the set-up hotspot password.</p></section>
</form>
</div>
<footer><span id="ver">Sensor gateway</span> · Firmware update: <a href="/update">/update</a> · login <code>admin</code> / node admin password</footer>
</main>
<script>
const $=s=>document.querySelector(s),$$=s=>[...document.querySelectorAll(s)],f=$('#f'),ef=$('#ef'),mf=$('#mf');
const esc=s=>String(s??'').replace(/[&<>"]/g,c=>({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;'}[c]));
const age=s=>s==null?'':s<90?s+'s':s<5400?Math.round(s/60)+'m':s<172800?Math.round(s/3600)+'h':Math.floor(s/86400)+'d';
const sleep=ms=>new Promise(r=>setTimeout(r,ms));
const get=async u=>(await fetch(u)).json();
const post=async(u,b)=>{try{return await (await fetch(u,{method:'POST',headers:{'Content-Type':'application/json','X-Gateway':'1'},body:JSON.stringify(b||{})})).json()}catch(e){return{ok:false,error:"Couldn't reach the node"}}};
function say(id,ok,txt){const m=$(id);m.className=ok===null?'':ok?'okm':'err';m.textContent=txt}
const LEVELS=['Anyone, channels + logins','Guests, no channels','Listed + admins, no channels','Admins only, no channels'];
let ents=[],people=[],bots=[],cfg={},cur=null,sig='',haOn=false;

// ---------- tabs ----------
function tab(n){$$('nav button').forEach(b=>{b.classList.toggle('on',b.dataset.tab==n);b.setAttribute('aria-selected',b.dataset.tab==n)});$$('.tab').forEach(t=>t.classList.toggle('on',t.id=='t-'+n));
 history.replaceState(null,'','#'+n);if(n=='log')loadLog();if(n=='bots')loadBots();if(n=='people')loadPeople()}
$$('nav button').forEach(b=>b.onclick=()=>tab(b.dataset.tab));

// ---------- status ----------
function pill(el,txt,ok){el.textContent=txt;el.className='pill '+(ok===true?'ok':ok===false?'bad':'')}
const MERR={'-4':'timed out','-3':'connection lost','-2':"can't reach the broker",'2':'client ID rejected','4':'wrong username or password','5':'not authorized'};
async function status(){
 try{const s=await get('/api/status');
 $('#node').textContent=s.node||'Sensor gateway';document.title=s.node||'Sensor gateway';
 $('#ver').textContent=`Sensor gateway v${s.version} (MeshCore ${s.meshcore_version}) · ${Math.round(s.heap/1024)} KB free${s.bad_restart?` · last restart: ${s.bad_restart}`:''}`;
 const w=s.wifi,m=s.mqtt,h=s.ha;haOn=h.enabled;pill($('#hap'),h.enabled?(h.connected?'Home Assistant connected':'Home Assistant: '+h.status):'Home Assistant off',h.enabled?h.connected:null);pill($('#wifi'),w.connected?`Wi-Fi ${w.ssid} · ${w.ip} · ${w.rssi} dBm`:(w.ap?`Set-up hotspot ${w.ap}`:'Wi-Fi down'),w.connected);
 $('#bat').hidden=s.battery_pct<0;pill($('#bat'),`Battery ${s.battery_pct}% · ${(s.battery_mv/1000).toFixed(2)} V`,s.battery_pct>20);
 pill($('#clk'),s.time?s.local_time:'Clock not set',!!s.time);
 pill($('#mq'),!m.enabled?'MQTT off':m.connected?'MQTT connected':'MQTT: '+(MERR[m.error]||'connecting'),m.enabled?m.connected:null);
 $('#pwwarn').hidden=!s.default_password;$('#pubwarn').hidden=!s.on_public;
 }catch(e){pill($('#wifi'),'Node not answering',false)}
 try{await loadEnts();if($('#t-log').classList.contains('on'))loadLog()}catch(e){}}

// ---------- entity table ----------
function stateHtml(e){return !e.has_state?'<span class="old">–</span>':`<span class="state">${esc(e.state)}</span>${e.valid?` <span class="old">${age(e.age_s)}</span>`:''}`}
function actsHtml(e){if(!e.writable)return '<span class="old">read-only</span>';
 return (e.words||[]).map(w=>`<button type="button" class="ghost" data-cmd="${esc(e.keyword+'.'+w)}">${esc(w)}</button>`).join('')+
 (e.type=='number'?`<input type="number" step="any" min="${e.min}" max="${e.max}" aria-label="${esc(e.name)} value" placeholder="${e.min}–${e.max}"><button type="button" class="ghost" data-num="${esc(e.keyword)}">set</button>`:'')}
async function loadEnts(){const v=ordV,got=(await get('/api/entities')).entities;if(got.length==ents.length&&(sorting||v!=ordV))return;ents=got;
 const s=JSON.stringify(ents.map(e=>[e.note,e.gpio,e.ha,e.i,e.keyword,e.name,e.words,e.writable,e.min,e.max,e.type]));
 if(s!=sig){sig=s;$('#cnew').hidden=!ents.some(e=>e.writable&&!e.parts);$('#ordnote').hidden=ents.length<2;$('#elist').innerHTML=ents.map(e=>`<tr data-i="${e.i}"><td class="gc">${ents.length>1?`<button type="button" class="grip" aria-label="Move ${esc(e.name)}: drag, or use the up and down arrow keys"><svg width="12" height="18" fill="currentColor"><circle cx="3" cy="3" r="1.7"/><circle cx="9" cy="3" r="1.7"/><circle cx="3" cy="9" r="1.7"/><circle cx="9" cy="9" r="1.7"/><circle cx="3" cy="15" r="1.7"/><circle cx="9" cy="15" r="1.7"/></svg></button>`:''}</td><td>${esc(e.name)}<br><span class="kw">${esc(e.keyword)}${e.parts?' · combined':e.gpio?` · GPIO ${e.gpio}`:e.ha?`<span class="src"> · ${esc(e.ha)}</span>`:''}</span>${e.note?`<br><span class="old" style="font-size:13px">${esc(e.note)}</span>`:''}</td><td id="st${e.i}"></td><td><div class="acts">${actsHtml(e)}</div><div class="res" id="rs${e.i}" role="status"></div></td><td><button type="button" class="ghost sm" data-edit="${e.i}">Edit</button></td></tr>`).join('')||'<tr><td colspan="5" class="old">None yet. Add something from Home Assistant to get started.</td></tr>';
  $$('#elist .grip').forEach(wireGrip);
  $$('#elist [data-edit]').forEach(b=>b.onclick=()=>edit(+b.dataset.edit));
  $$('#elist [data-cmd]').forEach(b=>b.onclick=()=>test(b,b.dataset.cmd));
  $$('#elist [data-num]').forEach(b=>b.onclick=()=>{const v=b.previousElementSibling.value;if(v!=='')test(b,b.dataset.num+'.'+v)});}
 ents.forEach(e=>{const c=$('#st'+e.i);if(c)c.innerHTML=stateHtml(e)});$('#ecount').textContent=`${ents.length} of 32 used`}
// drag to reorder. `sorting` keeps the regular refresh from redrawing the list meanwhile
let sorting=false,ordT=0,ordV=0;
function saveOrder(){sorting=true;clearTimeout(ordT);ordT=setTimeout(async()=>{const r=await post('/api/order',{order:$$('#elist tr').map(t=>+t.dataset.i)});sorting=false;ordV++;if(!r.ok)$('#ecount').textContent=r.error||"Couldn't save the order";sig='';const g=document.activeElement&&document.activeElement.closest?.('#elist tr');const i=g&&document.activeElement.classList.contains('grip')?g.dataset.i:null;await loadEnts();if(i!=null)$(`#elist tr[data-i="${i}"] .grip`)?.focus()},500)}
function wireGrip(g){const tr=g.closest('tr'),body=$('#elist');
 g.onkeydown=e=>{const up=e.key=='ArrowUp';if(!up&&e.key!='ArrowDown')return;e.preventDefault();const o=up?tr.previousElementSibling:tr.nextElementSibling;if(!o)return;up?o.before(tr):o.after(tr);g.focus();saveOrder()};
 g.onpointerdown=e=>{if(e.button)return;e.preventDefault();clearTimeout(ordT);sorting=true;g.setPointerCapture(e.pointerId);
  const rows=$$('#elist tr'),from=rows.indexOf(tr),h=tr.offsetHeight,box=rows.map(r=>({t:r.offsetTop,h:r.offsetHeight})),y0=e.clientY+scrollY;let to=from,cy=e.clientY,raf=0;
  body.classList.add('sorting');tr.classList.add('lift');
  const place=()=>{const last=box.length-1,dy=Math.max(box[0].t-box[from].t,Math.min(cy+scrollY-y0,box[last].t+box[last].h-box[from].t-h)),top=box[from].t+dy;tr.style.transform=`translateY(${dy}px)`;to=from;
   rows.forEach((r,i)=>{if(i==from)return;const mid=box[i].t+box[i].h/2;let s=0;if(i>from&&top+h>mid){s=-h;to=Math.max(to,i)}if(i<from&&top<mid){s=h;to=Math.min(to,i)}r.style.transform=s?`translateY(${s}px)`:''})};
  const edge=()=>{const v=cy<70?-9:cy>innerHeight-70?9:0;if(v){scrollBy(0,v);place()}raf=requestAnimationFrame(edge)};raf=requestAnimationFrame(edge);
  g.onpointermove=e=>{cy=e.clientY;place()};
  const end=ok=>{cancelAnimationFrame(raf);g.onpointermove=g.onpointerup=g.onpointercancel=null;body.classList.remove('sorting');tr.classList.remove('lift');rows.forEach(r=>r.style.transform='');
   if(ok&&to!=from){to>from?rows[to].after(tr):rows[to].before(tr);saveOrder()}else sorting=false};
  g.onpointerup=()=>end(true);g.onpointercancel=()=>end(false)}}
async function test(b,cmd){const e=ents.find(x=>x.keyword==cmd.split('.')[0]);if(e&&e.guard&&!confirm(`Send ${cmd}?`))return;
 const r=$('#rs'+e.i);b.disabled=true;r.textContent='Sending…';r.textContent=await runCli(cmd,(65));b.disabled=false;loadEnts()}

// ---------- entity editor ----------
const DEF={switch:[['on','ON','on'],['off','OFF','off']],lock:[['lock','LOCK','locked'],['unlock','UNLOCK','unlocked',1]],
 cover:[['open','OPEN','open'],['close','CLOSE','closed'],['stop','STOP','*']],button:[['press','PRESS','']],number:[],sensor:[],voltage:[]};
const DEFTIME={cover:30};
function valRow(v){const tr=document.createElement('tr');tr.innerHTML=`<td><input data-v="word" maxlength="11" autocapitalize="off" spellcheck="false" aria-label="Word" value="${esc(v[0])}"></td><td class="vp"><input data-v="payload" maxlength="47" autocapitalize="off" spellcheck="false" aria-label="Payload" value="${esc(v[1])}"></td><td><input data-v="state" maxlength="23" autocapitalize="off" spellcheck="false" aria-label="State" value="${esc(v[2])}"></td><td class="vg"><input type="checkbox" data-v="guarded" aria-label="Extra step" ${v[3]?'checked':''}></td><td><button type="button" class="ghost sm">Remove</button></td>`;
 tr.querySelector('button').onclick=()=>{tr.remove();sync()};$('#vals').appendChild(tr)}
const vals=()=>$$('#vals tr').map(tr=>{const g=k=>tr.querySelector(`[data-v=${k}]`);return{word:g('word').value.trim(),payload:g('payload').value.trim(),state:g('state').value.trim(),guarded:g('guarded').checked}});
const same=(t)=>JSON.stringify(vals().map(v=>[v.word,v.payload,v.state]))==JSON.stringify(DEF[t].map(v=>v.slice(0,3)));
// a combined entity's commands: each is a small card
const runOpts=(sel,none)=>`<option value="">${none}</option>`+ents.filter(e=>e.writable&&!e.parts&&(!cur.used||e.i!=cur.i)).map(e=>`<optgroup label="${esc(e.name)}">${(e.words||[]).map(w=>{const v=e.keyword+'.'+w;return`<option ${v==sel?'selected':''}>${esc(v)}</option>`}).join('')}</optgroup>`).join('');
let cid=0;
function cmdCard(v){const d=document.createElement('div'),n=++cid,r=v.run||[],two=r.length>1;d.className='cmd';d.innerHTML=`<div class="form">
<div><label for="cw${n}">People send</label><input id="cw${n}" data-c="word" maxlength="11" autocapitalize="off" spellcheck="false" value="${esc(v.word||'')}" placeholder="open"></div>
<div><label for="cr${n}">It runs</label><select id="cr${n}" data-c="run">${runOpts(two?r[1]:r[0],'Pick a command')}</select></div>
<div><label for="cf${n}">But first (optional)</label><select id="cf${n}" data-c="first">${runOpts(two?r[0]:'','Nothing')}</select></div>
<div class="cst"><label for="ca${n}">Reply</label><select id="ca${n}" data-c="wait"><option value="1">Once the state says it's done</option><option value="0" ${v.wait===false?'selected':''}>Straight away</option></select></div>
<div class="cst cdn"><label for="cd${n}">Done when the state says</label><input id="cd${n}" data-c="state" maxlength="23" list="stl2" autocapitalize="off" spellcheck="false" value="${esc(v.state||'')}"></div>
<div><label for="cp${n}">Reply text (optional)</label><input id="cp${n}" data-c="payload" maxlength="47" value="${esc(v.payload||'')}"></div>
<div class="chk cg"><input type="checkbox" data-c="guarded" id="cg${n}" ${v.guarded?'checked':''}><label for="cg${n}" style="margin:0;color:var(--ink)">Needs the extra step</label></div></div>
<button type="button" class="ghost sm" style="margin-top:8px">Remove</button>`;d.querySelector('button').onclick=()=>{d.remove();sync()};$('#cmds').appendChild(d)}
const BLIM={1:[11.6,12.1,13.1],2:[12,12.8,13.7]};
function battLimits(){const l=BLIM[ef.battery.value]||['','',''];ef.v_vlow.value=l[0];ef.v_low.value=l[1];ef.v_chg.value=l[2]}
// alerts: a card each
let aid=0;
function alCard(a,k){const d=document.createElement('div'),n=++aid,f=(l,h)=>`<div><label>${l}</label>${h}</div>`,volt=ef.type.value=='voltage';d.className='cmd';if(k!=null)d.dataset.n=k;
 const to=bots.map((b,i)=>b.enabled&&!isPub(b.channel,b.key_hex)?`<option value="b${i}">Channel: ${esc(b.channel)}</option>`:'').join('')+people.map(p=>`<option value="p${p.i}">DM: ${esc(p.name)}</option>`).join('');
 d.innerHTML=`<div class="form">${f('When it goes','<select data-a="above"><option value="0">Below</option><option value="1">Above</option></select>')}
${f('Limit',`<input data-a="limit" type="number" step="any" value="${a.limit??''}" placeholder="${volt?'12.1':''}">`)}
${f('For at least (seconds)',`<input data-a="hold_s" type="number" min="0" max="3600" value="${a.hold_s??30}">`)}
${f('Send to',`<select data-a="to"><option value="">Pick who gets it</option>${to}</select>`)}
${f('Message (optional)',`<input data-a="text" maxlength="79" value="${esc(a.text||'')}" placeholder="{name}: {state}">`)}
${f('Repeat how many times (0 = never)',`<input data-a="repeats" type="number" min="0" max="100" value="${a.repeats??0}">`)}
<div class="arp"><label>Minutes between repeats</label><input data-a="every_min" type="number" min="1" max="10080" value="${a.every_min??60}"></div>
${f('Back to normal once past the limit by',`<input data-a="margin" type="number" step="any" min="0" value="${a.margin??(volt?0.3:1)}">`)}
<div class="chk"><input type="checkbox" data-a="tell_back" id="ab${n}" ${a.tell_back?'checked':''}><label for="ab${n}" style="margin:0;color:var(--ink)">Also say when it's back to normal</label></div></div>
<div class="bar" style="margin-top:8px"><button type="button" class="ghost sm" data-t>Send a test</button><button type="button" class="ghost sm" data-r>Remove</button><span class="note" style="margin:0">${a.on?'Limit crossed now':''}</span></div>`;
 const q=x=>d.querySelector(`[data-a=${x}]`);q('above').value=a.above?'1':'0';q('to').value=a.to||'';const rp=()=>d.querySelector('.arp').style.display=+q('repeats').value>0?'':'none';rp();q('repeats').oninput=rp;d.addEventListener('input',()=>{delete d.dataset.n});
 d.querySelector('[data-r]').onclick=()=>{d.remove();$$('#als .cmd').forEach(x=>{delete x.dataset.n});sync()};
 d.querySelector('[data-t]').onclick=async()=>{const m=d.querySelector('.bar .note');if(d.dataset.n==null){m.textContent='Save the entity first, then test';return}const r=await post('/api/alert-test',{i:cur.i,n:+d.dataset.n});m.textContent=r.ok?'Test on its way':r.error||'Failed'};
 $('#als').appendChild(d)}
const almsgs=()=>$$('#als .cmd').map(d=>{const q=x=>d.querySelector(`[data-a=${x}]`),o={above:q('above').value=='1',to:q('to').value,text:q('text').value.trim(),tell_back:q('tell_back').checked};if(q('limit').value!=='')o.limit=+q('limit').value;['hold_s','repeats','every_min','margin'].forEach(k=>o[k]=+q(k).value);return o});
const canAlert=()=>['voltage','number','sensor'].includes(ef.type.value)&&ef.source.value!='combo'&&!(ef.source.value=='pin'&&ef.type.value!='voltage');
$('#aladd').onclick=()=>{alCard({});sync()};
const cmds=()=>$$('#cmds .cmd').map(d=>{const g=k=>d.querySelector(`[data-c=${k}]`),w=g('word').value.trim().toLowerCase(),wait=ef.state_from.value!='-1'&&g('wait').value=='1';return{word:w,run:[g('first').value,g('run').value].filter(Boolean),wait,state:wait?g('state').value.trim():'',payload:g('payload').value.trim(),guarded:g('guarded').checked,main:g('run').value}});
$('#cadd').onclick=()=>{cmdCard({});sync()};
$('#cnew').onclick=()=>edit(-1,true);
function sync(){const combo=ef.source.value=='combo';if(combo)syncCombo();else syncOne();
 $('#cset').hidden=$('#sfbox').hidden=!combo;$('#tybox').hidden=$('#lppbox').hidden=combo;$('#stset').hidden=combo?false:$('#stset').hidden;$('#alset').hidden=!canAlert();$('#aladd').disabled=$$('#als .cmd').length>=6}
function syncCombo(){const has=ef.state_from.value!='-1',src=ents.find(e=>e.i==ef.state_from.value);
 $('#pinset2').hidden=$('#vset').hidden=true;$('#ctl').hidden=$('#ctlbody').hidden=false;$$('.mq,.num').forEach(x=>x.style.display='none');$('#lppch').style.display=$('#lppnote').style.display='none';
 $('#stl2').innerHTML=[...new Set(((src||{}).states||[]).map(x=>x.toLowerCase()))].map(x=>`<option value="${esc(x)}">`).join('');
 const cs=$$('#cmds .cmd');let waits=false;cs.forEach(d=>{const w=has&&d.querySelector('[data-c=wait]').value=='1';waits=waits||w;d.querySelectorAll('.cst').forEach(x=>x.style.display=has?'':'none');d.querySelector('.cdn').style.display=w?'':'none';d.querySelector('.cg').style.display=ef.guard.value=='0'?'none':''});
 $('#tmbox').style.display=waits?'':'none';$('#cadd').disabled=cs.length>=6;$('#pinbox').style.display=ef.guard.value=='1'?'':'none';
 $('#peep').hidden=!(people.length&&(ef.read_level.value=='2'||ef.write_level.value=='2'));wnote()}
function syncOne(){const pin=ef.source.value=='pin';
 [...ef.type.options].forEach(o=>{o.disabled=o.hidden=pin?!['switch','button','sensor','voltage'].includes(o.text):o.text=='voltage'});if(ef.type.selectedOptions[0]?.disabled)ef.type.value='switch';
 const t=ef.type.value,volt=t=='voltage',sensor=t=='sensor'||volt,w=(pin||ef.writable.checked)&&!sensor;
 $('#pinset2').hidden=!pin;const hs=ef.source.value=='ha';$$('.mq').forEach(x=>x.style.display=pin||(hs&&!x.classList.contains('hq'))?'none':'');
 $('#stl').textContent=hs?'Home Assistant entity':'State topic';$('#jkl').textContent=hs?'Attribute (blank = the state)':'JSON key (blank = whole payload)';$('#vph').textContent=hs?'Action':'Payload to send';
 ef.source.options[0].disabled=!cur.used||cur.source!='ha';$$('.psw').forEach(x=>x.style.display=t=='switch'?'':'none');$$('.pbt').forEach(x=>x.style.display=t=='button'?'':'none');
 $$('.pvo').forEach(x=>x.style.display=volt?'':'none');$$('.pvb').forEach(x=>x.style.display=volt&&ef.battery.value!='0'?'':'none');$$('.pno').forEach(x=>x.style.display=volt?'none':'');$('#stset').hidden=pin&&t=='button';
 $('#lowl').textContent=sensor?'Wired to':'On means';ef.pin_low.options[0].text=sensor?'3.3 V (on = high)':'Pin goes high';ef.pin_low.options[1].text=sensor?'GND, like a door contact (on = closed)':'Pin goes low (many relay boards)';
 $('#pnote').textContent=volt?'For a 12 V battery: 100 kΩ from battery + to the pin, 22 kΩ from the pin to GND, and 100 nF across the 22 kΩ. Join battery − to GND. Before connecting the pin, check that the middle point reads under 3 V. Enter a multimeter reading of the battery for best accuracy.':(sensor?'Never more than 3.3 V on a pin.':'A pin can only signal a relay board or MOSFET, never power something itself. Pins float while the board restarts, so test with nothing dangerous attached.')+' Works with no Wi-Fi or Home Assistant.';
 $('#vset').hidden=volt||pin&&!sensor&&ef.guard.value=='0';$$('#vals tr').forEach(tr=>{tr.querySelector('[data-v=word]').readOnly=pin&&!sensor;tr.querySelector('[data-v=state]').readOnly=pin&&!sensor;tr.lastElementChild.style.display=pin&&!sensor?'none':''});$('#vadd').style.display=pin&&!sensor?'none':'';
 $('#ctl').hidden=sensor;$('#ctlbody').hidden=!w;$$('.num').forEach(x=>x.style.display=t=='number'?'':'none');
 $$('.vp').forEach(x=>x.style.display=w&&!pin?'':'none');$$('.vg').forEach(x=>x.style.display=w&&ef.guard.value!='0'?'':'none');
 $('#pinbox').style.display=ef.guard.value=='1'?'':'none';$('#lppch').style.display=ef.lpp_type.value=='none'?'none':'';$('#lppnote').style.display=ef.lpp_type.value=='none'?'none':'';
 $('#peep').hidden=!(people.length&&(ef.read_level.value=='2'||(w&&ef.write_level.value=='2')));
 $('#vadd').disabled=$$('#vals tr').length>=6;
 $('#vlegend').textContent=sensor?'Rename states (optional)':t=='number'?'Named values (optional)':'Values';
 $('#vnote').textContent=pin&&!sensor?'Tick the ones that need the extra step.':sensor?'Example: word "open", state "on" makes a door sensor reply OPEN instead of ON.':w?'The state column is what the thing reports once it worked; that\'s how a command gets confirmed. * accepts any update. Blank matches the word or payload.':'';
 wnote()}
function wnote(){const n={0:'For anyone on a channel whose bot offers this and allows control, and anyone logged in to the node. On a private channel, that means whoever has its key. Add a PIN or confirm step for anything that matters. Everyone on the channel can read a PIN sent there.',
  1:'Works by DM or Command Line only. Channels can\'t control it.',2:'Works by DM or Command Line only. Channels can\'t control it: a channel message doesn\'t prove who sent it.'+(people.length?'':' Nobody is listed yet, so admins only.'),3:'Works from an admin\'s Command Line or DM only. Channels can\'t control it.'};
 $('#wnote').textContent=n[ef.write_level.value]}
// choosing an extra step protects something: with nothing ticked it would silently do nothing
const guardAll=()=>{const c=$$(ef.source.value=='combo'?'#cmds [data-c=guarded]':'#vals [data-v=guarded]');if(ef.guard.value!='0'&&c.length&&!c.some(x=>x.checked))c.forEach(x=>x.checked=true)};
ef.addEventListener('change',e=>{if(e.target==ef.guard)guardAll();if(e.target==ef.battery)battLimits();if(e.target==ef.source&&ef.source.value=='combo'){newCombo();sync();return}if(e.target==ef.source){if(ef.source.value=='pin'&&!ef.gpio.value)ef.gpio.value=[...ef.gpio.options].map(o=>o.text).find(g=>!ents.some(x=>x.gpio==g))||'';sync();if(!cur.used&&ef.source.value=='pin'){ef.pin_low.value=ef.type.value=='sensor'?'1':'0'}setVals()}
 if(e.target==ef.type){if(ef.source.value=='pin'){ef.pin_low.value=ef.type.value=='sensor'?'1':'0';setVals()}const t=ef.type.value;if(!cur.used||!$$('#vals tr').length||Object.keys(DEF).some(same)){$('#vals').innerHTML='';DEF[t].forEach(valRow);ef.guard.value=t=='lock'&&ef.guard.value=='0'?'2':ef.guard.value;ef.timeout_s.value=DEFTIME[t]||8}
 if(!cur.used)ef.writable.checked=t!='sensor'&&t!='voltage'}sync()});
function setVals(){const t=ef.type.value;if(ef.source.value=='pin'){$('#vals').innerHTML='';({switch:[['on','','on'],['off','','off']],button:[['press','','press']],sensor:[],voltage:[]}[t]||[]).forEach(valRow)}else if(Object.keys(DEF).includes(t)){$('#vals').innerHTML='';DEF[t].forEach(valRow)}}
let cmdTouched=false;ef.cmd_topic.addEventListener('input',()=>cmdTouched=true);
ef.keyword.addEventListener('input',()=>{if(!cmdTouched&&!cur.used&&ef.source.value!='ha')ef.cmd_topic.value=ef.keyword.value?`${cfg.base_topic}/set/${ef.keyword.value.toLowerCase()}`:''});
// first guess for a new one: entities called "open" and "close" become those commands
function newCombo(){if($$('#cmds .cmd').length)return;ef.timeout_s.value=30;const l=ents.filter(e=>['open','close','stop','on','off','up','down','lock','unlock','start'].includes(e.keyword)&&e.writable&&!e.parts&&(e.words||[]).length);
 (l.length?l.slice(0,6).map(e=>({word:e.keyword,run:[e.keyword+'.'+e.words[0]]})):[{}]).forEach(cmdCard)}
async function edit(i,combo){$('#hap2').hidden=true;await loadPeople();bots=(await get('/api/bots')).bots;cur=await get('/api/entity?i='+i);cmdTouched=false;
 $('#cmds').innerHTML='';ef.state_from.innerHTML='<option value="-1">Nothing, it has no state</option>'+ents.filter(e=>e.has_state&&!e.parts&&e.i!=(cur.used?cur.i:-1)).map(e=>`<option value="${e.i}">${esc(e.name)} (${esc(e.keyword)})</option>`).join('');if(combo)cur.source='combo';
 for(const el of ef.elements){if(!el.name||!(el.name in cur))continue;if(el.type=='checkbox')el.checked=!!cur[el.name];else el.value=cur[el.name]}
 if(!cur.battery)battLimits();$('#als').innerHTML='';(cur.alerts||[]).forEach(alCard);ef.meter_v.value='';$('#calset').textContent=cur.calibrated?'(set, blank keeps it)':'';ef.pin.value='';$('#pinset').textContent=cur.pin_set?'(set, blank keeps it)':'';
 $('#epeople').innerHTML=people.map(p=>`<label class="chk"><input type="checkbox" data-p="${p.i}" ${cur.people>>p.i&1?'checked':''}>${esc(p.name)}</label>`).join('');
 if(cur.source=='combo'){if(cur.used)cur.values.forEach(cmdCard);else newCombo()}
 $('#vals').innerHTML='';(cur.used&&cur.source!='combo'?cur.values.map(v=>[v.word,v.payload,v.state,v.guarded]):DEF.switch).forEach(valRow);
 if(!cur.used)ef.writable.checked=true;$('#etitle').textContent=cur.used?'Edit '+cur.name:combo?'Combine entities':'New entity';$('#edel').hidden=!cur.used;
 say('#emsg',null,'');sync();ef.hidden=false;ef.scrollIntoView({behavior:'smooth'});ef.keyword.focus({preventScroll:true})}
$('#enew').onclick=()=>edit(-1);$('#ecancel').onclick=()=>ef.hidden=true;$('#vadd').onclick=()=>{valRow(['','','']);sync()};
ef.addEventListener('submit',async e=>{e.preventDefault();const b={i:cur.used?cur.i:-1,used:true};
 for(const el of ef.elements){if(!el.name)continue;b[el.name]=el.type=='checkbox'?el.checked:(el.type=='number'||(el.tagName=='SELECT'&&/^-?\d+$/.test(el.value)))?Number(el.value):el.value.trim()}
 if(b.source=='pin')b.writable=b.type!='sensor'&&b.type!='voltage';b.values=vals();if(b.source=='combo'){b.values=cmds();const x=b.values.find(v=>v.word&&!v.main)||b.values.find(v=>!v.word&&v.main);if(x){say('#emsg',false,x.word?`Pick what "${x.word}" runs`:`Fill in what people send for ${x.main}`);return}}let m=cur.people;$$('#epeople [data-p]').forEach(c=>{m=c.checked?m|1<<c.dataset.p:m&~(1<<c.dataset.p)});b.people=m;b.alerts=canAlert()?almsgs():[];
 say('#emsg',null,'Saving…');const r=await post('/api/entity',b);if(r.ok){ef.hidden=true;loadEnts()}else say('#emsg',false,r.error||'Save failed')});
$('#edel').onclick=async()=>{if(!confirm(`Delete ${cur.name}? It also comes off every channel bot.`))return;const r=await post('/api/entity',{i:cur.i,used:false});if(r.ok){ef.hidden=true;loadEnts()}else say('#emsg',false,r.error)};

// ---------- add from Home Assistant ----------
const ONOFF=d=>[['on',d+'.turn_on','on'],['off',d+'.turn_off','off']];
const DC={door:['open','closed'],garage_door:['open','closed'],window:['open','closed'],opening:['open','closed'],lock:['unlocked','locked'],motion:['motion','clear'],occupancy:['occupied','clear'],presence:['home','away'],
 moisture:['wet','dry'],smoke:['smoke','clear'],gas:['gas','clear'],carbon_monoxide:['co','clear'],battery:['low','ok'],problem:['problem','ok'],connectivity:['online','offline'],plug:['plugged','unplugged'],tamper:['tampered','ok'],safety:['unsafe','safe']};
// turn a Home Assistant entity into one of ours, everything filled in
function fromHa(it,unit,sensor){const d=it.id.split('.')[0],a=it.a||{},e={source:'ha',state_topic:it.id,name:it.name.slice(0,23),json_key:'',units:'',decimals:-1,writable:true,guard:0,timeout_s:10,values:[]};
 const V=l=>l.map(v=>({word:v[0],payload:v[1],state:v[2],guarded:!!v[3]}));
 if(d=='climate'&&sensor)return Object.assign(e,{type:'sensor',writable:false,json_key:'current_temperature',units:unit,name:(it.name.slice(0,18)+' temp'),kw:it.name+' temp'});
 if(d=='climate'){const m=(a.hvac_modes||[]).filter(x=>/^[a-z0-9_-]{1,11}$/.test(x)).slice(0,6);return Object.assign(e,{type:'number',json_key:'temperature',units:unit,num_min:a.min_temp??45,num_max:a.max_temp??95,num_payload:'climate.set_temperature:temperature={value}',values:V(m.map(x=>[x,'climate.set_hvac_mode:hvac_mode='+x,x=='off'?'off':'*']))})}
 if(d=='number'||d=='input_number')return Object.assign(e,{type:'number',units:(a.unit_of_measurement||'').slice(0,7),num_min:a.min??0,num_max:a.max??100,num_payload:d+'.set_value:value={value}'});
 if(d=='lock')return Object.assign(e,{type:'lock',guard:2,values:V([['lock','lock.lock','locked'],['unlock','lock.unlock','unlocked',1]])});
 if(d=='cover'){const g=['garage','gate','door'].includes(a.device_class);return Object.assign(e,{type:'cover',timeout_s:30,guard:g?2:0,values:V([['open','cover.open_cover','open',g],['close','cover.close_cover','closed'],['stop','cover.stop_cover','*']])})}
 if(d=='valve')return Object.assign(e,{type:'cover',timeout_s:20,values:V([['open','valve.open_valve','open'],['close','valve.close_valve','closed']])});
 if(d=='button'||d=='input_button')return Object.assign(e,{type:'button',values:V([['press',d+'.press','']])});
 if(d=='scene'||d=='script')return Object.assign(e,{type:'button',values:V([['run',d+'.turn_on','']])});
 if(['light','switch','input_boolean','fan','siren','humidifier','automation'].includes(d))return Object.assign(e,{type:'switch',values:V(ONOFF(d))});
 e.writable=false;e.type='sensor';
 if(d=='binary_sensor'){const w=DC[a.device_class];if(w)e.values=V([[w[0],'','on'],[w[1],'','off']])}
 else{e.units=(a.unit_of_measurement||'').slice(0,7);if(/\.\d\d/.test(it.state))e.decimals=1}
 return e}
const keyOf=n=>n.normalize('NFD').toLowerCase().replace(/[^a-z0-9]/g,'').slice(0,15);
let haUnit='';
$('#hanew').onclick=async()=>{ef.hidden=true;$('#hap2').hidden=false;$('#hasetup').hidden=haOn;$('#hapick').hidden=!haOn;if(!haOn)return;
 bots=(await get('/api/bots')).bots;$('#hab').innerHTML='<option value="">No channel yet</option>'+bots.map((b,i)=>b.enabled?`<option value="${i}">${esc(b.channel)}${b.can_control?'':' (read only)'}</option>`:'').join('');haNote();
 $('#hap2').scrollIntoView({behavior:'smooth'});haFind()};
$('#hago').onclick=()=>{tab('settings');$('#s-ha').scrollIntoView()};$('#haclose').onclick=()=>$('#hap2').hidden=true;
const haNote=()=>{const w=$('#haw').value,b=bots[$('#hab').value];$('#hawn').textContent=b&&w!='0'?`People on ${b.channel} will be able to see it but not control it. Channels can only control things set to "Anyone".`:b&&!b.can_control?`That channel is read-only. Turn on "Allow control" for it under Channel bots if people should switch things.`:b&&w=='0'?`Anyone on ${b.channel} will be able to control what you add.`:''};
$('#haw').onchange=$('#hab').onchange=haNote;
$('#hafind').onclick=()=>haFind();$('#haq').onkeydown=e=>{if(e.key=='Enter'){e.preventDefault();haFind()}};$('#hak').onchange=()=>haFind();
async function haFind(){say('#hamsg',null,'Asking Home Assistant…');$('#hafind').disabled=true;const r=await post('/api/ha',{q:$('#haq').value.trim(),kind:$('#hak').value});let j={busy:r.ok,error:r.error};
 for(let i=0;i<80&&j.busy;i++){await sleep(i<6?200:500);try{j=await get('/api/ha')}catch(e){}}
 $('#hafind').disabled=false;if(j.busy)j={error:'Home Assistant took too long'};if(j.error){$('#halist').innerHTML='';say('#hamsg',false,j.error);return}
 haUnit=j.temp_unit||'';const L=[];(j.items||[]).forEach(it=>{L.push([it,0]);if(it.id.startsWith('climate.')){if($('#hak').value=='read')L.pop();if($('#hak').value!='control')L.push([it,1])}});
 say('#hamsg',null,!L.length?'Nothing matches.':j.matched>j.items.length?`Showing ${j.items.length} of ${j.matched}. Search to narrow it down.`:`${L.length} found.`);
 $('#halist').innerHTML=L.map(([it,sn],k)=>`<tr><td>${esc(it.name)}${sn?' <span class="old">(current temperature)</span>':''}<br><span class="kw">${esc(it.id)}</span></td><td class="old">${esc(sn?(it.a.current_temperature??''):it.state)}</td><td style="text-align:right"><button type="button" class="sm" data-add="${k}">Add</button></td></tr>`).join('');
 const has=(it,sn)=>ents.some(e=>e.ha==it.id&&(e.attr=='current_temperature')==!!sn);
 $$('#halist [data-add]').forEach(b=>{const [it,sn]=L[b.dataset.add];const done=()=>{b.textContent='Added';b.disabled=true;b.className='ghost sm'};if(has(it,sn))done();b.onclick=async()=>{b.disabled=true;b.textContent='Adding…';const err=await haAdd(it,sn);if(err){b.disabled=false;b.textContent='Add';say('#hamsg',false,err)}else done()}})}
async function haAdd(it,sn){const e=fromHa(it,haUnit,sn),base=keyOf(e.kw||it.name)||keyOf(it.id.split('.')[1])||'item';delete e.kw;
 Object.assign(e,{i:-1,used:true,read_level:0,write_level:+$('#haw').value,people:65535,oled:true,stale_min:0,lpp_type:'none',lpp_channel:0});
 let r;for(let n=1;n<10;n++){e.keyword=n==1?base:base.slice(0,14)+n;r=await post('/api/entity',e);if(r.ok||!/already/.test(r.error||''))break}
 if(!r.ok)return r.error||'Save failed';await loadEnts();let extra='';const x=ents.find(q=>q.keyword==e.keyword),b=$('#hab').value;
 if(b!==''&&x){const o=(await get('/api/bots')).bots[b];o.i=+b;if(!has(o.entities,x.i))o.entities+=2**x.i;const q=await post('/api/bot',o);if(!q.ok)return 'Added, but not to the channel: '+q.error;extra=` on ${o.channel}`}
 say('#hamsg',true,`Added. People can send "${e.keyword}"${e.writable&&e.values[0]?` or "${e.keyword}.${e.values[0].word}"`:''}${extra}.`);return ''}

// ---------- bots ----------
let pv=new Map();
async function preview(d){const j=await post('/api/preview',{tmpl:d.querySelector('[data-k=tmpl]').value,entities:mask(d)});if(j.text==null)return;
 d.querySelector('.pt').textContent=j.text||'(empty)';const n=d.querySelector('.prev .n');n.textContent=`${j.len}/${j.max}`;n.className='n'+(j.len>j.max?' over':'')}
const mask=d=>[...d.querySelectorAll('[data-e]')].reduce((m,c)=>c.checked?m+2**c.dataset.e:m,0);
const has=(m,i)=>Math.floor(m/2**i)%2==1;
function botHtml(b,i){return `<details class="slot" data-b="${i}"><summary><span class="dot ${b.enabled?'connected':''}"></span><span class="sn">${i+1}. ${esc(b.channel||'(unused)')}</span><span class="sh">${b.enabled?ents.filter(e=>has(b.entities,e.i)).map(e=>esc(e.keyword)).join(', ')||'no entities chosen':''}</span><span class="st${b.enabled&&isPub(b.channel,b.key_hex)?' pub':''}">${b.enabled&&isPub(b.channel,b.key_hex)?'ON PUBLIC':b.enabled?(b.can_control?'read + control':'read only'):'off'}</span></summary><div class="slotbody"><div class="pubw bpub" hidden><b>Please don't put a bot on Public</b>Every reply goes to everyone in range, and uses airtime the whole mesh shares. People there didn't ask for a bot, and many meshes don't want them. Make a private channel for your household, or a #hashtag channel for anyone who wants to join in.</div><div class="form">
 <div class="chk"><input type="checkbox" data-k="enabled" id="be${i}" ${b.enabled?'checked':''}><label for="be${i}" style="margin:0;color:var(--ink)">Enabled</label></div>
 <div class="chk"><input type="checkbox" data-k="can_control" id="bc${i}" ${b.can_control?'checked':''}><label for="bc${i}" style="margin:0;color:var(--ink)">Allow control from this channel</label></div>
 <div class="chk"><input type="checkbox" data-k="ping" id="bp${i}" ${b.ping?'checked':''}><label for="bp${i}" style="margin:0;color:var(--ink)">Answer ping and path</label></div>
 <div><label>Channel (a name, or a #hashtag in lower case)</label><input data-k="channel" maxlength="31" value="${esc(b.channel)}"></div>
 <div><label>Private key (32 hex, blank for a #hashtag)</label><input data-k="key_hex" maxlength="32" value="${esc(b.key_hex)}" autocomplete="off" spellcheck="false"></div>
 <div><label>Reply region</label><select data-k="scope_mode"><option value="0">Same as request</option><option value="1">Node default</option><option value="2">This region:</option><option value="3">No region</option></select></div>
 <div class="breg"><label>Region name</label><input data-k="region" maxlength="31" value="${esc(b.region)}" placeholder="us-mi"></div>
 <div class="chk"><input type="checkbox" data-k="region_only" id="bro${i}" ${b.region_only?'checked':''}><label for="bro${i}" style="margin:0;color:var(--ink)">Only answer region-scoped requests</label></div>
 </div>
 <fieldset><legend>Entities on this channel</legend><div class="checks">${ents.map(e=>`<label class="chk"><input type="checkbox" data-e="${e.i}" ${has(b.entities,e.i)?'checked':''}>${esc(e.name)}</label>`).join('')||'<span class="old">Add entities first.</span>'}</div><p class="note bwarn"></p></fieldset>
 <fieldset class="says"><legend>What people can send here</legend><div class="scroll"><table><tbody class="bsays"></tbody></table></div></fieldset>
 <fieldset><legend>Status shortcut (optional)</legend><p class="note" style="margin:0 0 10px">One word that reports several things in a single reply. It only reports, it never switches anything. Leave the word blank if you don't need it.</p><div class="form"><div><label>Shortcut word (blank = off)</label><input data-k="trigger" maxlength="15" value="${esc(b.trigger)}" placeholder="home"></div>
 <div><label>Min seconds between replies to shortcut, list or ping</label><input data-k="cooldown_s" type="number" min="0" max="3600" value="${b.cooldown_s}"></div></div>
 <div class="tpl"><label>What it replies (click a button to insert a value)</label><textarea data-k="tmpl" placeholder="Shop {shoplights}, door {door}">${esc(b.tmpl)}</textarea><div class="toks"></div><div class="prev"><span class="n"></span><span class="pt">…</span></div></div></fieldset>
 <div style="margin-top:14px"><label for="bn${i}">Notes (only shown on this page)</label><input data-k="note" id="bn${i}" maxlength="79" value="${esc(b.note||'')}" placeholder="Who has this channel's key"></div><div class="bar"><button type="button" class="bsave">Save bot</button><span class="bmsg" id="bm${i}"></span></div></div></details>`}
// the messages this bot will answer, from what's ticked right now
const isPub=(ch,key)=>key.trim()?key.trim().toLowerCase()=='8b3387e9c5cdea6ac9e5edbaa115cd72':ch.trim().toLowerCase()=='public';
$('#pubgo').onclick=e=>{e.preventDefault();tab('bots')};
function says(q,on){const L=[],ctl=q('can_control').checked,pub=isPub(q('channel').value,q('key_hex').value);
 on.forEach(e=>{const rd=e.read==0&&e.has_state,wr=ctl&&!pub&&e.writable&&e.write==0;
  if(rd)L.push([[e.keyword],`${e.name}: tells you the state`]);
  if(wr){const w=(e.words||[]).map(x=>e.keyword+'.'+x);if(e.type=='number')w.push(e.keyword+'.'+e.min);
   L.push([w,`${e.name}: controls it`+(e.type=='number'?` (numbers ${e.min} to ${e.max})`:'')+(e.guard==1?', and may ask for the PIN':e.guard==2?', and may ask to confirm':'')])}});
 const t=q('trigger').value.trim();if(t)L.push([[t],q('tmpl').value.trim()?'Status shortcut: sends the reply below':'Status shortcut: needs a reply below before you can save']);
 if(q('ping').checked)L.push([['ping'],'Says it heard you, over how many hops'],[['path'],'Lists the repeaters your message came through']);
 if(L.length)L.push([[pub?'!list':'list'],'Lists what works on this channel']);
 return L.length?L:[[[],'Nothing yet. Tick something above.']]}
function wireBot(d){const i=+d.dataset.b,q=k=>d.querySelector(`[data-k=${k}]`),ta=q('tmpl');q('scope_mode').value=bots[i].scope_mode;
 const later=()=>{clearTimeout(pv.get(i));pv.set(i,setTimeout(()=>preview(d),400))};
 const dirty=()=>{d.dataset.dirty=1;const t=d.querySelector('.st');t.textContent='not saved yet';t.classList.add('unsaved');const m=d.querySelector('#bm'+i);m.className='unsaved';m.textContent='Not saved yet'};
 const pub=()=>isPub(q('channel').value,q('key_hex').value);
 const upd=()=>{d.querySelector('.bpub').hidden=!pub();d.querySelector('.breg').style.display=q('scope_mode').value=='2'?'':'none';const on=ents.filter(e=>has(mask(d),e.i)),w=[];
  const nr=on.filter(e=>e.read>0).map(e=>e.name);if(nr.length)w.push(`Not readable here ("Who can read it" isn't Anyone): ${nr.join(', ')}.`);
  if(!q('can_control').checked&&on.some(e=>e.writable))w.push('People can only read here. To let them switch things, tick "Allow control from this channel".');
  if(q('can_control').checked){const nw=on.filter(e=>e.writable&&e.write>0).map(e=>e.name);if(nw.length)w.push(`Not controllable here ("Who can control it" isn't Anyone): ${nw.join(', ')}.`);
   on.filter(e=>e.parts).forEach(c=>{const d=on.filter(e=>c.parts.includes(e.i)&&e.write==0).map(e=>e.keyword);if(d.length)w.push(`${d.join(' and ')} can also be used directly here. Untick ${d.length>1?'them':'it'} to leave ${c.keyword} as the only way.`)});
   if(q('channel').value.startsWith('#')&&!q('key_hex').value)w.push('Anyone who guesses this hashtag gets control. A private channel is safer.')}
  d.querySelector('.bwarn').textContent=w.join(' ');
  d.querySelector('.bsays').innerHTML=says(q,on).map(([a,t])=>`<tr><td>${a.map(x=>`<code>${esc(x)}</code>`).join(' &nbsp;')}</td><td>${esc(t)}</td></tr>`).join('');
  const tk=[...on.map(e=>e.keyword),'time','node','mqtt'],box=d.querySelector('.toks');
  if(box.dataset.t!=tk.join()){box.dataset.t=tk.join();box.innerHTML=tk.map(t=>`<button type="button" class="ghost" data-tok="${esc(t)}">{${esc(t)}}</button>`).join('');
  d.querySelectorAll('[data-tok]').forEach(b=>b.onclick=()=>{const t='{'+b.dataset.tok+'}',p=ta.selectionStart;ta.setRangeText(t,p,ta.selectionEnd,'end');ta.focus();dirty();upd()})}later()};
 d.addEventListener('change',()=>{dirty();upd()});d.addEventListener('input',e=>{const c=q('channel');if(e.target==c&&c.value[0]=='#'&&/[A-Z]/.test(c.value)){const p=c.selectionStart;c.value=c.value.toLowerCase();c.setSelectionRange(p,p)}dirty();upd()});d.addEventListener('toggle',()=>{if(d.open)upd()});
 d.querySelector('.bsave').onclick=async()=>{const o={i};d.querySelectorAll('[data-k]').forEach(el=>{const k=el.dataset.k;o[k]=el.type=='checkbox'?el.checked:(el.type=='number'||k=='scope_mode')?Number(el.value):k=='tmpl'?el.value:el.value.trim()});o.entities=mask(d);
  const id='#bm'+i;if(o.enabled&&pub()){if(!confirm('This bot would answer on the PUBLIC channel.\n\nEveryone in range gets every reply, and it uses airtime the whole mesh shares. This is strongly discouraged. Use a private or #hashtag channel instead.\n\nPut it on Public anyway?')){say(id,false,'Not saved. Pick a private or #hashtag channel.');return}o.public_ok=true}
  say(id,null,'Saving…');const r=await post('/api/bot',o);if(!r.ok){say(id,false,r.error||'Save failed');return}bots=(await get('/api/bots')).bots;const n=drawBot(i);n.open=true;say(id,true,'Saved.')}}
// redraw one bot, so saving it doesn't lose edits in another
function drawBot(i){const t=document.createElement('template');t.innerHTML=botHtml(bots[i],i);const n=t.content.firstElementChild,o=$(`details[data-b="${i}"]`);o?o.replaceWith(n):$('#bots').appendChild(n);wireBot(n);return n}
async function loadBots(){if($('details[data-dirty]'))return;const open=$$('details[data-b][open]').map(d=>+d.dataset.b);bots=(await get('/api/bots')).bots;await loadEnts();bots.forEach((b,i)=>{if(open.includes(i))drawBot(i).open=true;else drawBot(i)})}

// ---------- people ----------
function pRow(p){const tr=document.createElement('tr');tr.dataset.i=p.i;tr.innerHTML=`<td><input data-n maxlength="23" aria-label="Name" value="${esc(p.name)}"></td><td><input data-key maxlength="64" autocapitalize="off" spellcheck="false" aria-label="Public key" value="${esc(p.key)}"></td><td><button type="button" class="ghost sm">Remove</button></td>`;tr.querySelector('button').onclick=()=>tr.remove();$('#plist').appendChild(tr)}
async function loadPeople(){people=(await get('/api/people')).people;$('#plist').innerHTML='';people.forEach(pRow)}
$('#padd').onclick=()=>pRow({i:-1,name:'',key:''});
$('#psave').onclick=async()=>{const r=await post('/api/people',{people:$$('#plist tr').map(tr=>({i:+tr.dataset.i,name:tr.querySelector('[data-n]').value.trim(),key:tr.querySelector('[data-key]').value.trim()}))});if(r.ok)await loadPeople();say('#pmsg',!!r.ok,r.ok?'Saved.':r.error||'Save failed')};

// ---------- log ----------
async function loadLog(){const l=(await get('/api/log')).log;$('#llist').innerHTML=l.map(e=>`<tr><td>${e.time?esc(new Date(e.time*1000).toLocaleString([],{month:'short',day:'numeric',hour:'numeric',minute:'2-digit',second:'2-digit'})):'clock not set'}</td><td>${esc(e.who)}</td><td><code>${esc(e.what)}</code></td><td>${esc(e.src)}</td><td class="${e.ok?'':'err'}">${esc(e.result)}</td></tr>`).join('')||'<tr><td colspan="5" class="old">No commands yet.</td></tr>'}

// ---------- console ----------
const con=$('#con');
function conAdd(cls,txt){const d=document.createElement('div');d.className=cls;d.textContent=txt;con.appendChild(d);con.scrollTop=con.scrollHeight}
async function runCli(cmd,secs=10){const j=await post('/api/cli',{cmd});if(!j.ok)return '! '+(j.error||'error');
 for(let i=0;i<secs*4;i++){await sleep(i<8?150:300);try{const q=await get('/api/cli?id='+j.id);if(q.done)return q.reply}catch(e){}}
 return '(no reply yet - the node may be rebooting)'}
const hist=[];let hi=0;
$('#cf').addEventListener('submit',async e=>{e.preventDefault();const c=$('#ci').value.trim();if(!c)return;
 hist.push(c);hi=hist.length;$('#ci').value='';conAdd('c','> '+c);conAdd('r',await runCli(c,65));});
$('#ci').addEventListener('keydown',e=>{if(e.key=='ArrowUp'&&hi>0){$('#ci').value=hist[--hi];e.preventDefault()}
 else if(e.key=='ArrowDown'){hi=Math.min(hist.length,hi+1);$('#ci').value=hist[hi]||'';e.preventDefault()}});
$$('[data-c]').forEach(b=>b.onclick=async()=>{const c=b.dataset.c;if(c=='reboot'&&!confirm('Reboot the node?'))return;conAdd('c','> '+c);conAdd('r',await runCli(c))});

// ---------- settings ----------
const TZS=[['Eastern (Detroit, New York)','EST5EDT,M3.2.0,M11.1.0'],['Central (Chicago)','CST6CDT,M3.2.0,M11.1.0'],['Mountain (Denver)','MST7MDT,M3.2.0,M11.1.0'],
['Arizona (no DST)','MST7'],['Pacific (Los Angeles)','PST8PDT,M3.2.0,M11.1.0'],['Alaska','AKST9AKDT,M3.2.0,M11.1.0'],['Hawaii','HST10'],['Atlantic (Halifax)','AST4ADT,M3.2.0,M11.1.0'],
['Newfoundland','NST3:30NDT,M3.2.0,M11.1.0'],['UK / Ireland','GMT0BST,M3.5.0/1,M10.5.0'],['Central Europe','CET-1CEST,M3.5.0,M10.5.0/3'],['Eastern Europe','EET-2EEST,M3.5.0/3,M10.5.0/4'],
['Australia East (Sydney)','AEST-10AEDT,M10.1.0,M4.1.0/3'],['Australia (Brisbane)','AEST-10'],['New Zealand','NZST-12NZDT,M9.5.0,M4.1.0/3'],['UTC','UTC0']];
const tzsel=$('#tzsel');tzsel.innerHTML=TZS.map(([l,v])=>`<option value="${v}">${l}</option>`).join('')+'<option value="">Custom…</option>';
function syncTz(){const v=f.tz.value;tzsel.value=TZS.some(t=>t[1]==v)?v:'';$('#tzcustom').style.display=tzsel.value?'none':''}
tzsel.addEventListener('change',()=>{if(tzsel.value)f.tz.value=tzsel.value;$('#tzcustom').style.display=tzsel.value?'none':''});
async function load(){cfg=await get('/api/config');
 for(const el of f.elements){if(!el.name||!(el.name in cfg))continue;if(el.type=='checkbox')el.checked=!!cfg[el.name];else el.value=cfg[el.name]}
 $('#wpset').textContent=cfg.wifi_pass_set?'(set)':'';$('#htset').textContent=cfg.ha_token_set?'(set)':'';$('#mpset').textContent=cfg.mqtt_pass_set?'(set)':'';syncTz()}
f.addEventListener('submit',async e=>{e.preventDefault();const b={};
 for(const el of f.elements){if(!el.name)continue;b[el.name]=el.type=='checkbox'?+el.checked:el.type=='number'?Number(el.value):el.value}
 say('#msg',null,'Saving…');const j=await post('/api/config',b);say('#msg',!!j.ok,j.ok?'Saved. Rebooting, reload in about 15 s.':j.error||'Save failed')});
$('#rb').onclick=async()=>{await post('/api/restart');say('#msg',null,'Rebooting…')};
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
async function loadMesh(){const m=await get('/api/mesh');
 for(const el of mf.elements){if(!el.name||!(el.name in m))continue;
  if(el.tagName=='SELECT'){const v=String(+m[el.name]);for(const o of el.options)if(+o.value==+v)el.value=o.value}
  else el.value=el.name=='freq'?Number(m.freq).toFixed(3):m[el.name];}
 mf.admin_password.value='';matchPreset();}
mf.addEventListener('submit',async e=>{e.preventDefault();const b={};
 for(const el of mf.elements){if(!el.name)continue;b[el.name]=(el.type=='number'||el.tagName=='SELECT')?Number(el.value):el.value}
 say('#mmsg',null,'Applying…');const j=await post('/api/mesh',b);
 if(!j.ok){say('#mmsg',false,j.error||'Failed');return}
 if(!j.ids.length){say('#mmsg',null,'Nothing changed.');return}
 let bad=false;
 for(const id of j.ids){let q={reply:''};for(let i=0;i<40;i++){await sleep(150);q=await get('/api/cli?id='+id);if(q.done)break}
  conAdd('r',q.reply);if(/err/i.test(q.reply))bad=true}
 say('#mmsg',!bad,bad?'Some settings were rejected, see the console.':(j.reboot_needed?'Saved. Reboot to apply the radio change.':'Saved.'));
 loadMesh();status();});
$('#adv').onclick=async()=>{say('#mmsg',null,await runCli('advert'))};
$$('[name=read_level],[name=write_level],#haw').forEach(s=>s.innerHTML=LEVELS.map((l,i)=>`<option value="${i}">${l}</option>`).join(''));
$('#haw').value='2';
(async()=>{await load();await status();tab(['ents','bots','people','log','cons','settings'].includes(location.hash.slice(1))?location.hash.slice(1):'ents');loadMesh();setInterval(status,3000)})();
</script></body></html>)HTML";
