# Sensor Gateway

MeshCore sensor firmware for the Heltec V3. Read and control Home Assistant entities over the
mesh. No internet needed.

**This is not a mesh bridge.** Mesh packets are never sent over MQTT or the internet. The node only
talks to your own Home Assistant, on your own network.

`shoplights.on` → `Shop lights: ON`

**[User guide (PDF)](https://github.com/sixtycyclehum/MeshCore/releases/download/sensor-gateway-v0.2.0/Sensor_Gateway_User_Guide_v0.2.0.pdf)**: set-up step by step, with pictures. This page is the short version.

## Install

At https://flasher.meshcore.io → **Custom Firmware**:

- `-merged.bin`: new install. Erases the board, including its identity.
- `-update.bin`: update. Keeps settings. Also works from the board's `/update` page.

Or build it: `pio run -e Heltec_v3_sensor_gateway -t erase -t upload`

## Setup

1. Join Wi-Fi `Sensor-GW-XXXX` (password `password`) → http://192.168.4.1, login `admin` / `password`.
2. **Settings:** Wi-Fi, radio preset (starts on EU), node name, and a **new admin password**.
   Control over the mesh stays off until the password is changed.
3. **Settings → Home Assistant:** see below. For outages, point NTP server 1 at your router
   or Home Assistant.
4. **Entities:** add one per thing. Test it from the page.
5. **Channel bots:** pick a channel and which entities it offers.

## Commands

| Send | |
|---|---|
| `shoplights` or `shoplights?` | state |
| `shoplights.on`, `thermostat.68` | control |
| `door.unlock 4821` | with a PIN, if the entity has one |
| `yes 42` | answers a confirm step, within 60 s |
| `list`, `list 2` | what you can use here |

They work on bot channels and in an admin's Command Line. DMs work too, but only from software that can
message a sensor node. The official MeshCore app can't at the moment. The reply comes from the device's
state in Home Assistant. If it doesn't change in time you get `sent but NOT confirmed`; if Home Assistant is down, the
command is refused, never sent late.

## Pins on the board

An entity can also be a pin on the board. It works with no Wi-Fi, broker or Home Assistant.

| Type | Does |
|---|---|
| switch | output, stays on or off; can turn itself off after a set time |
| button | output, one short pulse |
| sensor | input, on or off, such as a door contact between the pin and GND |

- Use GPIO **2, 4, 5, 6 or 7**. The others are taken by the radio, screen, battery, USB or GPS.
- 3.3 V only. A pin can signal a relay board or MOSFET, not power a load.
- Pins float for a moment while the board restarts.
- The reply tells you what the pin did, not whether the thing on the other end worked.
- **Share it with Home Assistant** adds it there by itself. Anyone on your broker can then switch it,
  without the mesh permissions or PIN.

## Measuring a 12 V battery

Add a pin, type **voltage** (GPIO 2, 4, 5, 6 or 7):

```
battery + --[1 A fuse]--[100k]--+-- GPIO
                                +--[22k]--- GND
                                +--[100nF]- GND
battery - ------------------------- GND
```

- **Before connecting the pin**, check that the middle point reads under 3 V. With this divider it can measure up to about 16 V.
- Enter what a multimeter reads on the battery and the gateway corrects itself.
- Pick the **battery type** and replies say so: `Battery: 11.9 V, LOW`.

| | Very low | Low | Charging |
|---|---|---|---|
| Lead-acid, AGM | under 11.6 V | under 12.1 V | 13.1 V and up |
| LiFePO4 | under 12.0 V | under 12.8 V | 13.7 V and up |

These are for a resting battery. A heavy load pulls the voltage down, so it can say LOW early.
You can change all three limits.

## Please keep bots off Public

**Don't put a bot on the Public channel.** Every reply goes to everyone in range and uses airtime the whole mesh
shares. Use a private channel, or a #hashtag channel people can choose to join. The firmware still allows it for
those who have a good reason and their mesh's agreement, but warns you every time. Control and alerts never work there.

## Ping and path

Tick **Answer ping and path** on a channel bot. It's separate for each channel, and off to begin with.

- `ping` → `@[Ann] pong, 2 hops, SNR 7.5 dB`
- `path` → `@[Ann] 2 hops: 3359 > 436D, SNR 7.5 dB` (the repeaters in order, starting at Ann's end)

SNR is how well the gateway heard the last hop. **Min seconds between replies** on the bot limits these too.

## Alerts

The gateway can send a message by itself when a number goes above or below a limit: a battery, a freezer, a tank.
**Edit** the entity and press **Add alert**. Up to 6 for each entity, 24 in total.

- **Send to** a bot's channel, or a DM to someone under **People**. Never to Public.
- **For at least** ignores short dips, like a pump starting.
- **Repeat** as often as you set, until it's back to normal.
- **Back to normal once past the limit by** stops a value hovering at the limit from sending over and over.
- A lost connection is not an alert, and a restart doesn't send the same alert again.
- For a DM, that person needs this node in their contacts, and should log in to it once. Then it tries up to 3
  times and the command log shows whether their radio confirmed it.

## Combining entities

For things wired in separate parts, like a garage door with its own open and close relays and a separate
sensor. Add the parts first, then **Entities → Combine entities**:

- **State comes from** the sensor, never from what was last sent.
- Each word (`garage.open`) runs one command of one part (`open.on`). **But first** can release the other one (`close.off`).
- **Reply** once the sensor says it's done, or straight away, in your own words if you like. Problems always
  get the standard message.
- It has its own permissions and extra step. Untick the parts on the bot to make it the only way in.

## Who can do what

| Level | Channel | DM / Command Line |
|---|---|---|
| Anyone | yes | anyone logged in |
| Guests | no | guest or admin password |
| Listed people | no | listed public keys, admins |
| Admins | no | admins |

- Control defaults to listed people + admins. For control from a channel, set the entity to
  **Anyone** and turn on **Allow control** for that bot.
- Channel senders can't be verified: anyone with the key can send, and can read a PIN sent there.
  Use a private channel, shared only with people who should have that control: the key is the
  permission. Control is never allowed on Public.
- Three wrong PINs lock that sender (or channel) out for 5 minutes, then longer.
- Recorded messages can't be replayed. Commands more than 10 minutes off the node's clock are refused.

## Home Assistant

The gateway talks straight to Home Assistant on your local network. No topics, no automations.

1. In Home Assistant, add a user for it: **Settings → People → Users → Add user**. Leave Administrator
   off and allow local access only.
2. Log in as that user in a private window. Under its **profile → Security**, create a long-lived access
   token.
3. In the gateway's **Settings → Home Assistant**, enter `<IP address>:8123` and the token.
4. **Entities → Add from Home Assistant:** search, click **Add**, done.

Works with lights, switches, fans, locks, covers, valves, thermostats, numbers, buttons, scenes, scripts,
automations and sirens. Anything else is read-only. Opening a lock, garage or gate asks to confirm.

The token is stored on the board unencrypted, and travels over plain http on your network. That's why
it should belong to a limited user. If the board is lost, delete the token in Home Assistant.

## MQTT (optional)

Use it to share pins and the node's own status with Home Assistant, or to connect an entity to your own
topics: a state topic, a command topic, and the payload and state for each word. **Settings → MQTT broker.**
With it on, the node shows up in Home Assistant by itself.

## Notes

- Telemetry: an entity can also be sent as an LPP value on channel 2–255. Subscribers only get what
  guests may read.
- MQTT messages over 2 KB are ignored.
- Hashtag channels are always lower case, as in the apps.
- Drag entities on the web page to put them in order. The screen and `list` follow it.
- Screen: press PRG to wake it, then to step through your entities. Double-tap for the Wi-Fi and battery page. Hold PRG to switch the one showing (the bottom line says what it will do). On the Wi-Fi page, holding it powers off; press RST to start it again. Anyone at the board can do this; untick it under Settings > Screen if that matters.
- Rescue over serial: `wifi ssid <name>`, `wifi pass <password>`, `wifi apply`. Also `wifi`, `mqtt`, `ver`.
- From an admin's Command Line: `mqtt host <ip[:port]>`, `mqtt user`, `mqtt pass`, `mqtt on|off`, `mqtt apply`,
  `bot <1-8> on|off`, `ver gateway`. Entities and bots are set up on the web page. Mesh settings can
  also be changed in the app.

## Credits

Built on MeshCore (MIT). Not affiliated with MeshCore or Home Assistant.
