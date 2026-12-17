#pragma once
#include <cstddef>

namespace nice_gfx_avatar {
// Release with std::free. Prefer external RAM for frame buffers and model data.
void* allocateAvatarStorage(std::size_t size);
}
