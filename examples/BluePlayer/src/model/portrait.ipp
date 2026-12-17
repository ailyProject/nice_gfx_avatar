#include "portrait.h"
#include <storage.h>
#ifdef ARDUINO_ARCH_ESP32
#include <esp_heap_caps.h>
#endif
#include "accents.ipp"
#include <algorithm>
#include <cmath>
#include <cstring>
namespace nice_gfx_avatar::blue_portrait {
constexpr float Ref=1254.f, K=Size/Ref;
inline float fade(float v){v=std::clamp(v,0.f,1.f);return v*v*(3-2*v);}
inline float oval(float x,float y,float cx,float cy,float rx,float ry){
    float a=(x-cx)/rx,b=(y-cy)/ry;
    return fade((1-a*a-b*b)*2.3f);
}
inline void part(Surface s,const Pack& pack,unsigned id,float x,float y,float w,float h,bool mirror=false,float opacity=1.f){
    drawSpriteOpacity(s,pack.sprite(id),{(mirror?-w:w)*K,0,0,h*K,(mirror?x+w:x)*K,y*K},opacity);
}
inline void actingEyes(Surface dst,const Pack& pack,const Pose& p){
    constexpr int x0=scaled(128),y0=scaled(211),width=scaled(256),height=scaled(112);
    constexpr unsigned count=static_cast<unsigned>(Mood::Count);
    float weights[count]{};
    float blink=fade(p.blink);
    for(unsigned i=0;i<count;i++)weights[i]=p.eyeWeights[i]*(1-blink);
    // A photographed-style blink passes through the half-lidded pose. Both
    // the half pose and the closed pose use ink registered to this character.
    float half=4*blink*(1-blink)*.42f;
    for(auto& w:weights)w*=1-half;
    weights[unsigned(Mood::Sleepy)]+=half;
    const float closed=blink*(1-half);
    struct Entry { Sprite art;int weight; };
    Entry entries[count+1];unsigned n=0;
    if (closed>=.5f/255) entries[n++]={pack.sprite(ClosedEyes),int(255*closed+.5f)};
    for(unsigned i=1;i<count;i++){
        int w=int(255*weights[i]+.5f);
        if(w<1)continue;
        auto sprite=pack.sprite(ActingEyes+i);
        if(sprite.width==width&&sprite.height==height)entries[n++]={sprite,w};
    }
    if(n==0)return;
    // A settled expression needs one registered exposure. Most of its mask
    // is either empty or fully covered, including both irises.
    if(n==1){
        const auto& eye=entries[0];
        for(int y=0;y<height;++y){
            auto* row=dst.pixels+(y+y0)*dst.stride+x0;
            for(int x=0;x<width;++x){
                const int j=y*width+x, a=eye.weight*eye.art.alpha[j];
                if(!a)continue;
                const auto* tex=eye.art.rgb565le+j*2;
                const int c=tex[0]|(int(tex[1])<<8);
                if(a==65025){row[x]=uint16_t(c);continue;}
                const int base=row[x],b=65025-a;
                auto mix=[&](int from,int to){return (from*b+to*a+32512)/65025;};
                row[x]=uint16_t((mix(base>>11,c>>11)<<11)|
                                (mix((base>>5)&63,(c>>5)&63)<<5)|mix(base&31,c&31));
            }
        }
        return;
    }
    for(int y=0;y<height;y++)for(int x=0;x<width;x++){
        int j=y*width+x;int mask=entries[0].art.alpha[j];
        if(!mask)continue;
        auto& pixel=dst.pixels[(y+y0)*dst.stride+x+x0];
        int r=pixel>>11,g=(pixel>>5)&63,b=pixel&31,dr=0,dg=0,db=0;
        for(unsigned i=0;i<n;i++){
            const auto* tex=entries[i].art.rgb565le+j*2;int c=tex[0]|(int(tex[1])<<8);
            int w=entries[i].weight;
            dr+=((c>>11)-r)*w;dg+=(((c>>5)&63)-g)*w;db+=((c&31)-b)*w;
        }
        constexpr float inv=1.f/(255.f*255);
        auto mix=[&](int base,int change,int max){return std::clamp(int(base+change*mask*inv+.5f),0,max);};
        pixel=(mix(r,dr,31)<<11)|(mix(g,dg,63)<<5)|mix(b,db,31);
    }
}
inline bool Character::bind(const Pack& assets){
    if(assets.count()!=ArtCount)return false;
    Sprite original=assets.sprite(Original);
    if(original.width!=Size||original.height!=Size)return false;
    if(!workspace_){
        constexpr size_t bytes=Size*Size*(sizeof(uint16_t)+sizeof(uint8_t));
#if defined(CONFIG_IDF_TARGET_ESP32P4)
        workspace_=static_cast<uint16_t*>(heap_caps_malloc(bytes,MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT));
#endif
        if(!workspace_)workspace_=static_cast<uint16_t*>(allocateAvatarStorage(bytes));
        if(!workspace_)return false;
    }
    assets_=assets;
    if(!worker_)worker_=createPortraitWarpWorker();
    // Store premultiplied color so interpolation at hair edges cannot sample the painted background.
    std::fill_n(base,Size*Size,std::uint16_t{});
    drawSprite({base,Size,Size,Size},original,{float(Size),0,0,float(Size),0,0});
    for(int j=0;j<Grid;j++)for(int i=0;i<Grid;i++){
        float x=float(i)/(Grid-1),y=float(j)/(Grid-1);
        auto& w=weights[j*Grid+i];
        // Taper motion toward the cropped neckline and outer edge.
        float border=fade(x/.065f)*fade((1-x)/.065f)*fade(y/.045f)*fade((1-y)/.08f);
        w.head=oval(x,y,.5f,.44f,.495f,.49f)*fade((.82f-y)/.093f)*border;
        w.hair=std::max(oval(x,y,.16f,.79f,.20f,.34f),oval(x,y,.84f,.79f,.20f,.34f))*border;
        w.body=oval(x,y,.50f,.90f,.34f,.22f)*border;
        w.eyeL=oval(x,y,.374f,.553f,.089f,.065f);w.eyeR=oval(x,y,.626f,.553f,.089f,.065f);
        w.browL=oval(x,y,.379f,.445f,.090f,.064f);w.browR=oval(x,y,.622f,.445f,.090f,.064f);
        w.mouth=oval(x,y,.502f,.654f,.077f,.034f);
    }
    return true;
}
inline void Character::paint(Surface dst,const Pose& p){
    const Pack* pack=&assets_;
    auto* expression=workspace_;
    auto* coverage=reinterpret_cast<uint8_t*>(workspace_+Size*Size);
    Surface s{expression,Size,Size,Size};
    std::memcpy(expression,base,sizeof base);
    std::memcpy(coverage,assets_.sprite(Original).alpha,Size*Size);
    drawPinned(s,pack->sprite(Tuft),pack->sprite(TuftPlate),scaled(118),0,scaled(124),scaled(5),p.tuft*Size,0,coverage);
    drawPinned(s,pack->sprite(FinLeft),pack->sprite(FinLeftPlate),scaled(3),scaled(223),scaled(83),scaled(4),p.leftFin*Size,0,coverage);
    drawPinned(s,pack->sprite(FinRight),pack->sprite(FinRightPlate),scaled(412),scaled(223),scaled(14),scaled(91),p.rightFin*Size,0,coverage);
    actingEyes(s,*pack,p);
    bool talking=p.shape!=Viseme::Rest && p.open>.045f;
    auto rest=p.face.mouth;
    const float restOpacity=1.f-p.speechMouth;
    if(talking||(rest!=RestMouth::Original && p.accentOpacity>.2f && restOpacity>0)){
        part(s,*pack,MouthSkin,584,799,95,42,false,talking?1.f:restOpacity);
        unsigned k=static_cast<unsigned>(p.shape);
        if(k>=1&&k<=5&&p.open>.045f){
            static constexpr float widths[]={0,73,83,37,76,54},heights[]={0,53,21,38,37,54};
            float w=widths[k]*(1+p.joy*.12f)*(1.05f-p.round*.09f);
            float h=heights[k]*(.42f+.63f*p.open);
            part(s,*pack,A+k-1,630-w/2,820-h*.30f,w,h);
        } else {
            auto ink=[&](unsigned sprite,float x,float y,float w,float h){part(s,*pack,sprite,x,y,w,h,false,restOpacity);};
            switch(rest){
            case RestMouth::Frown: ink(SadInk,599,816,64,16);break;
            case RestMouth::Grin: ink(SmileInk,588,811,83,25);break;
            case RestMouth::Laugh: ink(LaughInk,577,797,104,61);break;
            case RestMouth::O: ink(O,610,807,40,p.mood==Mood::Shocked?54:37);break;
            case RestMouth::Pucker: ink(KissInk,619,806,24,32);break;
            case RestMouth::Smirk: ink(ShyInk,597,808,70,22);break;
            case RestMouth::Gentle: ink(SmileInk,589,811,81,20);break;
            case RestMouth::Shy: ink(ShyInk,603,813,56,18);break;
            case RestMouth::Quiver: ink(SobInk,592,812+1.2f*std::sin(p.phase*13),78,31);break;
            case RestMouth::Think: ink(ThinkInk,610,818,48,13);break;
            case RestMouth::Doubt: ink(DoubtInk,608,816,49,15);break;
            case RestMouth::Tongue: ink(TongueInk,589,805,86,42);break;
            case RestMouth::Taste: ink(TasteInk,591,805,77,42);break;
            case RestMouth::Yawn: ink(O,616,815,29,21+6*std::sin(p.phase*1.65f));break;
            case RestMouth::Original: break;
            }
        }
    }
    const float puzzledGaze=p.eyeWeights[unsigned(Mood::Confused)]*std::sin(p.moodAge*2.9f)*.0037f;
    for(int j=0;j<Grid;j++)for(int i=0;i<Grid;i++){
        int id=j*Grid+i;
        float x=float(i)/(Grid-1),y=float(j)/(Grid-1);
        const auto& w=weights[id];
        float angle=p.lean*.51f;
        float dx=w.head*(-(y-.75f)*angle+.0015f*p.gaze);
        float dy=w.head*((x-.5f)*angle+p.nod*.00135f);
        dx+=w.hair*(p.hair*.093f+p.lean*.027f);
        dy+=w.hair*p.nod*.0006f-w.body*p.breath*.0018f;
        dx+=(w.eyeL+w.eyeR)*p.gaze*.0018f;
        dy+=(w.browL-w.browR)*p.curiosity*.003f-(w.browL+w.browR)*p.face.browHeight*.011f;
        dy+=(w.browL*(x-.379f)+w.browR*(.622f-x))*p.face.browSlope*.28f;
        // The eye outline comes from the registered drawing; preserve iris size.
        
        dx+=(w.eyeL+w.eyeR)*puzzledGaze;
        dy-=w.mouth*p.face.smile*(.0018f+std::fabs(x-.502f)*.10f);
        movement[id]={-dx*(Size-1),-dy*(Size-1)};
    }
    compositePortrait(dst,s,coverage,movement,backdrop,worker_);
    drawAccents(dst,*pack,p,movement);
}
}

