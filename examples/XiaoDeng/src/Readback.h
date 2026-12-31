#pragma once
#include <Arduino.h>
#include <esp_heap_caps.h>
#include <esp_rom_crc.h>

// A diagnostic capture is read from the presented MIPI buffer, after rotation.
// Pairs of little-endian (run length, RGB565) keep white margins inexpensive.
template<class Display>
void readback(Display& display, unsigned width, unsigned height) {
    const unsigned count = width * height;
    auto* pixels = static_cast<uint16_t*>(heap_caps_malloc(count*2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    const auto sequence = display.stats().submitted;
    const auto start = millis();
    while (display.stats().presented != sequence && millis() - start < 100) delay(1);
    if (!pixels || !display.copyPresentedLandscape(sequence, pixels, count)) {
        heap_caps_free(pixels);
        Serial.println("Capture unavailable");
        return;
    }
    const auto crc = esp_rom_crc32_le(0, reinterpret_cast<const uint8_t*>(pixels), count*2);
    Serial.printf("XD565 %u %u %u %08lx\n", width, height, unsigned(sequence), (unsigned long)crc);
    Serial.flush();
    uint16_t buffer[512];
    unsigned n = 0;
    for (unsigned i = 0; i < count;) {
        const auto first = i++;
        while (i < count && i-first < 65535 && pixels[i] == pixels[first]) ++i;
        buffer[n++] = i-first;
        buffer[n++] = pixels[first];
        if (n == 512 || i == count) {
            if (Serial.write(reinterpret_cast<const uint8_t*>(buffer), n*2) != n*2) break;
            Serial.flush();
            n = 0;
        }
    }
    heap_caps_free(pixels);
    Serial.println("END XD565");
}
