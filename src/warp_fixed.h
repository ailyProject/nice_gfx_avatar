#pragma once
// The portrait uses a 33-node inverse UV grid. Store two neighbouring rows
// in 8.8 pixel units; reuse them for every scanline crossing that grid cell.
namespace nice_gfx_avatar {
namespace {
struct FixedOffset {int x,y;};
inline std::uint16_t sample565(const std::uint16_t* a,const std::uint16_t* b,int ix,int jx,unsigned fx,unsigned fy){
    return filter565(a[ix],a[jx],b[ix],b[jx],fx,fy).rgb565();
}
inline bool quantize(const Displacement* in,FixedOffset* out){
    for(int i=0;i<33;++i){
        if(!(std::fabs(in[i].x)<=128 && std::fabs(in[i].y)<=128))return false;
        out[i]={int(std::lround(in[i].x*256)),int(std::lround(in[i].y*256))};
    }
    return true;
}
#if defined(__GNUC__) && !defined(__clang__)
__attribute__((optimize("O3")))
#endif
bool warpPortraitGrid(Surface dst,const std::uint16_t* source,int stride,const Displacement* nodes,
                      int beginRow=0,int endRow=-1){
    const int w=dst.width,h=dst.height;
    if(w<64||h<64||w>1024||h>1024)return false;
    struct Span {int first,end,weight;};
    Span spans[32];
    const int step=(32*4096+(w-1)/2)/(w-1);
    for(int i=0;i<32;++i){
        int first=(i*(w-1)+31)/32;
        int end=i==31?w:((i+1)*(w-1)+31)/32;
        spans[i]={first,end,((first*32-i*(w-1))*4096)/(w-1)};
    }
    FixedOffset cache[2][33],line[33];
    int last=-1;
    if(endRow<0)endRow=h;
    for(int y=beginRow;y<endRow;++y){
        const int gridY=y*32;
        const int gy=std::min(31,gridY/(h-1));
        if(gy!=last){
            if(last<0 && !quantize(nodes+gy*33,cache[gy&1]))return false;
            if(!quantize(nodes+(gy+1)*33,cache[(gy+1)&1]))return false;
            last=gy;
        }
        int f=(gridY-gy*(h-1))*4096/(h-1);
        for(int i=0;i<33;++i){
            auto a=cache[gy&1][i],b=cache[(gy+1)&1][i];
            line[i]={a.x+((b.x-a.x)*f>>12),a.y+((b.y-a.y)*f>>12)};
        }
        auto* row=dst.pixels+size_t(y)*dst.stride;
        for(int i=0;i<32;++i){
            const auto a=line[i],b=line[i+1];auto span=spans[i];
            if(!(a.x|b.x|a.y|b.y)){
                std::memcpy(row+span.first,source+size_t(y)*stride+span.first,(span.end-span.first)*2);
                continue;
            }
            const int dx=b.x-a.x,dy=b.y-a.y;
            // Keep 12 fractional bits while stepping and round to Q8 at the sample.
            int u=((span.first*256+a.x)*16)+((dx*span.weight)>>8);
            int v=((y*256+a.y)*16)+((dy*span.weight)>>8);
            const int du=4096+((dx*step)>>8),dv=(dy*step)>>8;
            const int lastU=u+(span.end-span.first-1)*du,lastV=v+(span.end-span.first-1)*dv;
            const bool interior=std::min(u,lastU)>=0 && std::max(u,lastU)<(w-1)*4096 &&
                                std::min(v,lastV)>=0 && std::max(v,lastV)<(h-1)*4096;
            if(interior){
                for(int x=span.first;x<span.end;++x,u+=du,v+=dv){
                    auto* s=source+size_t(v>>12)*stride;
                    int ix=u>>12;
                    row[x]=sample565(s,s+stride,ix,ix+1,((u&4095)+8)>>4,((v&4095)+8)>>4);
                }
            }else{
                for(int x=span.first;x<span.end;++x,u+=du,v+=dv){
                    int sx=std::clamp(u,0,(w-1)*4096),sy=std::clamp(v,0,(h-1)*4096);
                    int ix=sx>>12,iy=sy>>12;
                    auto* s=source+size_t(iy)*stride;
                    row[x]=sample565(s,iy+1<h?s+stride:s,ix,std::min(ix+1,w-1),((sx&4095)+8)>>4,((sy&4095)+8)>>4);
                }
            }
        }
    }
    return true;
}
}
}
