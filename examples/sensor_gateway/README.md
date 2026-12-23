# Sensor Gateway

MeshCore sensor firmware for the Heltec V3. Read and control Home Assistant entities over the
mesh. No internet needed.

**This is not a mesh bridge.** Mesh packets are never sent over MQTT or the internet. MQTT only links
the node to your own Home Assistant: entity states in, commands out, and the node's own status.

`shoplights.on` → `Shop lights: ON`

## Install

At https://flasher.meshcore.io → **Custom Firmware**:

- `-merged.bin`: new install. Erases the board, including its identity.
- `-update.bin`: update. Keeps settings. Also works from the board's `/update` page.

Or build it: `pio run -e Heltec_v3_sensor_gateway -t erase -t upload`

## Setup

1. Join Wi-Fi `Sensor-GW-XXXX` (password `password`) → http://192.168.4.1, login `admin` / `password`.
2. **Settings:** Wi-Fi, radio preset (starts on EU), node name, and a **new admin password**.
   Control over the mesh stays off until the password is changed.
3. **Settings → MQTT broker:** use its IP address. For outages, point NTP server 1 at your router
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
| `list`, `list 2` | what you can use here (`!list` on Public) |

They work on bot channels, in DMs, and in an admin's Command Line. The reply comes from the state
topic. If it doesn't change in time you get `sent but NOT confirmed`; if MQTT is down, the command
is refused, never sent late.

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
  Use a private channel. Control is never allowed on Public.
- Three wrong PINs lock that sender (or channel) out for 5 minutes, then longer.
- Recorded messages can't be replayed. Commands more than 10 minutes off the node's clock are refused.

## Home Assistant side

States out, in `configuration.yaml` (publishes `ha/switch/shop_lights/state`):

```yaml
mqtt_statestream:
  base_topic: ha
  publish_attributes: true
  include:
    entities: [switch.shop_lights, lock.front_door]
```

Commands in, one automation per entity:

```yaml
triggers:
  - trigger: mqtt
    topic: sensorgw/xxxx/set/shoplights     # the entity's command topic
actions:
  - action: "switch.turn_{{ trigger.payload | lower }}"
    target: { entity_id: switch.shop_lights }
```

For a lock, use `lock.{{ trigger.payload | lower }}`. Devices already on MQTT (Zigbee2MQTT, ESPHome,
Tasmota) can use their own topics directly.

The node also shows up in Home Assistant by itself: online, battery, Wi-Fi, mesh activity, last command.

## Notes

- Telemetry: an entity can also be sent as an LPP value on channel 2–255. Subscribers only get what
  guests may read.
- MQTT messages over 2 KB are ignored.
- Screen: PRG wakes it, hold PRG to power off.
- Rescue over serial: `wifi ssid <name>`, `wifi pass <password>`, `wifi apply`. Also `wifi`, `mqtt`, `ver`.

## Credits

Built on MeshCore (MIT). Not affiliated with MeshCore or Home Assistant.
