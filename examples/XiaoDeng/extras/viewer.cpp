// Offscreen painter for the offline gallery. Thumbnails must not disturb the
// full-size pose, which can be captured in the middle of a transition.
#include "../src/model/XiaoDeng.h"

namespace xd = nice_gfx_avatar::xiao_deng;
using xd::detail::Sample;
static xd::detail::Raster renderer;
static Sample shown{}, source{};
static std::uint16_t frame[640*640];
static std::uint8_t rgba[640*640*4];

extern "C" __attribute__((export_name("capture")))
void capture() { source = shown; }

extern "C" __attribute__((export_name("paint")))
const std::uint8_t* paint(unsigned index, unsigned side, int tick) {
    if (index >= xd::ClipCount*xd::FrameCount || side < 1 || side > 640) return nullptr;
    auto lamp = Sample::at(index);
    if (tick >= 0) {
        if (tick < int(xd::TransitionFrames))
            lamp = Sample::between(source, lamp, float(tick)/xd::TransitionFrames);
        shown = lamp;
    }
    if (!renderer.paint({frame,int(side),int(side),int(side)}, lamp, 0xffff)) return nullptr;
    for (unsigned i = 0; i < side*side; ++i) {
        unsigned px = frame[i];
        rgba[4*i] = ((px >> 11)*255+15)/31;
        rgba[4*i+1] = (((px >> 5) & 63)*255+31)/63;
        rgba[4*i+2] = ((px & 31)*255+15)/31;
        rgba[4*i+3] = 255;
    }
    return rgba;
}
