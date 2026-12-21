# Tempest Weather Gateway for MeshCore

MeshCore sensor firmware for the **Heltec V3** that puts a **WeatherFlow Tempest** on the mesh.

- Weather as telemetry, plus plain-English `wx` replies from a channel bot
- Web page for all settings, with a command console
- OLED weather display
- MQTT inputs and an optional packet observer (LetsMesh, MeshMapper, custom)

**Install:** get the latest [release](https://github.com/sixtycyclehum/MeshCore/releases/latest), open https://flasher.meshcore.io → Custom Firmware → pick the `-merged.bin` file.

**Docs:** [examples/tempest_sensor/README.md](examples/tempest_sensor/README.md)

**Build:** `pio run -e Heltec_v3_tempest_gateway`

Unofficial. Built on [MeshCore](https://github.com/meshcore-dev/MeshCore) (MIT).
