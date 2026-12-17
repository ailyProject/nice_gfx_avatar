#include "photo_lips.h"
#include <algorithm>
#include <cmath>

namespace nice_gfx_avatar {
namespace {
constexpr int maxExtent=128;
struct Texture {
    Sprite image;
    unsigned weight;
    uint16_t sampleX[maxExtent], sampleY[maxExtent];
};
float ease(float x){x=std::clamp(x,0.f,1.f);return x*x*(3-2*x);}
void mapAxis(const float (&from)[4],const float (&to)[4],int extent,uint16_t* mapped){
    const float limit=float(extent-1);
    int x=0;float first=0,source=0;
    for(int part=0;part<5;++part){
        const float last=part<4?from[part]:limit;
        const float end=part<4?to[part]:limit;
        const float slope=(end-source)/std::max(.001f,last-first);
        for(;x<=last && x<extent;++x)
            mapped[x]=uint16_t(std::clamp(source+(x-first)*slope,0.f,limit)*256+.5f);
        first=last;source=end;
    }
}
struct Color {unsigned r,g,b,a;};
Color sample(const Sprite& im,unsigned fx,unsigned fy){
    const int x=fx>>8,y=fy>>8;
    const int first=y*im.width+x,next=std::min(y+1,im.height-1)*im.width+x;
    const int dx=int(x+1<im.width);
    const unsigned x1=fx&255,y1=fy&255,x0=256-x1,y0=256-y1;
    const unsigned w[]={x0*y0,x1*y0,x0*y1,x1*y1};
    const int idx[]={first,first+dx,next,next+dx};
    Color c{};
    for(int i=0;i<4;++i){
        const uint8_t* pix=im.rgb565le+idx[i]*2;
        const unsigned k=pix[0]|(unsigned(pix[1])<<8);
        const unsigned wa=w[i]*im.alpha[idx[i]];
        c.r+=(k>>11)*wa;c.g+=((k>>5)&63)*wa;c.b+=(k&31)*wa;c.a+=wa;
    }
    return {(c.r+32768)>>16,(c.g+32768)>>16,(c.b+32768)>>16,(c.a+32768)>>16};
}
}
bool drawRegisteredLips(Surface target,const Matrix& m,const Pack& pack,const Rig& rig,
                        const PhotoLipProfile& p,const Pose& pose){
    const int w=p.width,h=p.height;
    const unsigned shape=unsigned(pose.shape),prior=unsigned(pose.previousShape);
    if(!shape || shape>5 || prior>5 || w<2 || h<2 || w>maxExtent || h>maxExtent ||
       m.a!=w || m.d!=h || m.b!=0 || m.c!=0)return false;
    const int left=int(m.x),top=int(m.y);
    if(left!=m.x || top!=m.y || left<0 || top<0 || left+w>target.width || top+h>target.height)return false;
    const float mix=prior && prior!=shape ? ease(pose.shapeMix) : 1.f;
    const float aperture=std::clamp(pose.open,0.f,1.f);
    const float voiced=ease(aperture/.32f);
    const float coverage=std::clamp(pose.speechMouth,0.f,1.f);
    const float weights[]={1-voiced,voiced*(1-mix),voiced*mix};
    const unsigned ids[]={0,prior,shape};
    const float nominal[]={1,1.05f,.55f,.55f,.72f,.80f};
    LipLandmarks dest=p.shapes[0];
    // All exposures share the same moving lip boundaries before their colors mix.
    for(unsigned id=1;id<6;++id){
        const float scale=pose.articulation[id];if(scale<=.001f)continue;
        const float fraction=std::min(aperture/nominal[id],1.f);
        const auto& lip=p.shapes[id];
        const float center=(lip.x[0]+lip.x[3])*.5f;
        const float horizontal=scale*ease(std::min(1.f,1.35f*fraction));
        for(int j=0;j<4;++j){
            const float x=lip.x[j]+(lip.x[j]-center)*(p.widthScale[id]-1.f);
            dest.x[j]+=horizontal*(x-p.shapes[0].x[j]);
            dest.y[j]+=scale*fraction*(lip.y[j]-p.shapes[0].y[j]);
        }
    }
    Texture textures[3];int count=0;
    for(int k=0;k<3;++k){
        unsigned weight=unsigned(weights[k]*coverage*256+.5f);
        if(!weight)continue;
        const auto id=ids[k];auto im=pack.sprite(rig.mouths[id]);
        if(im.width!=w || im.height!=(id?4*h:h) || !im.alpha)return false;
        if(id){im.rgb565le+=3*w*h*2;im.alpha+=3*w*h;im.height=h;}
        auto& t=textures[count++];t.image=im;t.weight=weight;
        mapAxis(dest.x,p.shapes[id].x,w,t.sampleX);
        mapAxis(dest.y,p.shapes[id].y,h,t.sampleY);
    }
    for(int y=0;y<h;++y){
        uint16_t* row=target.pixels+(top+y)*target.stride+left;
        for(int x=0;x<w;++x){
            Color sum{};
            for(int i=0;i<count;++i){
                const auto& t=textures[i];
                Color c=sample(t.image,t.sampleX[x],t.sampleY[y]);
                sum.r+=t.weight*c.r;sum.g+=t.weight*c.g;sum.b+=t.weight*c.b;sum.a+=t.weight*c.a;
            }
            if(!sum.a)continue;
            constexpr unsigned full=255*256;
            const unsigned back=full-std::min(sum.a,full),bg=row[x];
            const unsigned r=std::min(31u,(sum.r+(bg>>11)*back+full/2)/full);
            const unsigned g=std::min(63u,(sum.g+((bg>>5)&63)*back+full/2)/full);
            const unsigned b=std::min(31u,(sum.b+(bg&31)*back+full/2)/full);
            row[x]=uint16_t(r<<11|g<<5|b);
        }
    }
    return true;
}
}
