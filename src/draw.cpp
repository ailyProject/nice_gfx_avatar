#include "NiceGfxAvatar.h"
#include "storage.h"
#include <algorithm>
#include <cstdlib>
#include <limits>

namespace nice_gfx_avatar {
namespace {
// Advance a nearest-neighbour source coordinate without division in the pixel loop.
struct SampleColumn {
    int index, step;
    unsigned remainder, fraction, denominator;

    SampleColumn(int first, int sourceWidth, int outputWidth)
        : step(sourceWidth / outputWidth), fraction(sourceWidth % outputWidth), denominator(outputWidth) {
        const auto start = std::int64_t(first) * sourceWidth;
        index = int(start / outputWidth);
        remainder = unsigned(start % outputWidth);
    }
    void next() {
        index += step;
        remainder += fraction;
        if (remainder >= denominator) { ++index; remainder -= denominator; }
    }
};
}

bool NiceGfxAvatar::draw(Surface target) {
    if ((target.width == width_ && target.height == height_) ||
        (renderer_ && !renderer_->usesNativeSizeByDefault()))
        return draw(target, animator_.pose());
    return draw(target, 0, 0);
}

bool NiceGfxAvatar::draw(Surface target, int x, int y, int width, int height) {
    if (!width_ || !height_ || !target.pixels || target.width <= 0 || target.height <= 0 ||
        target.stride < target.width || width <= 0 || height <= 0) return false;
    constexpr auto maxPixels = std::numeric_limits<std::size_t>::max() / sizeof(std::uint16_t);
    if (std::uint64_t(target.height - 1) * target.stride + target.width > maxPixels) return false;

    int fittedW = width, fittedH = height;
    if (std::int64_t(width) * height_ <= std::int64_t(height) * width_)
        fittedH = std::max(1, int(std::int64_t(width) * height_ / width_));
    else
        fittedW = std::max(1, int(std::int64_t(height) * width_ / height_));
    const auto left = std::int64_t(x) + (width - fittedW) / 2;
    const auto top = std::int64_t(y) + (height - fittedH) / 2;
    const auto x0 = std::max<std::int64_t>(0, left), y0 = std::max<std::int64_t>(0, top);
    const auto x1 = std::min<std::int64_t>(target.width, left + fittedW);
    const auto y1 = std::min<std::int64_t>(target.height, top + fittedH);
    if (x0 >= x1 || y0 >= y1) return true;

    Surface visible{target.pixels + std::size_t(y0) * target.stride + std::size_t(x0),
                    int(x1 - x0), int(y1 - y0), target.stride};
    const bool nativeFrame = renderer_ ? renderer_->requiresNativeFrame() : !photoMatte_;
    const int renderW = nativeFrame ? width_ : fittedW;
    const int renderH = nativeFrame ? height_ : fittedH;
    const bool scaled = renderW != fittedW || renderH != fittedH;
    if (!scaled && visible.width == fittedW && visible.height == fittedH)
        return draw(visible, animator_.pose());

    const auto pixels = std::uint64_t(renderW) * renderH;
    if (pixels > maxPixels) return false;
    if (pixels > drawCapacity_) {
        auto* next = static_cast<std::uint16_t*>(allocateAvatarStorage(std::size_t(pixels) * sizeof(*drawBuffer_)));
        if (!next) return false;
        std::free(drawBuffer_);
        drawBuffer_ = next;
        drawCapacity_ = std::size_t(pixels);
    }
    const int clipX = int(x0 - left), clipY = int(y0 - top);
    if (!nativeFrame) {
        // A flexible renderer can blend with the scene. Supply the actual background
        // at its unclipped coordinates, then copy only the visible rows back.
        std::fill_n(drawBuffer_, std::size_t(pixels), std::uint16_t{});
        for (int row = 0; row < visible.height; ++row)
            std::copy_n(visible.pixels + std::size_t(row) * visible.stride, visible.width,
                        drawBuffer_ + std::size_t(clipY + row) * renderW + clipX);
    }
    if (!draw({drawBuffer_, renderW, renderH, renderW}, animator_.pose())) return false;

    const SampleColumn first(clipX, renderW, fittedW);
    for (int row = 0; row < visible.height; ++row) {
        const auto srcY = std::size_t(std::int64_t(clipY + row) * renderH / fittedH);
        const auto* src = drawBuffer_ + srcY * renderW;
        auto* dst = visible.pixels + std::size_t(row) * visible.stride;
        if (renderW == fittedW) {
            std::copy_n(src + clipX, visible.width, dst);
        } else {
            auto sample = first;
            for (int col = 0; col < visible.width; ++col) {
                dst[col] = src[sample.index];
                sample.next();
            }
        }
    }
    return true;
}
}
