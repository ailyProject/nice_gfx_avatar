#pragma once
#include <NiceGfxAvatar.h>
#include "portrait.ipp"
#include "blue_asset.h"

namespace nice_gfx_avatar {
namespace blue_portrait {
class Renderer final : public AvatarRenderer, public Character {
    bool usesNativeSizeByDefault() const override { return true; }
    bool render(Surface target, const Pose& pose) override {
        paint(target, pose);
        return true;
    }
};

inline bool load(NiceGfxAvatar& avatar, int backdrop) {
    if (auto* current = static_cast<Renderer*>(avatar.renderer({load}))) {
        current->setBackdrop(backdrop);
        return true;
    }
    Pack assets;
    if (!assets.bind(nice_avatar_blue, sizeof nice_avatar_blue)) return false;
    std::unique_ptr<Renderer> renderer(new(std::nothrow) Renderer);
    if (!renderer || !renderer->bind(assets)) return false;
    renderer->setBackdrop(backdrop);
    return avatar.loadRenderer(std::move(renderer), Size, Size);
}
}
inline constexpr AvatarModel BluePortrait{blue_portrait::load};
}
