#include <Arduino.h>
#include <FFat.h>
#include <NICE_GFX.h>
#include <Display/Presets/Jc4880ScaledPresentation.h>
#include <NiceGfxAvatar.h>
#include "src/model/BlackBobPortrait.h"
#include <algorithm>

using namespace nice_gfx_avatar;

constexpr int SceneWidth = 426, SceneHeight = 256, Stride = 432;
using Screen = nice_gfx::Jc4880ScaledPresentation<SceneWidth, SceneHeight,
    true, true, true, true, 32, false, Stride>;
Screen screen;
NiceGfxAvatar avatar(BlackBobPortrait);
bool ready = false;
bool mounted = false;
uint32_t previousUs = 0;
uint32_t lastMoodPeriod = UINT32_MAX;

void loadFileAvatar() {
    if (!mounted) mounted = FFat.begin(false);
    if (!mounted || !avatar.load(FFat, "/character.nsc")) {
        Serial.println("Cannot load FFat /character.nsc. Current avatar is still active.");
        return;
    }
    Serial.printf("Loaded /character.nsc: %d x %d\n", avatar.width(), avatar.height());
}

void setup() {
    Serial.begin(115200);
    if (!avatar.begin()) {
        Serial.println("Cannot load BlackBob portrait");
        return;
    }
    pinMode(23, OUTPUT);
    digitalWrite(23, HIGH);
    if (screen.begin() != nice_gfx::Status::Ok) {
        Serial.println("Display initialization failed");
        return;
    }
    Serial.println("m: BlackBob portrait, f: load /character.nsc");
    previousUs = micros();
    ready = true;
}

void loop() {
    if (!ready) { delay(100); return; }
    if (Serial.available()) {
        switch (Serial.read()) {
        case 'f': loadFileAvatar(); break;
        case 'm': if (!avatar.begin()) Serial.println("Cannot restore BlackBob portrait"); break;
        }
    }
    if (!ready) return;
    const uint32_t now = micros(), ms = millis();
    const uint32_t period = ms / 2200;
    if (period != lastMoodPeriod) {
        lastMoodPeriod = period;
        auto mood = static_cast<Mood>(period % unsigned(Mood::Count));
        avatar.setExpression(mood);
        Serial.println(moodKey(mood));
    }
    // Silent authoring preview: step through all five vowels and the resting mouth.
    const auto shape = static_cast<Viseme>((ms / 300) % 6);
    const bool speaking = shape != Viseme::Rest;
    avatar.update(float(now - previousUs) * 1e-6f,
                     {shape, speaking ? .82f : 0.f, .5f, speaking ? .55f : 0.f});
    previousUs = now;
    auto* frame = screen.acquire();
    if (!frame) { delay(1); return; }
    // Redraw the scene before compositing the portrait into the reused buffer.
    std::fill_n(frame, Stride * SceneHeight, std::uint16_t(0));
    const int w = std::min(avatar.width(), SceneWidth);
    const int h = std::min(avatar.height(), SceneHeight);
    if (!avatar.draw({frame, SceneWidth, SceneHeight, Stride},
                     (SceneWidth - w) / 2, (SceneHeight - h) / 2, w, h)) {
        Serial.println("Cannot draw portrait");
    }
    if (screen.submit() != nice_gfx::Status::Ok) {
        Serial.println("Display submission failed");
        ready = false;
    }
    delay(1);
}

