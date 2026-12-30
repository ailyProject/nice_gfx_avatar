#pragma once
#include <NiceGfxAvatar.h>
#include "paths.h"
#include <algorithm>
#include <cmath>

namespace nice_gfx_avatar::xiao_deng::detail {

// The main lamp is rigid. Keep its collar and rotation separate from the
// authored artwork so a change of expression never needs two frame buffers.
struct Sample {
    unsigned index;
    float x, y, c, s;
    float open = 1.f;
    float mouthWidth = 0, mouthHeight = 0;

    static Sample at(unsigned index, const Pose* speech = nullptr) {
        const auto* p = art::Paths + art::Offsets[index];
        Sample lamp{index, (p[0] & 0x7fff)/64.f, p[1]/64.f,
                    std::int16_t(p[2])/16384.f, std::int16_t(p[3])/16384.f};
        if (speech) {
            const float open = std::clamp(speech->open, 0.f, 1.f);
            const float round = std::clamp(speech->round, 0.f, 1.f);
            lamp.mouthWidth = 14.f + open*(4.f - 7.f*round);
            lamp.mouthHeight = 4.f + open*12.f;
        }
        return lamp;
    }

    static Sample between(const Sample& from, const Sample& to, float t) {
        if (t <= 0) return from;
        if (t >= 1) return to;
        const float u = t*t*(3.f - 2.f*t);
        const auto mix = [u](float a, float b) { return a + (b - a)*u; };
        // All artwork stays within a quarter turn. Normalizing the direction
        // keeps the shell at full size even for the most tilted poses.
        const float c = mix(from.c, to.c), s = mix(from.s, to.s);
        const float inv = 1.f / std::sqrt(c*c + s*s);
        const float blink = std::abs(t*2.f - 1.f);
        const auto& side = t < .5f ? from : to;
        return {side.index, mix(from.x, to.x), mix(from.y, to.y), c*inv, s*inv,
                side.open * blink*blink*(3.f - 2.f*blink), side.mouthWidth, side.mouthHeight};
    }
};

// Each contour is a solid ink. Accumulate signed coverage at its edges, then
// integrate across a row. Eight vertical samples and 32 horizontal levels give
// 256 coverage steps without a supersampled frame buffer.
class Raster {
    struct Edge {
        int first, end, sign;
        float x, dx;
    };
    Edge edges_[art::MaxVertices];
    std::unique_ptr<std::int16_t[]> coverage_;
    int capacity_ = 0;
    Surface dst_{};

    static std::uint16_t blend(unsigned src, unsigned dst, unsigned a) {
        const unsigned b = 256 - a;
        const unsigned r = ((src >> 11)*a + (dst >> 11)*b + 128) >> 8;
        const unsigned g = (((src >> 5) & 63)*a + ((dst >> 5) & 63)*b + 128) >> 8;
        const unsigned blue = ((src & 31)*a + (dst & 31)*b + 128) >> 8;
        return std::uint16_t((r << 11) | (g << 5) | blue);
    }

    void fill(unsigned ink, int n, int left, int right, int top, int bottom, int opacity) {
        auto* delta = coverage_.get();
        for (int y = top; y < bottom; ++y) {
            std::fill(delta + left, delta + right + 2, 0);
            for (int i = 0; i < n; ++i) {
                auto& e = edges_[i];
                const int start = std::max(y*8, e.first);
                const int end = std::min(y*8+8, e.end);
                for (int k = start; k < end; ++k, e.x += e.dx) {
                    const int x = std::clamp(int(e.x + .5f), left*32, right*32);
                    const int f = x & 31;
                    delta[x >> 5] += e.sign * (32-f);
                    delta[(x >> 5) + 1] += e.sign * f;
                }
            }
            auto* row = dst_.pixels + std::size_t(y)*dst_.stride;
            int sum = 0;
            for (int x = left; x < right; ++x) {
                sum += delta[x];
                const int a = (std::abs(sum)*opacity + 128) >> 8;
                if (a >= 256) row[x] = std::uint16_t(ink);
                else if (a) row[x] = blend(ink, row[x], a);
            }
        }
    }

