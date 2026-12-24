# MeshCore Gateways

Two firmwares for the **Heltec V3** that connect things at home to a [MeshCore](https://meshcore.io) radio mesh. Unofficial, built on MeshCore v1.19.0.

| Firmware | What it does | Guide | Download |
|---|---|---|---|
| **Tempest Weather Gateway** | Shares a WeatherFlow Tempest station's weather over the mesh, and can double as a packet observer for LetsMesh, MeshMapper and RF Lab | [Guide](examples/tempest_sensor/README.md) | [Releases](https://github.com/sixtycyclehum/MeshCore/releases?q=Tempest) |
| **Sensor Gateway** (early release) | Reads and controls Home Assistant over the mesh, with no internet needed | [Guide](examples/sensor_gateway/README.md) | [Releases](https://github.com/sixtycyclehum/MeshCore/releases?q=%22Sensor+Gateway%22) |

Both have a web page for settings, channel bots, telemetry and an OLED display. Neither one bridges meshes over the internet. The Tempest firmware's optional packet observer reports what it hears to up to 8 MQTT hosts (LetsMesh, MeshMapper, RF Lab or your own broker); see its [guide](examples/tempest_sensor/README.md#packet-observer).

## Install

1. Download a file from the firmware's releases:
   - `-merged.bin` for a new install (erases the board)
   - `-update.bin` to update (keeps settings)
2. Open https://flasher.meshcore.io in Chrome or Edge → **Custom Firmware** → pick the file. Don't rename it.
3. Follow the guide for set-up.

## Build

```
pio run -e Heltec_v3_tempest_gateway
pio run -e Heltec_v3_sensor_gateway
```

## What's where

- `examples/tempest_sensor/` and `examples/sensor_gateway/`: the two firmwares
- Everything else is MeshCore itself

## Credits

[MeshCore](https://github.com/meshcore-dev/MeshCore) (MIT) does the radio and mesh work. Not affiliated with MeshCore, WeatherFlow or Home Assistant.
