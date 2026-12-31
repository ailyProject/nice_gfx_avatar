#include <Arduino.h>
#include <NICE_GFX.h>
#include <Display/Presets/Jc4880ScaledPresentation.h>
#include <NiceGfxAvatar.h>
#include "src/model/XiaoDeng.h"
#include "src/Readback.h"
#include <../examples/FullBody/src/codec/es8311.h>
#include <../examples/shared/ES8311VoicePlayer.h>
#include <../examples/shared/PresentationTiming.h>
#include <algorithm>

using namespace nice_gfx_avatar;
namespace xd = nice_gfx_avatar::xiao_deng;

constexpr int Width = 800, Height = 480;
constexpr bool SmoothTransitions = true;
constexpr unsigned Period = xd::FrameCount + (SmoothTransitions ? xd::TransitionFrames : 0);
nice_gfx::Jc4880ScaledPresentation<Width, Height, true, true, true> screen;
PresentationTiming timing;
NiceGfxAvatar avatar(XiaoDeng);
xd::Player* player = nullptr;
bool automatic = true, redraw = true;
uint32_t lastMs = 0, leadUs = 0;
unsigned mouthOpen = 0, mouthRound = 0;
bool audioTried = false, audioReady = false, resumeAuto = false;
bool queued = false, started = false;
unsigned nextVoice = 0, resumeClip = 0;
int track = -1;
uint32_t queuedAt = 0;

void showClip(unsigned number) {
    // Equivalent choices for 71: player->play("thumbs_up") or player->play("点赞").
    player->play(number);
    Serial.printf("小灯 %02u %s (%s)\n", number, xd::name(number), xd::key(number));
    redraw = true;
}

void skipClips(unsigned steps) {
    showClip((player->number() - 1 + steps) % xd::ClipCount + 1);
}

void stopVoice(bool restore) {
    if (track < 0) return;
    playback::stop();
    player->setSpeechActive(false);
    track = -1;
    if (restore) {
        automatic = resumeAuto;
        showClip(resumeClip);
    }
}

void playVoice() {
    if (!audioTried) {
        audioTried = true;
        audioReady = playback::begin(false, 48, /*reuseBus=*/false);
    }
    if (!audioReady || playback::errors.load()) {
        Serial.println("ES8311/I2S audio unavailable");
        return;
    }
    if (track < 0) {
        resumeClip = player->number();
        resumeAuto = automatic;
        automatic = false;
        player->setSpeechActive(true);
        showClip(43);
    }
    track = int(nextVoice);
    nextVoice = (nextVoice + 1) % blue_voice::clipCount;
    queued = started = false;
}

Speech voiceAtDisplay() {
    if (track < 0 || player->transitionFramesLeft()) return {};
    // Wait for the talking face before sending the first samples to the DAC.
    if (!queued) {
        playback::requested.store(track);
        queuedAt = millis();
        queued = true;
    }
    int audible;
    const auto speech = playback::current(leadUs, &audible);
    if (audible == track) {
        started = true;
        return speech;
    }
    if (started || playback::errors.load() || millis()-queuedAt > 2000) {
        Serial.println(started && !playback::errors.load() ? "Voice finished" : "Voice playback failed");
        stopVoice(true);
    }
    return speech;
}

void printStatus() {
    const auto st = screen.stats();
    Serial.printf("XD ms=%lu id=%02u frame=%u bridge=%u sent=%lu shown=%lu lead_us=%lu "
                  "track=%d dma=%u errors=%u shapes=%02x open=%u round=%u\n",
                  (unsigned long)millis(), player->number(), player->frame(), player->transitionFramesLeft(),
                  (unsigned long)st.submitted, (unsigned long)st.presented, (unsigned long)leadUs,
                  track+1, playback::completed.load(), playback::errors.load(),
                  playback::voiceMask.load(), mouthOpen, mouthRound);
}

