#include "eye_morph.h"
#include "sample565.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC optimize("O3")
#endif
namespace nice_gfx_avatar {
namespace {
unsigned word(const std::uint8_t* p){return p[0]|unsigned(p[1])<<8;}
struct Offset{int x,y;};
struct Source{const std::uint8_t* pixels;const std::int8_t* flow;int weight;};
constexpr int maxSources=4, one=256;
Offset sampleFlow(const std::int8_t* v,int cols,int rows,int x,int y){
    // Coordinates are in 1/16 pixel units; each grid cell spans four pixels.
    x=std::clamp(x,0,(cols-1)*64);y=std::clamp(y,0,(rows-1)*64);
    int i=std::min(x>>6,cols-2),j=std::min(y>>6,rows-2),u=x-i*64,f=y-j*64;
    const auto* p=v+2*(i+j*cols);
    const auto* q=p+2*cols;
    auto channel=[&](int k){return ((p[k]*(64-u)+p[k+2]*u)*(64-f)+(q[k]*(64-u)+q[k+2]*u)*f)/1024;};
    return {channel(0),channel(1)};
}
void offsets(const Source* sources,int n,int cols,int rows,int x,int y,Offset* dest){
    const int px=x*16,py=y*16;int sx=px,sy=py;
    // Invert the interpolated landmark map before sampling each endpoint.
    for(int pass=0;pass<3;pass++){
        int dx=0,dy=0;
        for(int k=0;k<n;k++){
            dest[k]=sampleFlow(sources[k].flow,cols,rows,sx,sy);
            dx+=sources[k].weight*dest[k].x;dy+=sources[k].weight*dest[k].y;
        }
        dx/=one;dy/=one;
        if(pass==2){for(int k=0;k<n;k++){dest[k].x-=dx;dest[k].y-=dy;}break;}
        sx=px-dx;sy=py-dy;
    }
}
unsigned mix(unsigned a,unsigned b,int f){
    return ((((a&0xf81f)*(16-f)+(b&0xf81f)*f+0x4008)>>4)&0xf81f) |
           ((((a&0x07e0)*(16-f)+(b&0x07e0)*f+0x0100)>>4)&0x07e0);
}
Filtered565 pixel(const std::uint8_t* src,int w,int h,int x,int y){
    x=std::clamp(x,0,(w-1)*256);y=std::clamp(y,0,(h-1)*256);
    int i=x>>8,j=y>>8;
    const auto* p=src+2*(j*w+i);
    const auto* q=p+(j+1<h?2*w:0);
    const int right=i+1<w?2:0;
    return filter565(word(p),word(p+right),word(q),word(q+right),x&255,y&255);
}
}
bool EyeMorph::bind(const std::uint8_t* file,std::size_t size,int width,int height){
    *this={};
    if(!size)return true;
    if(size<16 || std::memcmp(file+size-16,"NGE1",4))return false;
    const auto* footer=file+size-16;
    x=word(footer+4);y=word(footer+6);w=word(footer+8);h=word(footer+10);
    if(w<5||w>161||h<5||h>129||x+w>width||y+h>height||(w-1)%4||(h-1)%4||
       footer[12]!=4||footer[13]!=unsigned(Mood::Count)||word(footer+14))return false;
    cols=(w-1)/4+1;rows=(h-1)/4+1;record=2*(w*h+cols*rows);
    const auto bytes=std::size_t(record)*unsigned(Mood::Count);
    if(bytes!=size-16)return false;
    data=file;return true;
}
void EyeMorph::draw(Surface target,const float* weights) const{
    if(!data)return;
    int ids[maxSources]{},n=0;
    for(unsigned i=0;i<unsigned(Mood::Count);i++){
        if(weights[i]<1.f/255)continue;
        int j=0;while(j<n && weights[ids[j]]>=weights[i])++j;
        if(j>=maxSources)continue;
        n=std::min(n+1,maxSources);
        for(int k=n-1;k>j;--k)ids[k]=ids[k-1];
        ids[j]=i;
    }
    if(n<2)return;
    Source sources[maxSources];float sum=0;
    for(int k=0;k<n;k++)sum+=weights[ids[k]];
    int used=0;
    for(int k=0;k<n;k++){
        const auto* p=data+ids[k]*record;
        int a=k==n-1?one-used:int(weights[ids[k]]/sum*one);
        sources[k]={p,reinterpret_cast<const std::int8_t*>(p+2*w*h),a};used+=a;
    }
    using Node=Offset[maxSources];
    Node rowA[41],rowB[41];
    Node* top=rowA;Node* bottom=rowB;
    for(int i=0;i<cols;i++)offsets(sources,n,cols,rows,i*4,0,top[i]);
    for(int j=0;j<rows-1;j++){
        for(int i=0;i<cols;i++)offsets(sources,n,cols,rows,i*4,(j+1)*4,bottom[i]);
        for(int v=0;v<4;v++){
            int yy=j*4+v;
            auto* line=target.pixels+(y+yy)*target.stride+x;
            for(int i=0;i<cols-1;i++){
                Offset left[maxSources],right[maxSources];
                for(int k=0;k<n;k++){
                    auto edge=[&](int col){return Offset{top[col][k].x*(4-v)+bottom[col][k].x*v,top[col][k].y*(4-v)+bottom[col][k].y*v};};
                    left[k]=edge(i);right[k]=edge(i+1);
                }
                for(int u=0;u<4;u++){
                    int xx=i*4+u;unsigned r=0,g=0,b=0;
                    for(int k=0;k<n;k++){
                        // Interpolating Q4 nodes over a 4x4 cell supplies Q8 coordinates.
                        int dx=left[k].x*(4-u)+right[k].x*u;
                        int dy=left[k].y*(4-u)+right[k].y*u;
                        const auto color=pixel(sources[k].pixels,w,h,xx*256+dx,yy*256+dy);
                        r+=color.r*sources[k].weight;g+=color.g*sources[k].weight;b+=color.b*sources[k].weight;
                    }
                    constexpr unsigned half=1u<<23;
                    unsigned color=(((r+half)>>24)<<11)|(((g+half)>>24)<<5)|((b+half)>>24);
                    int edge=std::min({xx,yy,w-1-xx,h-1-yy,4});
                    line[xx]=edge==4?color:mix(line[xx],color,edge*4);
                }
            }
        }
        std::swap(top,bottom);
    }
}
}
