// Desktop smoke test. See ../README.md for build instructions.
#include "../src/model/XiaoDeng.h"
#include <algorithm>
#include <cstdlib>
#include <cmath>
#include <cstdio>
#include <vector>

using namespace nice_gfx_avatar;
namespace xd = nice_gfx_avatar::xiao_deng;

#define CHECK(expr) do { if (!(expr)) { \
    std::fprintf(stderr, "Line %d: %s\n", __LINE__, #expr); \
    std::exit(1); \
} } while (false)

int main() {
    NiceGfxAvatar avatar(XiaoDeng);
    CHECK(!xd::player(avatar) && avatar.begin());
    CHECK(avatar.width() == 320 && avatar.height() == 320);
    auto* player = xd::player(avatar);
    CHECK(player);
    constexpr int side = 320, stride = 327;
    std::vector<std::uint16_t> pixels(stride*side);
    const Surface dst{pixels.data(), side, side, stride};
    const auto render = [&] {
        std::fill(pixels.begin(), pixels.end(), 0x1234);
        CHECK(avatar.draw(dst));
        for (int y = 0; y < side; ++y)
            for (int x = side; x < stride; ++x) CHECK(pixels[y*stride+x] == 0x1234);
        CHECK(pixels[0] == 0x1234);
        CHECK(std::count(pixels.begin(), pixels.end(), xd::art::Palette[1]) > 8000);
    };

    player->setTransitions(false);
    for (unsigned n = 1; n <= xd::ClipCount; ++n) {
        CHECK(player->play(xd::key(n)) && player->number() == n);
        CHECK(player->play(xd::name(n)));
        CHECK(player->number() == n);
        render();
        const auto first = pixels;
        bool animated = false;
        for (unsigned frame = 1; frame < xd::FrameCount; ++frame) {
            avatar.update(.04f);
            CHECK(player->frame() == frame);
            render();
            animated |= first != pixels;
        }
        CHECK(animated);
        avatar.update(.04f);
        render();
        CHECK(player->frame() == 0 && pixels == first);
    }
    CHECK(!xd::key(0) && !xd::key(73) && !xd::name(-1) && !xd::name(73));
    CHECK(!player->play(0) && !player->play(73) && !player->play(-1));
    CHECK(!player->play(nullptr) && !player->play("unknown"));
    CHECK(player->number() == 72);
    avatar.update(3.37f);
    avatar.update(-1.f);
    avatar.update(NAN);
    CHECK(player->frame() == 4);

    for (unsigned i = 0; i < unsigned(Mood::Count); ++i) {
        CHECK(avatar.setExpression(moodKey(Mood(i))));
        avatar.update(.04f);
        render();
        const unsigned expected = player->number();
        CHECK(xd::name(expected) && player->play(moodKey(Mood(i))));
        CHECK(player->number() == expected);
    }
    CHECK(avatar.setExpression("happy"));
    avatar.update(.04f);
    render();
    CHECK(player->number() == 14);
    avatar.update(10.1f);
    render();
    CHECK(player->number() == 17);

    // Only the mouth should move when Speech changes on a registered frame.
    NiceGfxAvatar other(XiaoDeng);
    CHECK(other.begin());
    CHECK(xd::player(other)->play(43) && player->play("说话"));
    std::vector<std::uint16_t> silent(pixels.size());
    for (int i = 0; i < 80; ++i) {
        avatar.update(.04f, {Viseme::A, 1.f, .1f, .8f});
        other.update(.04f);
        render();
        std::fill(silent.begin(), silent.end(), 0x1234);
        CHECK(other.draw({silent.data(), side, side, stride}));
        int changed = 0;
        for (int y = 0; y < side; ++y) {
            for (int x = 0; x < side; ++x) {
                if (pixels[y*stride+x] == silent[y*stride+x]) continue;
                CHECK(x >= 130 && x < 160 && y >= 140 && y < 170);
                ++changed;
            }
        }
        CHECK(changed > 10);
    }
    // An explicit playback interval keeps the mouth closed through long
    // pauses. Releasing it restores the original frame without a time jump.
    player->setSpeechActive(true);
    for (unsigned i = 0; i < 60; ++i) {
        avatar.update(.04f);
        other.update(.04f);
    }
    render();
    std::fill(silent.begin(), silent.end(), 0x1234);
    CHECK(other.draw({silent.data(), side, side, stride}));
    CHECK(pixels != silent);
    player->setSpeechActive(false);
    render();
    CHECK(pixels == silent);

    CHECK(player->play("thumbs_up") && player->number() == 71);
    CHECK(xd::player(other)->number() == 43);

    // A partially visible scaled avatar must match the corresponding crop.
    std::vector<std::uint16_t> whole(480*480, 0x1234);
    CHECK(avatar.draw({whole.data(),480,480,480}, 0,0,480,480));
    std::fill(pixels.begin(), pixels.end(), 0x1234);
    CHECK(avatar.draw(dst, -80,-90,480,480));
    for (int y = 0; y < side; ++y)
        for (int x = 0; x < side; ++x)
            CHECK(pixels[y*stride+x] == whole[(y+90)*480+x+80]);
    // Test seamless entry, progression and exit for all adjacent pairs.
    player->setTransitions(true);
    for (unsigned n = 1; n <= xd::ClipCount; ++n) {
        player->setTransitions(false);
        CHECK(player->play(n));
        avatar.update(3.16f);
        render();
        const auto end = pixels;
        const unsigned next = n % xd::ClipCount + 1;
        CHECK(player->play(next));
        render();
        const auto start = pixels;
        player->setTransitions(true);
        CHECK(player->play(n));
        avatar.update(3.48f);
        render();
        CHECK(pixels == end);
        CHECK(player->play(next));
        render();
        CHECK(pixels == end);
        for (unsigned i = 1; i <= xd::TransitionFrames; ++i) {
            avatar.update(.04f);
            render();
            CHECK(player->transitionFramesLeft() == xd::TransitionFrames-i);
            CHECK(player->frame() == 0);
            if (i == xd::TransitionFrames/2) CHECK(pixels != start && pixels != end);
        }
        CHECK(pixels == start);
        avatar.update(3.2f);
        render();
        CHECK(pixels == start && !player->transitionFramesLeft());
    }

    // Retarget a partially closed blink without losing the visible pose.
    for (unsigned n : {7u,59u,43u,71u}) {
        const auto before = pixels;
        CHECK(player->play(n));
        render();
        CHECK(pixels == before);
        avatar.update(.12f);
        render();
    }
    avatar.update(.24f);
    CHECK(!player->transitionFramesLeft() && player->frame() == 1);
    CHECK(avatar.setExpression("happy"));
    avatar.update(.04f);
    render();
    CHECK(player->number() == 14 && player->transitionFramesLeft() == xd::TransitionFrames-1);
    player->setTransitions(false);
    CHECK(player->frame() == 0 && !player->transitionFramesLeft());
    avatar.end();
    CHECK(!xd::player(avatar));
    std::puts("XiaoDeng OK: 72 bilingual clips, 5760 frames, 72 transitions, 23 moods, speech and clipping");
}
