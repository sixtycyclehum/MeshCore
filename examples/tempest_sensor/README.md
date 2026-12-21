# Tempest + MQTT sensor gateway (Heltec V3)

A MeshCore **sensor** node that also joins your Wi-Fi, listens for your WeatherFlow
Tempest's UDP broadcasts and subscribes to MQTT topics, caching the latest values.
When someone on the mesh requests telemetry, those values go into the normal
Cayenne LPP reply next to the battery reading.

Build target: `pio run -e Heltec_v3_tempest_gateway -t upload`

Serial monitor: run `pio device monitor -b 115200` from **outside** the MeshCore
folder. Inside it, PlatformIO trips over the repo's `native` test environment.

## First boot

1. With no Wi-Fi configured, the node starts a set-up access point
   `Tempest-GW-XXXX`. Its password is the node's admin password
   (default `password`) if that is 8+ characters, otherwise it's open.
2. Browse to `http://192.168.4.1`, log in as `admin` / admin password, enter your
   Wi-Fi, then **Save & reboot**.
3. Once on your network, open `http://<node ip>/`. The IP is shown on the
   screen, and `wifi` on the CLI prints it too.

If Wi-Fi drops for 30 s the set-up AP comes back. It turns off again 2 min after
Wi-Fi reconnects.

The Wi-Fi section also has the **time zone** (pick from a list, or enter a POSIX
string) and two **NTP servers** (default `pool.ntp.org` and `time.nist.gov`; your
router works too). The page header shows the node's clock and whether it has synced.

Wi-Fi can also be set from the CLI (serial or remote admin):
`wifi ssid MyNet`, `wifi pass secret`, `wifi apply`.

## Web page

* **Mesh node:** name, radio (freq/BW/SF/CR), TX power, location, advert
  intervals, guest and admin passwords, and a **Send advert** button. These go
  through MeshCore's own CLI, so the same checks apply. Radio changes need a reboot.
* **Console:** run any MeshCore CLI command, the same as on serial, with
  up/down-arrow history and quick buttons.
* **Wi-Fi / Tempest / MQTT:** gateway settings. Saving these reboots the node.
* The Tempest panel shows how many UDP packets have been heard and where from,
  so you can tell "no packets" apart from "packets but no obs_st".

## Screen

* **Wake** (power-up or one press of **PRG**): node name, Wi-Fi network (or
  set-up hotspot), IP address and radio settings, at full brightness.
* **Then** it dims and cycles big-number weather pages: temperature, humidity
  (+ dew point), pressure, wind (+ gust), rain today, UV (+ sun), lightning.
* **Then** it blanks. Press **PRG** once to start over; hold it to power off.

Timings and the dimmed brightness are on the web page (default: 10 s info,
4 s per page, 3 min of scrolling; 0 min = never blank).

## Packet observer (optional)

Off by default. Turn it on in the **Packet observer** section of the web page to
report every received LoRa packet to up to **8 MQTT hosts** at once:

* **Presets:** LetsMesh US, LetsMesh EU, MeshMapper (WSS on port 443, logged in
  with a token signed by this node's own key), or **Custom** (any host and port;
  TCP, TLS, WebSocket or WebSocket+TLS; no login, username/password, or token).
* **Topics:** `meshcore/{IATA}/{PUBLIC_KEY}/packets` and `.../status`, with the same
  JSON as meshcoretomqtt / meshcore-packet-capture, so LetsMesh, MeshMapper,
  CoreScope and similar tools can read it. You can override topics per host.
