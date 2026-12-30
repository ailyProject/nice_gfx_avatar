#include <Arduino.h>
#include <NICE_GFX.h>
#include <Display/Presets/Jc4880ScaledPresentation.h>
#include <NiceGfxAvatar.h>
#include "src/model/XiaoDeng.h"
#include <algorithm>

using namespace nice_gfx_avatar;
namespace xd = nice_gfx_avatar::xiao_deng;

constexpr int Width = 800, Height = 480;
constexpr bool SmoothTransitions = true;
constexpr unsigned Period = xd::FrameCount + (SmoothTransitions ? xd::TransitionFrames : 0);
nice_gfx::Jc4880ScaledPresentation<Width, Height> screen;
NiceGfxAvatar avatar(XiaoDeng);
xd::Player* player = nullptr;
bool automatic = true, redraw = true;
uint32_t lastMs = 0;

void showClip(unsigned number) {
    // Equivalent choices for 71: player->play("thumbs_up") or player->play("点赞").
    player->play(number);
    Serial.printf("小灯 %02u %s (%s)\n", number, xd::name(number), xd::key(number));
    redraw = true;
}

void skipClips(unsigned steps) {
    showClip((player->number() - 1 + steps) % xd::ClipCount + 1);
}

void listClips() {
    Serial.println("发送 01–72 循环播放指定表情，n 下一个，p 上一个，a 自动轮播，? 列表");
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
            automatic = false;
            showClip(code);
        } else Serial.println("编号无效，发送 ? 查看列表");
    } else if (c == 'n' || c == 'p') {
        automatic = false;
        skipClips(c == 'n' ? 1 : xd::ClipCount-1);
    } else if (c == 'a') {
        automatic = true;
        Serial.println("自动轮播");
    } else if (c == '?') {
        listClips();
    }
    code = digits = 0;
}

void setup() {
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
    Serial.println("小灯 | 14 开心，43 说话，71 点赞，发送 ? 查看列表");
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
        avatar.update(ticks * xd::FrameMs * .001f);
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
