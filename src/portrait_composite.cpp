#include "warp.h"
#include "sample565.h"
#include <algorithm>
#include <cmath>
#include <cstring>

#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC push_options
#pragma GCC optimize("O3")
#endif

namespace nice_gfx_avatar {
namespace {
constexpr int Grid=33;

// Color is premultiplied over black. Filter color and coverage at the same
// coordinates, then blend over the destination pixel in its original position.
inline void compositeSample(std::uint16_t& dst, Surface source,
                            const std::uint8_t* alpha, int u, int v, int backdrop) {
    const int x=u>>8, y=v>>8, first=y*source.stride+x;
    const int right=first+(x+1<source.width), lower=first+(y+1<source.height ? source.stride : 0);
    const int diagonal=lower+(x+1<source.width);
    const unsigned a=alpha[first], b=alpha[right], c=alpha[lower], d=alpha[diagonal];
    if (!(a|b|c|d)) {
        if (backdrop>=0) dst=std::uint16_t(backdrop);
        return;
    }
    const unsigned fx=u&255, fy=v&255;
    const auto* pixels=source.pixels;
    const auto color=filter565(pixels[first],pixels[right],pixels[lower],pixels[diagonal],fx,fy);
    if ((a&b&c&d)==255) {
        dst=color.rgb565();
        return;
    }
    const unsigned coverage=(((a*(256-fx)+b*fx)*(256-fy)+(c*(256-fx)+d*fx)*fy)+32768)>>16;
    const unsigned scene=backdrop>=0 ? unsigned(backdrop) : dst;
    const unsigned inverse=255-coverage;
    const auto channel=[inverse](unsigned foreground,unsigned background,unsigned maximum) {
        const unsigned under=(background*inverse*65536u+127)/255;
        return std::min(maximum,(foreground+under+32768)>>16);
    };
    dst=std::uint16_t((channel(color.r,scene>>11,31)<<11) |
                      (channel(color.g,(scene>>5)&63,63)<<5) | channel(color.b,scene&31,31));
}
}

template<bool Black>
static void compositeRows(Surface dst, Surface source, const std::uint8_t* alpha,
                           const Displacement* movement, int backdrop, int firstRow, int endRow) {
    constexpr int cells=Grid-1;
    struct Span { int first,end; float sourceX,gridFraction; };
    Span spans[cells];
    const float stepX=dst.width>1 ? float(source.width-1)/(dst.width-1) : 0.f;
    const float gridStepX=dst.width>1 ? float(cells)/(dst.width-1) : 0.f;
    const bool native=source.width==dst.width && source.height==dst.height;
    for (int i=0;i<cells;++i) {
        const auto boundary=[&](int k) {
            return int((std::int64_t(k)*(dst.width-1)+cells-1)/cells);
        };
        const int first=boundary(i);
        const int end=i==cells-1 ? dst.width : boundary(i+1);
        const float x=first*stepX;
        spans[i]={first,end,x,first*gridStepX-i};
    }
    // A one-pixel destination samples the center of the portrait.
    if (dst.width==1) {
        spans[cells-1].end=0;
        spans[cells/2]={0,1,(source.width-1)*.5f,0.f};
    }
    for (int y=firstRow;y<endRow;++y) {
        const float fractionY=dst.height>1 ? float(y)/(dst.height-1) : .5f;
        const float sourceY=fractionY*(source.height-1);
        const float gridY=fractionY*cells;
        const int gy=std::min(int(gridY),cells-1);
        Displacement row[Grid];
        for (int i=0;i<Grid;++i) {
            const auto top=movement[gy*Grid+i], bottom=movement[(gy+1)*Grid+i];
            row[i]={top.x+(bottom.x-top.x)*(gridY-gy),top.y+(bottom.y-top.y)*(gridY-gy)};
        }
        auto* out=dst.pixels+std::size_t(y)*dst.stride;
        for (int i=0;i<cells;++i) {
            const auto span=spans[i];
            if constexpr(Black){
                if(native && row[i].x==0 && row[i].y==0 && row[i+1].x==0 && row[i+1].y==0){
                    std::memcpy(out+span.first,source.pixels+y*source.stride+span.first,
                                (span.end-span.first)*sizeof(*out));
                    continue;
                }
            }
            const float dx=row[i+1].x-row[i].x, dy=row[i+1].y-row[i].y;
            float u=span.sourceX+row[i].x+dx*span.gridFraction;
            float v=sourceY+row[i].y+dy*span.gridFraction;
            const float du=stepX+dx*gridStepX, dv=dy*gridStepX;
            // In the native portrait each span is short. Step in fixed point
            // and round to the same 8-bit bilinear weights at the sample.
            if (native && source.width<=2048 && source.height<=2048 &&
                std::fabs(u)<4096 && std::fabs(v)<4096 && std::fabs(du)<128 && std::fabs(dv)<128) {
                int su=int(std::lround(u*65536)), sv=int(std::lround(v*65536));
                const int iu=int(std::lround(du*65536)), iv=int(std::lround(dv*65536));
                for(int x=span.first;x<span.end;++x,su+=iu,sv+=iv){
                    const int sx=(std::clamp(su,0,(source.width-1)*65536)+128)>>8;
                    const int sy=(std::clamp(sv,0,(source.height-1)*65536)+128)>>8;
                    if constexpr(Black){
                        const int ix=sx>>8,iy=sy>>8,right=ix+(ix+1<source.width);
                        const auto* a=source.pixels+iy*source.stride;
                        const auto* b=iy+1<source.height?a+source.stride:a;
                        out[x]=filter565(a[ix],a[right],b[ix],b[right],sx&255,sy&255).rgb565();
                    }else compositeSample(out[x],source,alpha,sx,sy,backdrop);
                }
                continue;
            }
            for (int x=span.first;x<span.end;++x,u+=du,v+=dv) {
                const int sx=int(std::clamp(u,0.f,float(source.width-1))*256+.5f);
                const int sy=int(std::clamp(v,0.f,float(source.height-1))*256+.5f);
                compositeSample(out[x],source,alpha,sx,sy,backdrop);
            }
        }
    }
}
void compositePortraitRows(Surface dst,Surface source,const uint8_t* alpha,const Displacement* movement,
                           int backdrop,int firstRow,int endRow){
    if(backdrop==0)compositeRows<true>(dst,source,alpha,movement,backdrop,firstRow,endRow);
    else compositeRows<false>(dst,source,alpha,movement,backdrop,firstRow,endRow);
}
}
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC pop_options
#endif