* **Status:** each host shows a live dot: green = connected (uptime, packets
  sent), amber = connecting or waiting (Wi-Fi, clock), red = error with the
  reason (login refused, can't find host, TLS certificate, low memory...).
* Set your **IATA** code (nearest airport, e.g. `MBS`) first. Owner key and email
  are optional LetsMesh extras.
* **Memory:** each secure (TLS/WSS) host needs ~40 KB of RAM and the V3 has no
  extra memory chip, so plan on about three secure hosts plus any number of
  plain-TCP ones. The page shows free memory.
* `observer` on the CLI prints a one-line summary; `observer off` / `observer on`
  switch it (and reboot) from the serial console if the web page is unreachable.
* A secure host only connects if at least ~90 KB of RAM is free (40 KB in one piece),
  so the web page and mesh always keep room; otherwise it shows "Waiting: low memory".
* **Rescue:** press **PRG** while the MeshCore logo shows at boot to start with the
  observer paused for that boot (the screen says OBSERVER PAUSED).

## Telemetry layout (Cayenne LPP)

Channel 1 is the node itself (battery). The ESP32 chip temperature is left out
because Wi-Fi makes it run hot and it reads like a weather value.
Tempest uses 7 channels from a base you choose (default **10**), one "thing" per
channel so the unlabeled value in each is easy to identify:

| Ch | Values |
|----|--------|
| T   | Air: temperature °C, humidity, pressure hPa (sea level if elevation set) |
| T+1 | Wind: direction + average speed (analog, your units) |
| T+2 | Gust (analog) |
| T+3 | Rain since local midnight (analog, in or mm) |
| T+4 | UV index (analog) + illuminance lux (generic) |
| T+5 | Lightning strikes in last hour (generic) + last strike km (analog, only if > 0) |
| T+6 | Tempest battery (voltage) |

Cayenne has no wind or rain types, so those go out as LPP "analog input".
Analog values have 0.01 resolution and a ±327 range.

## Weather replies (DM and channel)

Telemetry can't carry labels, so the node also answers in plain English:

> Coleman: 36°F, 96% RH, 29.78 inHg. Wind WSW 3 mph, gust 5. Rain 0.00 in. UV 0.1. No lightning.

* **DM:** anyone logged in (admin or guest password) can send `wx` or `weather`.
  Any other text gets a one-line help reply.
* **Channel:** turn on "Reply on a channel" and give a `#hashtag` channel, `Public`,
  or a channel name plus its 32-hex-char private key. `wx` gets every station on
  the channel. `wx coleman` gets only stations whose location or node name
  contains "coleman". Each station waits a random 2–8 s before answering, and
  won't answer more often than the cooldown (default 30 s).
* The trigger word, location name, and °F/°C and inHg/hPa are all on the web page.
* **Reply region (scope):** channel replies can go out in the same region the
  request was scoped to (default; falls back to the node's default region), the
  node's default region, a named region, or no region. A named region doesn't have
  to be set up on the node unless it's a `$private` one; plain names are treated as
  auto `#hashtag` regions. "Only answer requests sent in a region" ignores unscoped
  `wx` requests. Manage the node's own regions with `region` commands in the Console.

MQTT: up to 8 topic mappings, each with its own channel (default 20–27) and LPP
type. Types: temperature, humidity, pressure, voltage, current, power, energy,
percentage, luminosity, analog, generic, distance, direction, concentration, switch.
Each value is `raw × scale + offset`. A payload can be a bare number (or
ON/OFF/true/false/open/closed), or JSON with a dotted key path such as
`sensor.temp` or `values.0`. Topic filters can use `+` and `#`.

Readings older than the "stale" limit (default 10 min) are left out of
telemetry.

## Other bits

* Wi-Fi, UDP, MQTT and NTP all run in a FreeRTOS task on core 0, so the mesh
  loop never waits on the network.
* Once NTP syncs, the mesh clock is set from it (only ever moved forward).
* Min/max/avg history (24 h at 5-min steps) covers battery, Tempest temperature
  and wind gust.
* `wx` returns a one-line weather summary over the CLI.
* Firmware update: `http://<node ip>/update` (admin login). `start ota` replies
  with that link instead of starting the stock OTA AP.
* "Guests get weather/MQTT values" (on by default) sends the weather to guest
  logins as well. Turn it off to restrict it to clients with the environment
  permission.
* Rain today survives soft reboots (saving config, OTA) but resets on power loss,
  because the Tempest's UDP feed only carries per-minute rain.
