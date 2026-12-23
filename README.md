# Sensor Gateway for MeshCore

MeshCore sensor firmware for the **Heltec V3** that puts your **Home Assistant** on the mesh, for when the internet is down.

- Ask for a state (`shoplights`) or control something (`shoplights.on`), confirmed by Home Assistant
- Channel bots, DMs and telemetry, with access levels, PINs and a command log
- Web page for all settings, states on the OLED

**Not a mesh bridge:** mesh packets never go over MQTT or the internet. MQTT only links the node to your own Home Assistant.

**Install:** get the latest Sensor Gateway from [releases](https://github.com/sixtycyclehum/MeshCore/releases?q=%22Sensor+Gateway%22), open https://flasher.meshcore.io → Custom Firmware → pick the `-merged.bin` file.

**Docs:** [examples/sensor_gateway/README.md](examples/sensor_gateway/README.md)

**Build:** `pio run -e Heltec_v3_sensor_gateway`

Unofficial. Built on [MeshCore](https://github.com/meshcore-dev/MeshCore) (MIT).
