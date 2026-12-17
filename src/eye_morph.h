#pragma once
#include "avatar.h"
namespace nice_gfx_avatar {
// Optional registered RGB565 eye crops and quarter-pixel displacement maps.
// When present, the motion data and its NGE1 footer follow the NSC1 sprite pack.
struct EyeMorph {
    const std::uint8_t* data=nullptr;
    int x=0,y=0,w=0,h=0,cols=0,rows=0,record=0;
    bool bind(const std::uint8_t* file,std::size_t size,int width,int height);
    void draw(Surface target,const float* weights) const;
};
}
