#pragma once
#include "avatar.h"
namespace nice_gfx_avatar {
// X landmarks are the corners and the opening edges. Y landmarks are upper lip,
// opening top and bottom, and lower lip, measured on the authored mouth tile.
struct LipLandmarks {float x[4], y[4];};
struct PhotoLipProfile {
    int width,height;
    LipLandmarks shapes[6];
    // Full-articulation width relative to the registered photo, in Viseme order.
    float widthScale[6]={1,1,1,1,1,1};
};
bool drawRegisteredLips(Surface,const Matrix&,const Pack&,const Rig&,const PhotoLipProfile&,const Pose&);
}
