#pragma once
#include <NiceGfxAvatar.h>
#include "raster.h"
#include <cstring>

namespace nice_gfx_avatar {
namespace xiao_deng {

inline constexpr unsigned ClipCount = sizeof(art::Names)/sizeof(*art::Names);
inline constexpr unsigned FrameCount = 80, FrameMs = 40, TransitionFrames = 8;
inline constexpr unsigned DurationMs = FrameCount * FrameMs;
static_assert(sizeof(art::Keys)/sizeof(*art::Keys) == ClipCount);
static_assert(sizeof(art::Offsets)/sizeof(*art::Offsets) == ClipCount * FrameCount);

inline const char* name(int number) {
    return number >= 1 && number <= int(ClipCount) ? art::Names[number-1] : nullptr;
}

inline const char* key(int number) {
    return number >= 1 && number <= int(ClipCount) ? art::Keys[number-1] : nullptr;
}

class Player final : public AvatarRenderer {
public:
    explicit Player(int background) : background_(background) {}

    // Clip numbers are one-based, like the labels in the gallery.
    bool play(int number) {
        if (!name(number)) return false;
        select(number-1, false);
        return true;
    }
    bool play(const char* title) {
        if (!title) return false;
        for (unsigned i = 0; i < ClipCount; ++i) {
            if (std::strcmp(title, art::Keys[i]) == 0 || std::strcmp(title, art::Names[i]) == 0) {
                select(i, false);
                return true;
            }
        }
        // Common library keys such as "neutral" and "winking" also work.
        Mood mood;
        if (!moodFromKey(title, mood)) return false;
        select(moodClip(mood), false);
        return true;
    }
    unsigned number() const { return clip_ + 1; }
    unsigned frame() const { return timeUs_ / FrameUs; }
    unsigned transitionFramesLeft() const { return (remainingUs_ + FrameUs - 1) / FrameUs; }
    void setTransitions(bool enabled) {
        transitions_ = enabled;
        if (!enabled) remainingUs_ = 0;
    }

    // Pin the live mouth during a known playback interval, including long
    // pauses. Otherwise speech detection releases the mouth after two seconds.
    void setSpeechActive(bool active) {
        const unsigned prev = visibleClip();
        speechActive_ = active;
        if (!active) voiceHold_ = 0;
        if (prev != visibleClip()) restart(true);
    }

    void setMood(Mood mood) override {
        const unsigned next = moodClip(mood);
        if (!followMood_ || clip_ != next) select(next, true);
        updated_ = false;
    }

    void advance(float dt, const Speech& speech) override {
        if (!(dt > 0) || !std::isfinite(dt)) return;
        updated_ = true;
        // Keep a closed conversational mouth through short pauses.
        const unsigned prev = visibleClip();
        if (speech.shape != Viseme::Rest || speech.open > .045f || speech.energy > .065f)
            voiceHold_ = 2.f;
        else
            voiceHold_ = std::max(0.f, voiceHold_ - dt);
        if (prev != visibleClip()) restart(true);

        // The bridge is extra time. Keep the whole authored clip, even after
        // a delayed display submission, and never insert a blink on loop.
        if (dt >= (DurationMs + TransitionFrames*FrameMs)*.001f)
            dt = std::fmod(dt - remainingUs_*1e-6f, DurationMs*.001f) + remainingUs_*1e-6f;
        const unsigned elapsed = unsigned(dt*1e6f + .5f);
        const unsigned spent = std::min(elapsed, remainingUs_);
        remainingUs_ -= spent;
        timeUs_ = (timeUs_ + elapsed - spent) % (1000 * DurationMs);
    }

    bool render(Surface target, const Pose& pose) override {
        // Standard moods follow the library's return to neutral. Direct play()
        // selections loop until the application makes another selection.
        if (followMood_ && updated_ && clip_ != moodClip(pose.mood))
            select(moodClip(pose.mood), true);
        const bool live = speechActive_ || voiceHold_ > 0;
        auto lamp = detail::Sample::at(visibleClip()*FrameCount + frame(), live ? &pose : nullptr);
        if (remainingUs_) {
            const float t = 1.f - float(remainingUs_) / (TransitionFrames*FrameUs);
            lamp = detail::Sample::between(from_, lamp, t);
        }
        if (!raster_.paint(target, lamp, background_))
            return false;
        shown_ = lamp;
        hasFrame_ = true;
        return true;
    }

private:
    static constexpr unsigned FrameUs = 1000*FrameMs;

    static unsigned moodClip(Mood mood) {
        // One-based expression numbers in Mood order.
        static constexpr unsigned codes[] = {
            17,14,2,34,21,59,3,1,69,23,45,44,70,46,49,32,26,13,20,51,10,5,47
        };
        static_assert(sizeof(codes)/sizeof(*codes) == unsigned(Mood::Count));
        const unsigned i = unsigned(mood);
        return codes[i < unsigned(Mood::Count) ? i : 0] - 1;
    }
    unsigned visibleClip() const {
        constexpr unsigned talk = 43-1; // 说话
        return (speechActive_ || voiceHold_ > 0) && followMood_ && clip_ == moodClip(Mood::Calm) ? talk : clip_;
    }
    void restart(bool change) {
        // If a command interrupts a blink, continue from the last image the
        // user actually saw, including the partially closed eyes.
        from_ = shown_;
        remainingUs_ = transitions_ && hasFrame_ && change ? TransitionFrames*FrameUs : 0;
        timeUs_ = 0;
    }
    void select(unsigned index, bool follow) {
        const unsigned prev = visibleClip();
        clip_ = index;
        followMood_ = follow;
        restart(prev != visibleClip() || remainingUs_);
    }

    detail::Raster raster_;
    detail::Sample from_{}, shown_{};
    int background_;
    unsigned clip_ = moodClip(Mood::Calm);
    unsigned timeUs_ = 0, remainingUs_ = 0;
    float voiceHold_ = 0;
    bool speechActive_ = false;
    bool followMood_ = true, updated_ = false, transitions_ = true, hasFrame_ = false;
};

inline bool load(NiceGfxAvatar& avatar, int background) {
    return avatar.loadRenderer(std::unique_ptr<Player>(new(std::nothrow) Player(background)), 320, 320);
}
} // namespace xiao_deng

inline constexpr AvatarModel XiaoDeng{xiao_deng::load};

namespace xiao_deng {
inline Player* player(NiceGfxAvatar& avatar) {
    return static_cast<Player*>(avatar.renderer(XiaoDeng));
}
}
} // namespace nice_gfx_avatar
