#include "accents.h"
#include <algorithm>
#include <cmath>
namespace nice_gfx_avatar::blue_portrait {
inline float ease(float t){t=std::clamp(t,0.f,1.f);return t*t*(3-2*t);}
struct Painter {
    Surface dst;const Pack& pack;const Displacement* warp;
    void sprite(unsigned id,float x,float y,float w,float h,float angle,float opacity) const{
        if(opacity<=.003f)return;
        // Take the anchor along with the deformed face but retain the sprite's own shape.
        const float gx=std::clamp(x/1254*(Grid-1),0.f,float(Grid-1)),gy=std::clamp(y/1254*(Grid-1),0.f,float(Grid-1));
        int i=std::min(int(gx),Grid-2),j=std::min(int(gy),Grid-2);
        Displacement d{};float fx=gx-i,fy=gy-j;
        for(int iy=0;iy<2;iy++)for(int ix=0;ix<2;ix++){
            float k=(ix?fx:1-fx)*(iy?fy:1-fy);auto v=warp[(j+iy)*Grid+i+ix];
            d.x+=v.x*k;d.y+=v.y*k;
        }
        float scale=Size/1254.f;Point anchor{x*scale-d.x,y*scale-d.y};
        Matrix quad{w*scale,0,0,h*scale,anchor.x-w*scale*.5f,anchor.y-h*scale*.5f};
        const Matrix fit{dst.width/float(Size),0,0,dst.height/float(Size),0,0};
        const auto transform=Matrix::about(anchor,0,0,1,1,angle).thenLocal(quad);
        drawSpriteOpacity(dst,pack.sprite(id),fit.thenLocal(transform),opacity);
    }
};
inline void tear(const Painter& g,float t,bool right,float opacity){
    // Cross-dissolve the generated pooling/budding/stretching/detached cels.
    // Each cel is aligned at its top lip until the drop detaches.
    const float edgeX=right?820:439,sign=right?1.f:-1.f;
    const float fall=ease((t-.57f)/.43f);
    const float x=edgeX+sign*(3*ease(t/.6f)+14*fall);
    const float top=(right?748.f:750.f)+72*fall;
    constexpr float at[]={.12f,.32f,.56f,.78f};
    constexpr unsigned ids[]={Pool,Bud,Tail,Drop};
    constexpr float width[]={42,41,36,20},height[]={10,20,43,33};
    int n=0;while(n<2&&t>at[n+1])++n;
    float b=ease((t-at[n])/(at[n+1]-at[n]));
    g.sprite(ids[n],x,top+height[n]/2,width[n],height[n],sign*.045f,opacity*(1-b));
    g.sprite(ids[n+1],x,top+height[n+1]/2,width[n+1],height[n+1],sign*.045f,opacity*b);
}
inline void drawAccents(Surface dst,const Pack& pack,const Pose& p,const Displacement* warp){
    Painter g{dst,pack,warp};
    for(const auto& fx:p.effects){
        if(fx.kind==Accent::None||fx.age<0||fx.life<=0)continue;
        float t=std::clamp(fx.age/fx.life,0.f,1.f);
        float alpha=ease(t/.15f)*ease((1-t)/.29f);
        float lift=ease(t),pulse=std::sin(t*3.141593f);
        switch(fx.kind){
        case Accent::Tears:case Accent::TearOfJoy:
            tear(g,t,fx.kind==Accent::TearOfJoy||(fx.variant&1),alpha);break;
        case Accent::Kiss: {
            float a=ease((t-.03f)/.90f),size=23+43*pulse;
            g.sprite(Heart,669+162*a,815-95*a-16*pulse,size,size*.86f,-.28f+.44f*a,alpha);
            break;
        }
        case Accent::Hearts:
            g.sprite(Heart,878+34*lift,755-62*lift,27+13*pulse,23+11*pulse,.14f,alpha*.88f);break;
        case Accent::Sparkle:{
            float size=18+39*pulse;
            g.sprite(Glint,820,665,size,size,-.30f+.67f*t,alpha);
            g.sprite(Glint,842,653,15*pulse,15*pulse,.22f,alpha*.67f);
            break;
        }
        case Accent::Exclaim:case Accent::Question:{
            bool question=fx.kind==Accent::Question;
            float bump=std::sin(std::min(1.f,t/.37f)*3.141593f);
            float scale=.82f+.21f*ease(t/.22f)+.23f*bump;
            g.sprite(question?QuestionMark:Exclamation,1072+6*bump,378-23*ease(t/.22f)-9*bump,
                     (question?53:32)*scale,72*scale,question?-.12f+.13f*pulse:.14f,alpha);
            break;
        }
        case Accent::Thought:
            g.sprite(Dots,973+11*lift,421-18*lift,69,42,-.07f,alpha*.9f);break;
        case Accent::Sleep:
            g.sprite(Zzz,929+46*t,565-58*t,23+15*t,24+15*t,-.15f+.23f*t,alpha);break;
        case Accent::Blush:
            g.sprite(Cheek,427,793,46,18,-.11f,.46f*alpha);
            g.sprite(Cheek,829,793,46,18,.08f,.46f*alpha);break;
        case Accent::Anger:
            g.sprite(Stress,888,568,42+7*pulse,41+7*pulse,.10f,alpha*.89f);break;
        case Accent::Sweat:
            g.sprite(Drop,895,650+36*lift,21,34,.13f,alpha*.90f);break;
        default:break;
        }
    }
}
}