    void draw(const std::uint16_t* path, float tx, float ty, float c, float s,
              int opacity = 256, const Sample* face = nullptr) {
        if (!opacity) return;
        const int size = dst_.width;
        const float unit = size / (320.f * 8.f);
        tx *= unit * 8;
        ty *= unit * 8;
        c *= unit;
        s *= unit;
        while (*path) {
            const unsigned header = *path++;
            const int count = header & 4095;
            unsigned color = header >> 12;
            float ox = tx, oy = ty, xx = c, xy = -s, yx = s, yy = c;
            // Ink 15 is the white mouth in the talking clip. Its registration
            // follows the lamp. Silent playback keeps the original outline.
            if (color == 15) {
                color = 0;
                if (face && face->mouthWidth > 0) {
                    const float kx = 8*face->mouthWidth/path[1], ky = 8*face->mouthHeight/path[3];
                    xx *= kx;
                    yx *= kx;
                    xy *= ky;
                    yy *= ky;
                    ox += (c-xx)*path[0] + (-s-xy)*path[2];
                    oy += (s-yx)*path[0] + (c-yy)*path[2];
                }
                path += 4;
            }
            const bool eye = color == 11 || color == 12;
            if (eye) color -= 11;
            const bool closing = eye && face && face->open < 1;
            const auto ink = art::Palette[color];
            int x = 0, y = 0, n = 0;
            int left = size, right = 0, top = size, bottom = 0;
            Point first{}, prev{};
            for (int i = 0; i <= count; ++i) {
                Point pt = first;
                if (i != count) {
                    // First vertex and long jumps are absolute signed pairs.
                    // Other vertices are two signed 8-bit deltas in one word.
                    const int delta = i ? *path++ : 0;
                    if (delta) {
                        x += std::int8_t(delta & 255);
                        y += std::int8_t(delta >> 8);
                    } else {
                        x = std::int16_t(*path++);
                        y = std::int16_t(*path++);
                    }
                    pt = {ox + xx*x + xy*y, oy + yx*x + yy*y};
                    if (closing) {
                        // Compress the eyes towards the resting eyelid line.
                        const auto& lamp = *face;
                        const float k = unit*8;
                        const float dy = (pt.y-k*lamp.y)*lamp.c - (pt.x-k*lamp.x)*lamp.s;
                        const float shift = (dy + k*82.f) * (1.f-lamp.open);
                        pt.x += lamp.s * shift;
                        pt.y -= lamp.c * shift;
                    }
                    left = std::min(left, int(pt.x));
                    right = std::max(right, int(pt.x) + 1);
                    if (!i) { first = prev = pt; continue; }
                }
                const bool down = pt.y > prev.y;
                const Point a = down ? prev : pt, b = down ? pt : prev;
                prev = pt;
                const int begin = std::max(0, int(std::ceil(a.y*8 - .5f)));
                const int end = std::min(size*8, int(std::ceil(b.y*8 - .5f)));
                if (begin >= end) continue;
                const float dx = 4.f * (b.x - a.x) / (b.y - a.y);
                edges_[n++] = {begin, end, down ? -1 : 1, a.x*32 + (begin+.5f-a.y*8)*dx, dx};
                top = std::min(top, begin/8);
                bottom = std::max(bottom, (end+7)/8);
            }
            // Keep the irises bright until the last part of the blink.
            const int alpha = closing ? std::min(256, opacity*2) : opacity;
            fill(ink, n, std::max(0,left), std::min(size,right), top, bottom, alpha);
        }
    }

    // Move absolute artwork from its recorded coordinates onto the new pose.
    void align(const Sample& lamp, unsigned index, int opacity, bool closeEyes) {
        const auto src = Sample::at(index);
        const float c = lamp.c*src.c + lamp.s*src.s, s = lamp.s*src.c - lamp.c*src.s;
        draw(art::Paths + art::Offsets[index] + 4,
             lamp.x - c*src.x + s*src.y, lamp.y - s*src.x - c*src.y, c, s,
             opacity, closeEyes ? &lamp : nullptr);
    }

public:
    bool paint(Surface target, const Sample& lamp, int background) {
        const int size = std::min(target.width, target.height);
        if (size > capacity_) {
            auto* next = new(std::nothrow) std::int16_t[size + 2];
            if (!next) return false;
            coverage_.reset(next);
            capacity_ = size;
        }
        dst_ = {target.pixels + std::size_t((target.height-size)/2)*target.stride +
                (target.width-size)/2, size, size, target.stride};
        if (background >= 0) {
            for (int y = 0; y < size; ++y)
                std::fill_n(dst_.pixels + std::size_t(y)*dst_.stride, size, std::uint16_t(background));
        }
        const auto* p = art::Paths + art::Offsets[lamp.index];
        if (!(p[0] & 0x8000) || lamp.open < 1)
            draw(art::Body, lamp.x, lamp.y, lamp.c, lamp.s);
        if (lamp.open >= 1) {
            draw(p + 4, 0, 0, 1, 0, 256, &lamp);
        } else {
            const int opacity = int(lamp.open*256 + .5f);
            align(lamp, lamp.index, opacity, true);
            // The closed eyelids in 目移 are shared by both sides of a blink.
            align(lamp, 16*80 + 40, std::max(0, 256-opacity*2), false);
        }
        return true;
    }
};

} // namespace nice_gfx_avatar::xiao_deng::detail
