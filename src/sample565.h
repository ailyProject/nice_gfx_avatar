#pragma once
#include <cstdint>

namespace nice_gfx_avatar {
// Each channel retains 16 fractional bits across both axes of a bilinear sample.
struct Filtered565 {
    unsigned r,g,b;
    std::uint16_t rgb565() const {
        return std::uint16_t((((r+32768)>>16)<<11) | (((g+32768)>>16)<<5) | ((b+32768)>>16));
    }
    void rgba8(std::uint8_t* p) const {
        p[0]=(r*255u+31u*32768u)/(31u*65536u);
        p[1]=(g*255u+63u*32768u)/(63u*65536u);
        p[2]=(b*255u+31u*32768u)/(31u*65536u);
        p[3]=255;
    }
};
inline Filtered565 filter565(unsigned a,unsigned b,unsigned c,unsigned d,unsigned fx,unsigned fy){
    const unsigned ab=(256-fx)*(256-fy),bb=fx*(256-fy),cb=(256-fx)*fy,db=fx*fy;
    return {(a>>11)*ab+(b>>11)*bb+(c>>11)*cb+(d>>11)*db,
            ((a>>5)&63)*ab+((b>>5)&63)*bb+((c>>5)&63)*cb+((d>>5)&63)*db,
            (a&31)*ab+(b&31)*bb+(c&31)*cb+(d&31)*db};
}
}
