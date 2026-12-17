# Scoped ES8389 codec1.6.2 derivative

Fixed upstream commit af7b72fb2b73d4f513d3cede01c13518ab216735, Apache-2.0 (full LICENSE retained). Original files remain in the reports source snapshot. source.json records originalURL/rawSHA, derivedSHA, every relative include relocation and semantic patch.

The 12 C units and 16 headers follow the upstream directory layout for Arduino sketch compilation. The Korvo platform adapters use ESP-IDF's I2C master bus, I2S channel handles and SPI2_HOST. The ES8389 header can be included directly.

Patches propagate all ES8389 sample/bits/format failures; abort/unwind partial codec open when data/codec setup fails; and bound default TX writes to10ms with full-byte-count verification. Reconfiguration is a failure, never fake successful playback. PA ownership is outside this component. Rollback is best effort after a hardware bus fault.

Upstream metadata in upstream/ is provenance, not a standalone unchanged IDF component. Dependencies remain the installed IDF 6.1.1 I2S/I2C/GPIO/SPI/FreeRTOS/ringbuf/esp_hw_support; no SDK binaries are bundled. Source preparation is not compilation, registration, automatic installation, device initialization or audible validation.

The upstream runtime version macro still says1.6.0; do not rewrite that historical source. The locked commit and idf_component.yml identify the1.6.2 snapshot.

The ESP32 target requires Arduino-ESP32 4.0.0 and ESP-IDF 6.1.1 or newer. The I2C, I2S and SPI adapters use the current IDF drivers.