void listClips() {
    Serial.println("发送 01–72 循环播放指定表情，n 下一个，p 上一个，a 自动轮播，v 播放下一段对白，s 停止，i 状态，? 列表");
    for (unsigned n = 1; n <= xd::ClipCount; ++n)
        Serial.printf("%02u %s  %s\n", n, xd::name(n), xd::key(n));
}

void command(int c) {
    static unsigned code = 0, digits = 0;
    if (c >= '0' && c <= '9') {
        code = code*10 + unsigned(c-'0');
        if (++digits < 2) return;
    }
    if (digits == 2 || (digits && (c == '\r' || c == '\n'))) {
        if (xd::name(code)) {
            stopVoice(false);
            automatic = false;
            showClip(code);
        } else Serial.println("编号无效，发送 ? 查看列表");
    } else if (c == 'n' || c == 'p') {
        stopVoice(false);
        automatic = false;
        skipClips(c == 'n' ? 1 : xd::ClipCount-1);
    } else if (c == 'v') {
        playVoice();
    } else if (c == 's') {
        stopVoice(true);
    } else if (c == 'i') {
        printStatus();
    } else if (c == 'c') {
        printStatus();
        readback(screen, Width, Height);
    } else if (c == 'a') {
        stopVoice(true);
        automatic = true;
        Serial.println("自动轮播");
    } else if (c == '?') {
        listClips();
    }
    code = digits = 0;
}

void setup() {
#if ARDUINO_USB_CDC_ON_BOOT && ARDUINO_USB_MODE
    Serial.setTxBufferSize(8192);
    Serial.setTxTimeoutMs(300);
#endif
    Serial.begin(115200);
    if (!avatar.begin()) {
        Serial.println("Cannot load XiaoDeng");
        return;
    }
    pinMode(23, OUTPUT);
    digitalWrite(23, HIGH);
    if (screen.begin() != nice_gfx::Status::Ok) {
        Serial.println("Display initialization failed");
        return;
    }
    player = xd::player(avatar);
    player->setTransitions(SmoothTransitions);
    Serial.println("小灯 | 14 开心，43 说话，71 点赞，v 语音对口型，? 列表");
    showClip(14);
}

void loop() {
    if (!player) { delay(100); return; }
    while (Serial.available()) command(Serial.read());

    const uint32_t now = millis();
    unsigned ticks = (now - lastMs) / xd::FrameMs;
    if (!redraw && !ticks) { delay(1); return; }
    auto* pixels = screen.acquire();
    if (!pixels) {
        if (screen.status() != nice_gfx::Status::Ok) {
            Serial.println("Display stopped");
            player = nullptr;
        }
        delay(1);
        return;
    }

    leadUs = timing.leadUs(screen);
    const Speech speech = voiceAtDisplay();
    if (redraw) {
        lastMs = now;
    } else {
        lastMs += ticks * xd::FrameMs;
        // A transition precedes the new animation only when the clip changes.
        const unsigned bridge = player->transitionFramesLeft();
        const unsigned untilNext = bridge + xd::FrameCount - player->frame();
        if (automatic && ticks >= untilNext) {
            ticks -= untilNext;
            skipClips(1 + ticks / Period);
            ticks %= Period;
        } else if (!automatic && ticks >= bridge) {
            ticks = bridge + (ticks - bridge) % xd::FrameCount;
        }
        const auto& pose = avatar.update(ticks * xd::FrameMs * .001f, speech);
        mouthOpen = unsigned(pose.open * 100 + .5f);
        mouthRound = unsigned(pose.round * 100 + .5f);
    }
    redraw = false;
    std::fill_n(pixels, Width * Height, std::uint16_t(0xffff));
    if (!avatar.draw({pixels, Width, Height, Width})) {
        screen.cancel();
        Serial.println("Cannot draw XiaoDeng");
        player = nullptr;
    } else if (screen.submit() != nice_gfx::Status::Ok) {
        Serial.println("Display submission failed");
        player = nullptr;
    }
}
