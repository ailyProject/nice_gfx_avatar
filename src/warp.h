#pragma once
#include "avatar.h"
namespace nice_gfx_avatar {
// Regular inverse UV grid. Nodes hold source offsets in pixels at equally spaced
// destination points from (0,0) through (width-1,height-1), inclusive.
struct Displacement { float x=0, y=0; };
// Warp premultiplied RGB565 and its matching 8-bit coverage with the same 33x33 grid.
// Coverage uses the source stride. A negative backdrop blends onto existing target pixels.
struct PortraitWarpWorker;
void compositePortrait(Surface target, Surface source, const std::uint8_t* coverage,
                       const Displacement* movement, int backdrop, PortraitWarpWorker* worker=nullptr);
void compositePortraitRows(Surface target, Surface source, const std::uint8_t* coverage,
                           const Displacement* movement, int backdrop, int firstRow, int endRow);
PortraitWarpWorker* createPortraitWarpWorker();
void destroyPortraitWarpWorker(PortraitWarpWorker*);
bool warpSplit(PortraitWarpWorker*,Surface,const std::uint16_t*,int,const Displacement*);
void warpRgb565(Surface target, const std::uint16_t* source, int sourceStride,
                const Displacement* nodes,int columns,int rows);
void warpRgb565(Surface target, const std::uint16_t* source, int sourceStride,
                const Displacement* nodes,int columns,int rows,std::uint8_t* rgba);
}

