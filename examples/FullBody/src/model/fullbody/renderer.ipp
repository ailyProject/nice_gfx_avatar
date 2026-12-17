#pragma once
#include "performer.h"
#include <algorithm>
#include <math.h>
#include <string.h>
#include <sample565.h>
#if defined(ARDUINO_ARCH_ESP32)
#include <sdkconfig.h>
#endif
#if defined(CONFIG_IDF_TARGET_ESP32P4) || defined(CONFIG_IDF_TARGET_ESP32S31) || defined(__wasm__) || defined(NICE_GFX_AVATAR_SCANLINE_TEST)
#define NICE_GFX_AVATAR_SCANLINE_MESH 1
#include <array>
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC push_options
#pragma GCC optimize("O3")
#endif
#endif
namespace nice_gfx_avatar::fullbody {
namespace render_detail {
#include "blue_art.h"
struct Point { float x,y; };
struct Vertex { Point pos,uv; };
struct Texture {
    int w,h; const uint16_t* color; const uint8_t* alpha;
    const uint16_t* target=nullptr; const uint16_t* from=nullptr; unsigned mix=255;
    const uint8_t* sleeve=nullptr; unsigned originalHand=255,opacity=255;
    const uint16_t* speech=nullptr; unsigned speechMix=0;
    const uint32_t* samples=nullptr;
};
#include "acting_art.h"
struct Camera { float scale,ox,oy; Point project(Point p)const{return {ox+p.x*scale,oy+p.y*scale};} };
inline float unit(float x){return std::max(0.f,std::min(1.f,x));}
inline float smooth(float x){x=unit(x);return x*x*(3-2*x);}
inline Point bodyPoint(Point v,const Pose& p) {
    // Shoes stay planted. The knee band takes the compression and the head
    // rides the shoulders. The skirt hem has a little extra lateral travel.
    const float load=smooth((388-v.y)/66);
    const float upper=smooth((335-v.y)/195);
    const float knee=load*(1-load);
    return {v.x+load*p.weight+upper*p.lean+(v.x-165)*knee*p.dip*.003f,
            v.y+load*p.dip+(v.x-165)*upper*p.lean*.0016f};
}
inline uint16_t over(uint16_t dst,uint16_t src,unsigned a) {
    if(a==255)return src;
    const unsigned d=255-a;
    return uint16_t(((((src>>11)*a+(dst>>11)*d+127)/255)<<11) |
        (((((src>>5)&63)*a+((dst>>5)&63)*d+127)/255)<<5) |
        (((src&31)*a+(dst&31)*d+127)/255));
}
template<bool Face>
inline uint16_t faceColor(const Texture& tex,int x,int y,uint16_t base) {
    if constexpr(Face){
        if(tex.target && unsigned(x-107)<FaceWidth && unsigned(y-119)<FaceHeight){
            int fi=(y-119)*FaceWidth+x-107;
            uint16_t color=tex.mix==255?tex.target[fi]:over(tex.from[fi],tex.target[fi],tex.mix);
            if(tex.speech && unsigned(x-152)<28 && unsigned(y-182)<23)
                color=over(color,tex.speech[(y-182)*28+x-152],tex.speechMix);
            return color;
        }
    }
    return base;
}
template<bool Face>
inline uint16_t meshColor(const Texture& tex,int x,int y,int index) {
    return faceColor<Face>(tex,x,y,tex.color[index]);
}
inline unsigned coverage(const Texture& tex,int k){
    unsigned a=tex.alpha[k];
    if(tex.sleeve) a=tex.sleeve[k]+((a-tex.sleeve[k])*tex.originalHand+127)/255;
    return a;
}
// UVs refer to texel boundaries. Filter the four texel centers only where
// coverage changes. Fully opaque line art keeps its original RGB565 colors.
template<bool Face>
inline void drawEdgePixel(uint16_t& dst,const Texture& tex,int u,int v){
    if(tex.samples){
        const int tx=std::clamp(u>>16,0,tex.w-1),ty=std::clamp(v>>16,0,tex.h-1);
        const uint32_t p=tex.samples[ty*tex.w+tx];
        if((p>>24)==0)return;
        if((p>>24)==2){
            dst=over(dst,faceColor<Face>(tex,tx,ty,uint16_t(p)),tex.opacity);
            return;
        }
    }
    const int x=std::clamp(u-32768,0,(tex.w-1)*65536);
    const int y=std::clamp(v-32768,0,(tex.h-1)*65536);
    const int x0=x>>16,y0=y>>16,x1=std::min(x0+1,tex.w-1),y1=std::min(y0+1,tex.h-1);
    const int k0=y0*tex.w+x0,k1=y0*tex.w+x1,k2=y1*tex.w+x0,k3=y1*tex.w+x1;
    const unsigned a=coverage(tex,k0),b=coverage(tex,k1),c=coverage(tex,k2),d=coverage(tex,k3);
    if(!(a|b|c|d))return;
    if((a&b&c&d)==255){
        const int tx=(x+32768)>>16,ty=(y+32768)>>16;
        dst=over(dst,meshColor<Face>(tex,tx,ty,ty*tex.w+tx),tex.opacity);
        return;
    }
    const auto under=dst;
    auto composite=[&](int tx,int ty,int k,unsigned alpha){
        return alpha?over(under,meshColor<Face>(tex,tx,ty,k),alpha):under;
    };
    const auto color=filter565(composite(x0,y0,k0,a),composite(x1,y0,k1,b),
                               composite(x0,y1,k2,c),composite(x1,y1,k3,d),
                               (x>>8)&255,(y>>8)&255).rgb565();
    dst=over(under,color,tex.opacity);
}
// Half-open scanlines give each shared edge to exactly one triangle.
inline void triangle(Surface dst,const Texture& tex,Vertex a,Vertex b,Vertex c) {
    const float bx=b.pos.x-a.pos.x,by=b.pos.y-a.pos.y,cx=c.pos.x-a.pos.x,cy=c.pos.y-a.pos.y;
    const float det=bx*cy-by*cx;
    if(fabsf(det)<1e-5f)return;
    const float du=((b.uv.x-a.uv.x)*cy-(c.uv.x-a.uv.x)*by)/det;
    const float dv=((b.uv.y-a.uv.y)*cy-(c.uv.y-a.uv.y)*by)/det;
    const float duy=(bx*(c.uv.x-a.uv.x)-cx*(b.uv.x-a.uv.x))/det;
    const float dvy=(bx*(c.uv.y-a.uv.y)-cx*(b.uv.y-a.uv.y))/det;
#if NICE_GFX_AVATAR_SCANLINE_MESH
    Point top=a.pos,middle=b.pos,bottom=c.pos;
    if(top.y>middle.y)std::swap(top,middle);
    if(middle.y>bottom.y)std::swap(middle,bottom);
    if(top.y>middle.y)std::swap(top,middle);
    auto slope=[](Point p,Point q){return p.y<q.y?(q.x-p.x)/(q.y-p.y):0.f;};
    float longSlope=slope(top,bottom),firstSlope=slope(top,middle),lastSlope=slope(middle,bottom);
#endif
    const int lo=std::max(dst.firstRow,int(ceilf(std::min({a.pos.y,b.pos.y,c.pos.y})-.5f)));
    const int hi=std::min(dst.endRow,int(ceilf(std::max({a.pos.y,b.pos.y,c.pos.y})-.5f)));
    const int stepU=int(lroundf(du*65536)),stepV=int(lroundf(dv*65536));
    for(int y=lo;y<hi;++y) {
#if NICE_GFX_AVATAR_SCANLINE_MESH
        float row=y+.5f;
        float hits[]={top.x+(row-top.y)*longSlope,row<middle.y?top.x+(row-top.y)*firstSlope:middle.x+(row-middle.y)*lastSlope};
#else
        const Vertex corners[]={a,b,c};
        float hits[3];unsigned count=0;
        for(int j=0;j<3;++j) {
            Point p=corners[j].pos,q=corners[(j+1)%3].pos;
            if(p.y>q.y)std::swap(p,q);
            const float row=y+.5f;
            if(row>=p.y && row<q.y)hits[count++]=p.x+(row-p.y)*(q.x-p.x)/(q.y-p.y);
        }
        if(count!=2)continue;
#endif
        const int left=std::max(0,int(ceilf(std::min(hits[0],hits[1])-.5f)));
        const int right=std::min(dst.width,int(ceilf(std::max(hits[0],hits[1])-.5f)));
        const float dx=left+.5f-a.pos.x,dy=y+.5f-a.pos.y;
        int u=int((a.uv.x+du*dx+duy*dy)*65536),v=int((a.uv.y+dv*dx+dvy*dy)*65536);
        for(int x=left;x<right;++x,u+=stepU,v+=stepV) {
            drawEdgePixel<true>(dst.pixels[y*dst.stride+x],tex,u,v);
        }
    }
}
inline void quad(Surface dst,const Texture& tex,Vertex a,Vertex b,Vertex c,Vertex d) {
    triangle(dst,tex,a,b,c);triangle(dst,tex,a,c,d);
}
#if NICE_GFX_AVATAR_SCANLINE_MESH
#include "mesh_scanlines.h"
#else
inline void mesh(Surface dst,const Camera& cam,const Pose& pose,const SecondaryPose* motion,
          const Texture& tex,int originX,int originY,float wag=0) {
    Vertex strips[2][cols];
    int nx=(tex.w+gridStep-1)/gridStep,ny=(tex.h+gridStep-1)/gridStep;
    for(int j=0;j<=ny;++j){
        float ty=float(std::min(j*gridStep,tex.h)),y=ty+originY;
        Vertex* line=strips[j%2];Vertex* previous=strips[(j+1)%2];
        for(int i=0;i<=nx;++i){
            float tx=float(std::min(i*gridStep,tex.w)),x=tx+originX;
            Point v=bodyPoint({x,y},pose);
            if(motion){
                const auto* w=influence[(j+originY/gridStep)*cols+i+originX/gridStep];
                v.x+=(w[3]*motion->leftHair+w[4]*motion->rightHair+
                      w[2]*motion->tuft+w[5]*motion->fringe)/255;
                v.y+=(-w[0]*motion->leftEar-w[1]*motion->rightEar+.61f*w[2]*motion->tuft+
                       .31f*(w[3]*motion->leftHair-w[4]*motion->rightHair))/255;
            }else{
                const float bend=smooth((x-244)/89)*wag;
                v.x+=.34f*bend;v.y+=bend;
            }
            line[i]={cam.project(v),{tx,ty}};
            if(i && j)quad(dst,tex,previous[i-1],previous[i],line[i],line[i-1]);
        }
    }
}
#endif
inline Point rotate(Point v,float cs,float sn){return {v.x*cs-v.y*sn,v.x*sn+v.y*cs};}
inline void sprite(Surface dst,const Camera& cam,Texture tex,Point anchor,float w,float h,float pivotX,float pivotY,
            float angle,float opacity) {
    if(opacity<.002f)return;
    tex.opacity=unsigned(unit(opacity)*255+.5f);
    const float c=cosf(angle),s=sinf(angle);
    auto vertex=[&](float x,float y){
        Point d=rotate({(x-pivotX)*w,(y-pivotY)*h},c,s);
        return Vertex{cam.project({anchor.x+d.x,anchor.y+d.y}),{x*tex.w,y*tex.h}};
    };
    quad(dst,tex,vertex(0,0),vertex(1,0),vertex(1,1),vertex(0,1));
}
inline void arm(Surface dst,const Camera& cam,const Pose& p,bool right,const float* styles,
                const uint32_t* whole,const uint32_t* sleeve) {
    Texture tex=right?Texture{rightW,rightH,rightColor,rightAlpha}:Texture{leftW,leftH,leftColor,leftAlpha};
    tex.sleeve=right?rightSleeve:leftSleeve;tex.originalHand=unsigned(unit(styles[0])*255+.5f);
    if(tex.originalHand==255){tex.sleeve=nullptr;tex.samples=whole;}
    else if(tex.originalHand==0){tex.alpha=tex.sleeve;tex.sleeve=nullptr;tex.samples=sleeve;}
    const Point origin=right?Point{rightX,rightY}:Point{leftX,leftY};
    const Point shoulder=right?Point{218,245}:Point{112,245};
    const Point elbow=right?Point{239,263}:Point{91,263};
    const float sign=right?1.f:-1.f, angle=-sign*(right?p.rightUpper:p.leftUpper)*.017453293f;
    const float fore=angle-sign*(right?p.rightElbow:p.leftElbow)*.017453293f;
    const float c=cosf(angle),s=sinf(angle),cf=cosf(fore),sf=sinf(fore);
    const Point root=bodyPoint(shoulder,p);
    const Point joint=rotate({elbow.x-shoulder.x,elbow.y-shoulder.y},c,s);
    auto point=[&](float u,float v) {
        Point src={origin.x+u,origin.y+v};
        const float w=smooth(.5f+sign*(src.x-elbow.x)/22);
        Point upper=rotate({src.x-shoulder.x,src.y-shoulder.y},c,s);
        Point lower=rotate({src.x-elbow.x,src.y-elbow.y},cf,sf);
        Point at={root.x+upper.x+w*(joint.x+lower.x-upper.x),root.y+upper.y+w*(joint.y+lower.y-upper.y)};
        return Vertex{cam.project(at),{u,v}};
    };
    Point wristOffset=rotate({right?17.f:-14.f,right?15.f:13.f},cf,sf);
    Point wrist={root.x+joint.x+wristOffset.x,root.y+joint.y+wristOffset.y};
    // The side argument names a side of the screen. The model faces the viewer.
    // Anatomical L is screen-right. Each drawing is already in its worn orientation.
    const float hipUpper=right?26.09f:16.95f,hipElbow=right?-126.31f:-122.84f;
    const float upError=(right?p.rightUpper:p.leftUpper)-hipUpper;
    const float bendError=(right?p.rightElbow:p.leftElbow)-hipElbow;
    const float folded=styles[2]*smooth(1-(fabsf(upError)+fabsf(bendError))/70);
    tex.opacity=unsigned(255*(1-folded)+.5f);
    const Texture palm=right?waveLTex:waveRTex;
    const Texture hip=right?hipLTex:hipRTex;
    const Texture heart=right?heartLTex:heartRTex;
    const float wristTilt=-sign*((right?p.rightElbow:p.leftElbow)-60)*.009f;
    sprite(dst,cam,palm,wrist,32,28,right?.55f:.52f,.91f,wristTilt,styles[1]);
    sprite(dst,cam,hip,wrist,23,19,right?.66f:.36f,.22f,0,styles[2]*(1-folded));
    sprite(dst,cam,heart,wrist,29.6f,23,right?.914f:.086f,.63f,0,styles[3]);
    // Lay the original cuff over the wrist seam after positioning the hand.

    for(int strip=0;strip<12 && tex.opacity;++strip){
        int i=right?strip:11-strip;
        float x=tex.w*i/12.f,z=tex.w*(i+1)/12.f;
        quad(dst,tex,point(x,0),point(z,0),point(z,tex.h),point(x,tex.h));
    }
    sprite(dst,cam,right?sleeveHipLTex:sleeveHipRTex,root,58,53,right?.3786f:.6214f,.29f,0,folded);
}
inline unsigned fraction(float progress){return unsigned(smooth(progress)*255+.5f);}
}
inline void Performer::setExpression(Expression mood){
    using namespace render_detail;
    if(mood>=Expression::Count)return;
    inactive_=0;
    if(mood==mood_)return;
    const auto* last=facePixels[unsigned(mood_)];
    unsigned mix=fraction(faceProgress_);
    if(mix==255)memcpy(faceStart_,last,sizeof faceStart_);
    else for(unsigned i=0;i<FaceWidth*FaceHeight;++i)faceStart_[i]=over(faceStart_[i],last[i],mix);
    mood_=mood;faceProgress_=0;
}
inline bool Performer::setExpression(const char* key){
    using namespace render_detail;
    if(key)for(unsigned i=0;i<unsigned(Expression::Count);++i)
        if(strcmp(key,moodNames[i])==0){setExpression(Expression(i));return true;}
    return false;
}
inline bool Performer::draw(Surface dst,uint8_t details) const {
    using namespace render_detail;
    if(!dst.pixels || dst.width<=0 || dst.height<=0 || dst.stride<dst.width)return false;
    dst.firstRow=std::max(0,dst.firstRow);dst.endRow=std::min(dst.height,dst.endRow);
    if(dst.firstRow>=dst.endRow)return true;
    const float scale=std::min(dst.width/390.f,dst.height/430.f);
    Camera cam={scale,(dst.width-360*scale)*.5f,(dst.height-412*scale)*.5f};
    SecondaryPose m=secondary_;
    if(!(details&Ears))m.leftEar=m.rightEar=0;
    if(!(details&Tuft))m.tuft=0;
    if(!(details&Hair))m.leftHair=m.rightHair=m.fringe=0;
    Texture body={bodyW,bodyH,bodyColor,bodyAlpha};
    body.target=facePixels[unsigned(mood_)];body.from=faceStart_;body.mix=fraction(faceProgress_);
    uint16_t mouth[28*23];
    if(speechMix_>1.f/510){
        float j=unit(jaw_)*4,r=unit(round_)*2;
        int j0=std::min(3,int(j)),r0=std::min(1,int(r));
        unsigned jMix=unsigned((j-j0)*255),rMix=unsigned((r-r0)*255);
        for(unsigned i=0;i<28*23;++i){
            auto row=[&](int q){return over(speechArt[q][r0][i],speechArt[q][r0+1][i],rMix);};
            mouth[i]=over(row(j0),row(j0+1),jMix);
        }
        body.speech=mouth;body.speechMix=unsigned(unit(speechMix_)*255+.5f);
    }
    Texture hair{backHairW,backHairH,backHairColor,backHairAlpha};
    Texture tail{tailW,tailH,tailColor,tailAlpha};
    Texture leg{rightLegW,rightLegH,rightLegColor,rightLegAlpha};
    hair.samples=meshSamples_[0];tail.samples=meshSamples_[1];leg.samples=meshSamples_[2];body.samples=meshSamples_[3];
    mesh(dst,cam,pose_,&m,hair,backHairX,backHairY);
    mesh(dst,cam,pose_,nullptr,tail,tailX,tailY,(details&Tail)?tail_:0);
    mesh(dst,cam,pose_,nullptr,leg,rightLegX,rightLegY);
    mesh(dst,cam,pose_,&m,body,0,0);
    arm(dst,cam,pose_,false,hand_[0],meshSamples_[4],meshSamples_[6]);
    arm(dst,cam,pose_,true,hand_[1],meshSamples_[5],meshSamples_[7]);
    const float t=fmodf(fxPhase_,1.4f)/1.4f,pulse=sinf(3.141593f*t);
    auto fx=[&](Expression mood,Texture tex,float x,float y,float w,float h) {
        float weight=fxWeights_[unsigned(mood)]*pulse;
        if(weight>.008f)sprite(dst,cam,tex,bodyPoint({x,y},pose_),w,h,.5f,.5f,0,weight);
    };
    fx(Expression::Crying,teardropTex,134+t*2,182+t*15,5,8);
    fx(Expression::Funny,teardropTex,204,179+t*6,4,5);
    fx(Expression::Kissy,heartTex,172+t*30,190-t*20,6+6*t,6+5*t);
    fx(Expression::Loving,heartTex,205+5*t,184-8*t,8,7);
    fx(Expression::Cool,glintTex,204,160,8,8);
    fx(Expression::Surprised,exclamationTex,249,125,9,15);
    fx(Expression::Shocked,teardropTex,214,154+t*7,6,10);
    fx(Expression::Thinking,thoughtTex,230,139,13,8);
    fx(Expression::Confused,questionTex,244,130,13,16);
    fx(Expression::Sleepy,sleepTex,219+t*9,143-t*12,9,10);
    fx(Expression::Angry,angerTex,211,135,11,10);
    fx(Expression::Embarrassed,cheekTex,123,184,10,4);
    fx(Expression::Embarrassed,cheekTex,205,181,10,4);
    return true;
}
}
#if NICE_GFX_AVATAR_SCANLINE_MESH
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC pop_options
#endif
#undef NICE_GFX_AVATAR_SCANLINE_MESH
#endif
