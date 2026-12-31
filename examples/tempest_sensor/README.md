# Tempest Weather Gateway

MeshCore sensor firmware for the Heltec V3. Joins your Wi-Fi, listens to a WeatherFlow Tempest
(or an Ecowitt / Ambient console), and shares the weather over the mesh.

## Install

1. Download the latest [Tempest release](https://github.com/sixtycyclehum/MeshCore/releases?q=Tempest).
2. Open https://flasher.meshcore.io in Chrome/Edge → **Custom Firmware**.
   - New install: `-merged.bin` (erases the board)
   - Update: `-update.bin` (keeps settings). Also works at `http://<board IP>/update`.

   Don't rename the files; the flasher uses the name to decide.

Build it yourself: `pio run -e Heltec_v3_tempest_gateway -t upload`
(run `pio device monitor` from outside this folder).

## Setup

1. Scan the QR code on the screen with your phone (or join `Tempest-GW-XXXX`, password `password`).
   The set-up page opens by itself; if not, go to http://192.168.4.1.
2. Pick your Wi-Fi, choose an admin password, **Connect**. The screen shows the new address
   (also http://tempest-gw-xxxx.local).
3. On that address (login `admin`), under **Mesh node**: radio preset (starts on USA/Canada, 2-byte paths), name (starts as `MyTown.WX`),
   guest password (starts as `wx`, so anyone can read the telemetry). **Pick on map** sets the location.
   Reboot from the Console.
4. **Tempest:** station elevation (meters). **Weather replies:** location name (starts as `mytown`; it answers `wx` on #wx already).

The Tempest hub must be on the same network (UDP 50222). The page shows packets heard.
If the gateway loses Wi-Fi for 30 s, the hotspot and QR code come back so you can fix it.
Every setting has a **?** tip; anything not listed above can stay as is.

## Ecowitt and Ambient stations

Consoles that can upload to a "Customized" server send their readings straight to the gateway.
In the console's settings (Ecowitt web page / app, or Ambient's awnet app):

| Setting | Value |
|---|---|
| Server | the gateway's IP (give it a fixed DHCP lease) |
| Port | 80, or 8888 (upload-only) |
| Path | `/data/report?` |
| Protocol | Ecowitt, Ambient, or Wunderground |

**Accept station uploads** is on by default (Web page → Weather station). Rain today comes from
the console, pressure from its indoor sensor, and lightning only if a lightning sensor is paired.
Use either a Tempest or a console, not both.

Port 8888 takes uploads and nothing else (no settings page), so forward that one if a console
sends from another house. Change it under **Upload-only port** (0 = off; reboot to apply).

## Telemetry

| Ch | |
|---|---|
| 1 | Node battery |
| 10 | Temperature, humidity, pressure (+ 3-h pressure change in hPa, analog) |
| 11 | Wind direction + speed |
| 12 | Gust |
| 13 | Rain today |
| 14 | UV + lux |
| 15 | Lightning/hr (+ km) |
| 16 | Tempest battery |
| 20–27 | MQTT values |

The Tempest only broadcasts rain per minute, so the gateway adds it up since local midnight; rain that falls
while it is off is missed. Fix the total with `rain set`.

Wind, rain and UV are "Analog Input" (Cayenne LPP has no types for them). Base channel and units
are set on the web page.

## `wx` replies

Out of the box, bot 1 answers `wx` on **#wx**, the shared weather channel. Keep both so any
number of gateways can share one channel across linked meshes: everyone asks `wx` and every
station answers with its own location name; `wx <town>` asks just one. Random 2–8 s delays and a
30 s cooldown keep the channel calm, and a reply region can keep answers local.

Default reply:
`Coleman: 36°F, 96% RH, 29.78 inHg falling slowly. Wind WSW 3 mph, gust 5. Rain 0.00 in. UV 0.1. No lightning.`

- **Channel bots (up to 4):** each has its own channel (`#hashtag`, `Public`, or a private
  channel name + its 32-hex key), trigger word, reply template, reply region and cooldown.
  `wx` gets every station; `wx <town>` gets only matching ones. Replies wait a random 2–8 s.
  Bots sharing a channel are all checked.
- **DMs:** a bot's trigger word gets that bot's template; `wx`/`weather` get the DM template
  (or the default). Anything else gets a list of trigger words. Replies always flood,
  in the DM's region, so they work beyond one hop. Most apps can't open a chat with a
  sensor; the admin Command Line `wx` also works.
- **Templates:** your text plus tokens: `{loc} {node} {temp} {tempf} {tempc} {rh} {dew}
  {pres} {trend} {pchange} {wind} {speed} {gust} {dir} {deg} {rain} {uv} {lux} {solar} {lightning} {strikes}
  {batt} {time} {age} {mqtt1}`…`{mqtt8}`. The web page has a live preview and a character
  count (channel messages also carry the node name).

## Pressure trend

Sea-level pressure is sampled every 10 min, and compared with 3 h ago:
steady (< 0.7 hPa), rising/falling slowly (0.7–2), rising/falling rapidly (≥ 2).
It needs an hour of history after power-up (saving settings doesn't reset it).
Shown in `{trend}` / `{pchange}`, the OLED pressure page, the web page, and telemetry ch 10.

## Screen

Cycles weather pages (bright, then dimmed), then blanks.
PRG: wake, or next page. Double press: Wi-Fi/IP/radio info. Hold: power off. Timings on the web page.

## MQTT inputs

Up to 8 topics → telemetry channels, each with an LPP type, optional JSON key (`a.b.0`),
scale and offset. Topics can use `+`/`#`.

## Packet observer

Off by default. Makes the node an **observer**: it reports every packet it hears to up to 8 MQTT
hosts, which is how community maps and analyzers such as LetsMesh,
[MeshMapper](https://wiki.meshmapper.net/mqtt-main) and [RF Lab](https://www.rflab.io) see your area. It uses the same topics and JSON
as meshcoretomqtt, so it also works with your own broker or CoreScope.

**Set up** (web page → **Packet observer**):
1. Tick **Report received packets** and enter your **IATA** code: your local mesh's region code if it
   has one (the **MeshMapper ↗** link beside the field opens `<code>.meshmapper.net` to check),
   otherwise your nearest airport's code, e.g. `MBS`.
2. Open a host, pick a preset (**LetsMesh US**, **MeshMapper**, **RF Lab**) and tick **Enabled**.
   Presets log in with a token signed by the node's key; nothing to sign up for. Owner key and
   email are optional, for LetsMesh.
3. **Save observer & reboot**. Each host shows a green dot when connected, with packets sent.

**Custom** hosts take any server over TCP, TLS, WebSocket or WebSocket + TLS, with no login,
username/password, or a token.

Each TLS host needs ~40 KB RAM; expect about 3 on a V3. Hosts wait if memory is short, so the web
page keeps working. If it ever gets in the way: `observer off` over serial, or press PRG during
the boot logo to skip it for that boot. `observer` prints a one-line status.

## Console commands

`wx`, `ver`, `wifi`, `wifi ssid|pass|apply`, `observer [on|off]`, `factory reset [gateway]`,
`rain` / `rain set 0.57` (correct today's rain total),
plus all MeshCore sensor commands.

## Factory reset

Web page → **Reset**, or in the serial monitor / web Console:
- `factory reset gateway`: clears Wi-Fi, Tempest, MQTT, bots, observer and screen settings.
  Keeps the node's identity, contacts and passwords.
- `factory reset`: also wipes the mesh side (new identity, name, radio, admin password
  `password`, guest password `wx`), like a fresh install.

Both reboot into the `Tempest-GW-XXXX` set-up hotspot. Not available over the mesh.

## Credits

Built on MeshCore (MIT). Observer token login adapted from MeshCore-EastMesh (MIT).
Message format follows meshcoretomqtt. Not affiliated with MeshCore, WeatherFlow, LetsMesh or MeshMapper.
