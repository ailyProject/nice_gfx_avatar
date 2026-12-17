#pragma once
#include <NiceGfxAvatar.h>

namespace nice_gfx_avatar {
namespace black_bob_portrait {
#include "portrait_data.h"

inline bool load(NiceGfxAvatar& avatar, int background) {
    return avatar.loadCompressedCharacter(compressedPortrait, sizeof compressedPortrait,
                                          packBytes, background);
}
}
inline constexpr AvatarModel BlackBobPortrait{black_bob_portrait::load};
}
