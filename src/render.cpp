#include "avatar.h"
#include <algorithm>
#include <cmath>
#if defined(__GNUC__) && !defined(__clang__) && defined(ARDUINO_ARCH_ESP32)
#pragma GCC push_options
#pragma GCC optimize("O3")
#endif
namespace nice_gfx_avatar {
namespace {
unsigned u16(const std::uint8_t* b){return b[0]|(unsigned(b[1])<<8);}
std::uint32_t u32(const std::uint8_t* b){return u16(b)|(std::uint32_t(u16(b+2))<<16);}
std::uint16_t blend(unsigned top,unsigned bottom,unsigned a){
    if(a==255)return top;
    if(!a)return bottom;
    unsigned inv=255-a;
    unsigned r=((top>>11)*a+(bottom>>11)*inv+127)/255;
    unsigned g=(((top>>5)&63)*a+((bottom>>5)&63)*inv+127)/255;
    unsigned b=((top&31)*a+(bottom&31)*inv+127)/255;
    return (r<<11)|(g<<5)|b;
}
}
bool Pack::bind(const void* raw,std::size_t size,std::size_t* consumed){
    data_=nullptr;count_=0;
    const auto* data=static_cast<const std::uint8_t*>(raw);
    if(!data||size<8||data[0]!='N'||data[1]!='S'||data[2]!='P'||data[3]!='1')return false;
    unsigned count=u32(data+4);
    if(!count||count>1024||size<8+count*8)return false;
    std::size_t end=8+count*8;
    for(unsigned i=0;i<count;++i){
        const auto* h=data+8+8*i;
        unsigned w=u16(h),height=u16(h+2),off=u32(h+4);
        if(!w||!height||off<8+count*8||off>size||std::uint64_t(w)*height*3>size-off)return false;
        end=std::max(end,off+std::size_t(w)*height*3);
    }
    if(consumed)*consumed=end;
    data_=data;count_=count;return true;
}
Sprite Pack::sprite(unsigned i) const{
    if(i>=count_)return {};
    const auto* h=data_+8+8*i;
    const int w=u16(h),height=u16(h+2);
    const auto* pixels=data_+u32(h+4);
    return {w,height,pixels,pixels+std::size_t(w)*height*2};
}
void drawSprite(Surface dst,Sprite s,const Matrix& m){
    drawSpriteOpacity(dst,s,m,1);
}
void drawSpriteOpacity(Surface dst,Sprite s,const Matrix& m,float opacity){
    if(!dst.pixels || dst.width<=0 || dst.height<=0 || dst.stride<dst.width ||
       !s.rgb565le || s.width<=0 || s.height<=0)return;
    if(!(opacity>0))return;
    unsigned strength=unsigned(std::min(1.f,opacity)*255+.5f);
    // Registered photographic patches map one texel to one screen pixel.
    if (m.b == 0 && m.c == 0 && m.a == s.width && m.d == s.height &&
        m.x>=0 && m.y>=0 && m.x<=dst.width-s.width && m.y<=dst.height-s.height &&
        m.x==int(m.x) && m.y==int(m.y)) {
        for (int y=0; y<s.height; ++y) {
            auto* row = dst.pixels + std::size_t(y+int(m.y))*dst.stride+int(m.x);
            const auto offset = std::size_t(y)*s.width;
            for (int x=0; x<s.width; ++x) {
                const auto i=offset+x;
                unsigned alpha=s.alpha ? s.alpha[i] : 255;
                if(strength!=255)alpha=(alpha*strength+127)/255;
                if(alpha){
                    const auto pixel=u16(s.rgb565le+2*i);
                    row[x]=alpha==255?pixel:blend(pixel,row[x],alpha);
                }
            }
        }
        return;
    }
    const float det=m.a*m.d-m.b*m.c;
    if(!std::isfinite(det)||std::fabs(det)<1e-8f)return;
    const float xmin=m.x+std::min(0.f,m.a)+std::min(0.f,m.c);
    const float ymin=m.y+std::min(0.f,m.b)+std::min(0.f,m.d);
    const float xmax=m.x+std::max(0.f,m.a)+std::max(0.f,m.c);
    const float ymax=m.y+std::max(0.f,m.b)+std::max(0.f,m.d);
    if(!std::isfinite(xmin)||!std::isfinite(ymin)||!std::isfinite(xmax)||!std::isfinite(ymax))return;
    int x0=int(std::floor(std::clamp(xmin,0.f,float(dst.width))));
    int y0=int(std::floor(std::clamp(ymin,0.f,float(dst.height))));
    int x1=int(std::ceil(std::clamp(xmax,0.f,float(dst.width))));
    int y1=int(std::ceil(std::clamp(ymax,0.f,float(dst.height))));
    const float du=m.d/det*s.width, dv=-m.b/det*s.height;
    for(int y=y0;y<y1;++y){
        float tx=x0+.5f-m.x,ty=y+.5f-m.y;
        float u=(m.d*tx-m.c*ty)/det*s.width;
        float v=(-m.b*tx+m.a*ty)/det*s.height;
        auto* line=dst.pixels+std::size_t(y)*dst.stride;
        for(int x=x0;x<x1;++x,u+=du,v+=dv){
            if(u<0 || v<0 || u>=s.width || v>=s.height)continue;
            std::size_t idx=std::size_t(int(v))*s.width+int(u);
            unsigned alpha=s.alpha?s.alpha[idx]:255;
            if(strength!=255)alpha=(alpha*strength+127)/255;
            if(!alpha)continue;
            unsigned pixel=u16(s.rgb565le+idx*2);
            line[x]=alpha==255?pixel:blend(pixel,line[x],alpha);
        }
    }
}
void drawPinned(Surface dst,Sprite art,Sprite plate,int x0,int y0,float root,float tip,float offset,int backdrop,
                std::uint8_t* coverage){
    if(!dst.pixels||!art.rgb565le||!art.alpha||!plate.rgb565le||dst.stride<dst.width||
       art.width!=plate.width||art.height!=plate.height||root==tip||!std::isfinite(offset))return;
    int w=art.width,h=art.height;
    offset=std::clamp(offset,-float(h),float(h));
    for(int x=std::max(0,-x0);x<std::min(w,dst.width-x0);x++){
        float weight=std::clamp((x-root)/(tip-root),0.f,1.f);
        float shift=offset*weight*weight;
        if(std::fabs(shift)<.035f)continue;
        int lo=std::max(-y0,int(std::floor(std::min(0.f,shift))));
        int hi=std::min(dst.height-y0,h+int(std::ceil(std::max(0.f,shift))));
        int base=int(std::ceil(shift));
        unsigned f=unsigned((base-shift)*255);
        for(int y=lo;y<hi;y++){
            const bool inside=y>=0&&y<h;
            int j=y-base;
            unsigned aa=(j>=0&&j<h)?art.alpha[j*w+x]:0;
            unsigned ab=(j+1>=0&&j+1<h)?art.alpha[(j+1)*w+x]:0;
            unsigned old=inside?art.alpha[y*w+x]:0;
            if(!(old||aa||ab))continue;
            auto& dest=dst.pixels[(y0+y)*dst.stride+x0+x];
            unsigned back=dest;
            if(old){
                unsigned idx=y*w+x, fill=u16(plate.rgb565le+2*idx);
                if(backdrop>=0 && plate.alpha)fill=blend(fill,unsigned(backdrop),plate.alpha[idx]);
                back=blend(fill,dest,old);
            }
            unsigned a=aa?blend(u16(art.rgb565le+2*(j*w+x)),back,aa):back;
            unsigned b=ab?blend(u16(art.rgb565le+2*((j+1)*w+x)),back,ab):back;
            dest=blend(b,a,f);
            if(coverage){
                auto& alpha=coverage[(y0+y)*dst.stride+x0+x];
                unsigned under=alpha;
                if(old){
                    const unsigned plateAlpha=plate.alpha ? plate.alpha[y*w+x] : 255;
                    under=(plateAlpha*old+under*(255-old)+127)/255;
                }
                const unsigned moved=(aa*(255-f)+ab*f+127)/255;
                alpha=std::uint8_t(moved+(under*(255-moved)+127)/255);
            }
        }
    }
}
}
#if defined(__GNUC__) && !defined(__clang__) && defined(ARDUINO_ARCH_ESP32)
#pragma GCC pop_options
#endif

