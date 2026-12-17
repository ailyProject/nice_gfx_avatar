// BlueTalk 1.4.3 | ESP32-P4X + C5, ST7102, ES8311.
// Build with build.ps1 for the C5 transport. See README.md before uploading.
// Touch the upper-left Wi-Fi badge to set up the network. No credentials here.
// FullBody supplies the artwork. src/model/BlueFullBody.h adds dual-core rendering.
// Sound.h connects playback to lip sync. Robot.h drives the conversation.
#include <Arduino.h>
#include <Preferences.h>
#include <Wire.h>
#include <WiFi.h>
#include <ArduinoWebsockets.h>
#include <ArduinoJson.h>
#include <EspressifOpus.h>
#include <EspressifEs8311.h>
#include <Xiaozhi.h>
#include <xiaozhi/audio/Es8311Audio.h>
#include <xiaozhi/Assistant.h>
#include <NICE_GFX.h>
#include <Display/Presets/P4xSt7102ScaledPresentation.h>
#include <NiceGfxAvatar.h>
#include "src/model/BlueFullBody.h"
#include "Robot.h"

void setup() { blue::begin(); }
void loop() { blue::tick(); }

