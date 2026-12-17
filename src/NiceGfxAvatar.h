#pragma once

#if defined(ARDUINO_ARCH_ESP32)
#include <esp_arduino_version.h>
#if ESP_ARDUINO_VERSION < ESP_ARDUINO_VERSION_VAL(4, 0, 0)
#error "Arduino-ESP32 4.0.0 or newer is required"
#endif
#endif
#if defined(ESP_PLATFORM) || defined(ARDUINO_ARCH_ESP32)
#include <esp_idf_version.h>
#if ESP_IDF_VERSION < ESP_IDF_VERSION_VAL(6, 1, 1)
#error "ESP-IDF 6.1.1 or newer is required"
#endif
#endif
#include "avatar.h"
#include "voice.h"
#include "eye_morph.h"
#include "photo_lips.h"
#include <memory>
#include <new>

#ifdef ARDUINO_ARCH_ESP32
namespace fs { class FS; }
#endif

namespace nice_gfx_avatar {
class NiceGfxAvatar;
// A negative background selects the model's default background behavior.
struct AvatarModel {
    bool (*load)(NiceGfxAvatar& avatar, int background) = nullptr;
};

class AvatarRenderer {
public:
    virtual ~AvatarRenderer() = default;
    virtual void setMood(Mood) {}
    virtual void advance(float, const Speech&) {}
    virtual bool render(Surface target, const Pose& pose) = 0;
    // Opt in for renderers that always paint a complete, opaque, native-size image.
    virtual bool requiresNativeFrame() const { return false; }
    // draw(surface) can use natural size even for a renderer that supports scaling.
    virtual bool usesNativeSizeByDefault() const { return requiresNativeFrame(); }
    // Large renderer instances use PSRAM when available.
    static void* operator new(std::size_t size, const std::nothrow_t&) noexcept;
    static void operator delete(void* storage) noexcept;
    static void operator delete(void* storage, const std::nothrow_t&) noexcept;
};
struct PortraitWarpWorker;
// Optional photographic performance in native canvas pixels, around the neck.
struct PhotoGesture {
    float x=0,y=0,roll=0,pitchScale=0,turnDepth=0,shoulderLift=0,shoulderX=0,jawDrop=0;
    Point irises[2]{};
    float irisRadiusX=0,irisRadiusY=0,lookX=0;
    // Small out-of-plane rotations about the ears in a near-frontal portrait.
    float pitchRadians=0,yawRadians=0;
    // Half the distance between ear centers in canvas pixels, for yaw registration.
    float earHalfSpan=0;
};

class NiceGfxAvatar {
public:
    static constexpr int DefaultSize = 256;
    NiceGfxAvatar() = default;
    explicit NiceGfxAvatar(AvatarModel model, int background = -1)
        : startupModel_(model), startupBackground_(background) {}
    ~NiceGfxAvatar();
    NiceGfxAvatar(const NiceGfxAvatar&) = delete;
    NiceGfxAvatar& operator=(const NiceGfxAvatar&) = delete;

    // An instance without a startup model is ready for a subsequent file load.
    bool begin();
    // A custom renderer can fit its drawing to the supplied target. The dimensions
    // here tell callers the model's natural size.
    bool loadRenderer(std::unique_ptr<AvatarRenderer> renderer, int width, int height);
    AvatarRenderer* renderer(AvatarModel model) {
        return model.load && model.load == activeModel_.load ? renderer_.get() : nullptr;
    }
    // An LZ4 block containing a complete NSC1 pack. The avatar owns the decoded pack.
    bool loadCompressedCharacter(const std::uint8_t* data, std::size_t size,
                                 std::size_t unpackedSize, int background = -1);
    // Borrow a complete NSC1 file. Keep its bytes immutable until the next successful load or end().
    bool load(const void* bytes, std::size_t size);
#ifdef ARDUINO_ARCH_ESP32
    // Read and own an NSC1 file from an already mounted LittleFS, FFat or SD filesystem.
    bool load(fs::FS& filesystem, const char* path);
#endif
    void end();
    int width() const { return width_; }
    int height() const { return height_; }
    // Borrow measured lip boundaries for this character until end() or the next load.
    void setPhotoLipProfile(const PhotoLipProfile& profile){lipProfile_=&profile;}
    // Call once per control message; resending the same expression renews its lifetime.
    bool setExpression(const char* key) {
        Mood mood;
        if (!moodFromKey(key,mood)) return false;
        setExpression(mood);
        return true;
    }
    void setExpression(Mood mood) {
        if (unsigned(mood) >= unsigned(Mood::Count)) return;
        mood_=mood;
        animator_.expressionCommand();
        if (renderer_) renderer_->setMood(mood);
    }
    const Pose& update(float dtSeconds, const Speech& speech = {}, float motion = 1) {
        if (renderer_) renderer_->advance(dtSeconds, speech);
        if (photo_) {
            return animator_.step(dtSeconds, mood_, speech, motion * .48f);
        }
        return animator_.step(dtSeconds, mood_, speech, motion);
    }
    void blink() { animator_.blink(); }
    void nod() { animator_.nod(); }
    bool draw(Surface target);
    // Coordinates are relative to the target. Clip at its edges, preserving its stride.
    bool draw(Surface target, int x, int y) { return draw(target, x, y, width_, height_); }
    // Fit the model into this rectangle, keeping its aspect ratio and centering it.
    bool draw(Surface target, int x, int y, int width, int height);
    // Render an explicit pose into the model's canvas. An optional tightly packed
    // RGBA8 buffer receives the same frame at display color depth.
    bool draw(Surface target, const Pose& pose, std::uint8_t* rgba = nullptr);
    bool draw(Surface target, const Pose& pose, std::uint8_t* rgba, const PhotoGesture* gesture);

private:
    AvatarModel startupModel_{};
    int startupBackground_ = -1;
    AvatarModel activeModel_{};
    std::uint16_t* drawBuffer_ = nullptr;
    std::size_t drawCapacity_ = 0;
    std::unique_ptr<AvatarRenderer> renderer_;
    void resetPose();
    void cachePhotoBases();
    void paintPhotoBase(Surface target,const float* weights) const;
    struct PhotoTile { int x=0,y=0,w=0,h=0;std::uint16_t* data=nullptr; };
    PhotoTile closedLips_{};
    Matrix speechPlacement_{};
    const PhotoLipProfile* lipProfile_=nullptr;
    void cacheClosedLips();
    PhotoTile photoTiles_[unsigned(Mood::Count)]{};
    void* tileStorage_=nullptr;
    PortraitWarpWorker* warpWorker_=nullptr;
    Pack pack_;
    const std::uint8_t* layers_ = nullptr;
    void* ownedBytes_ = nullptr;
    unsigned layerCount_ = 0;
    bool photo_ = false;
    const std::uint8_t* photoMatte_ = nullptr;
    int photoBackdrop_ = -1;
    EyeMorph upperFace_{};
    unsigned upperFaceLayer_=0;
    void* photoStorage_ = nullptr;
    unsigned photoPrefix_ = 0;
    Rig rig_{};
    int width_ = 0, height_ = 0;
    std::uint16_t background_ = 0;
    Animator animator_;
    Mood mood_ = Mood::Calm;
};
}

