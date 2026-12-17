// The four unrotated mesh layers have monotone vertical grid edges. Intersect
// those edges once per display row, then sample the texture between neighbors.
constexpr int spanWidth=3*gridStep,spanHeight=2*gridStep;
enum SpanAlpha : uint8_t { Clear, Mixed, Solid };
template<int W,int H>
constexpr auto classifyRows(const uint8_t (&alpha)[W*H]) {
    constexpr int n=(W+spanWidth-1)/spanWidth;
    std::array<uint8_t,H*n> result{};
    for(int y=0;y<H;++y)for(int i=0;i<n;++i){
        unsigned combined=0,common=255;
        for(int x=std::max(0,i*spanWidth-1);x<std::min(W,(i+1)*spanWidth+1);++x){
            unsigned a=alpha[y*W+x];combined|=a;common&=a;
        }
        result[y*n+i]=combined==0?Clear:common==255?Solid:Mixed;
    }
    // The four texels used by an edge sample can straddle the next row or tile.
    auto guarded=result;
    for(int y=0;y<H;++y)for(int i=0;i<n;++i){
        const int k=y*n+i;
        if(result[k]!=result[std::max(0,y-1)*n+i] || result[k]!=result[std::min(H-1,y+1)*n+i])
            guarded[k]=Mixed;
    }
    return guarded;
}
inline constexpr auto tailSpans=classifyRows<tailW,tailH>(tailAlpha);
inline constexpr auto legSpans=classifyRows<rightLegW,rightLegH>(rightLegAlpha);
inline constexpr auto bodySpans=classifyRows<bodyW,bodyH>(bodyAlpha);
// Hair and body share rig coordinates and vertex motion. Do not fetch hair
// underneath a fully opaque body run. Keep a one-pixel guard on every edge.
constexpr auto visibleHairSpans(){
    auto spans=classifyRows<backHairW,backHairH>(backHairAlpha);
    constexpr int hn=(backHairW+spanWidth-1)/spanWidth,bn=(bodyW+spanWidth-1)/spanWidth;
    static_assert(backHairX%spanWidth==0 && backHairY%spanHeight==0);
    for(int y=0;y<backHairH;++y)for(int i=0;i<hn;++i){
        int srcY=y+backHairY,x=backHairX+i*spanWidth,end=std::min(x+spanWidth,backHairX+backHairW);
        if(x<=0||end>=bodyW||srcY<=0||srcY>=bodyH-1)continue;
        bool covered=true;
        for(int row=srcY-1;row<=srcY+1 && covered;++row)
            covered=bodySpans[row*bn+x/spanWidth]==Solid &&
                    bodyAlpha[row*bodyW+x-1]==255 && bodyAlpha[row*bodyW+end]==255;
        if(covered)spans[y*hn+i]=Clear;
    }
    return spans;
}
inline constexpr auto hairSpans=visibleHairSpans();

struct ColumnEdge {
    Point top,bottom;
    int u=0,vEnd=0;
    float x=0,v=0,dx=0,dv=0;
};
// High byte classifies the 3x3 footprint around the nearest texel. Uniform
// coverage needs one aligned load. Mixed coverage uses the original four taps.
template<bool Face>
inline void drawCachedSpan(uint16_t* out,int count,const Texture& tex,int u,int v,int du,int dv){
    for(int i=0;i<count;++i,u+=du,v+=dv){
        const int x=u>>16,y=v>>16;
        if(unsigned(y)>=unsigned(tex.h))continue;
        const int index=y*tex.w+x;
        const uint32_t sample=tex.samples[index];
        const unsigned kind=sample>>24;
        if(kind==Clear)continue;
        if(kind==Solid){
            out[i]=faceColor<Face>(tex,x,y,uint16_t(sample));
            continue;
        }
        int fx=std::clamp(u-32768,0,(tex.w-1)*65536),fy=std::clamp(v-32768,0,(tex.h-1)*65536);
        int x0=fx>>16,y0=fy>>16,x1=std::min(x0+1,tex.w-1),y1=std::min(y0+1,tex.h-1);
        uint32_t a=tex.samples[y0*tex.w+x0],b=tex.samples[y0*tex.w+x1];
        uint32_t c=tex.samples[y1*tex.w+x0],d=tex.samples[y1*tex.w+x1];
        if(((a|b|c|d)&0x00ff0000)==0)continue;
        if(((a&b&c&d)&0x00ff0000)==0x00ff0000){
            out[i]=faceColor<Face>(tex,x,y,uint16_t(sample));continue;
        }
        const uint16_t under=out[i];
        auto composite=[&](uint32_t p,int tx,int ty){
            const unsigned alpha=(p>>16)&255;
            return alpha?over(under,faceColor<Face>(tex,tx,ty,uint16_t(p)),alpha):under;
        };
        out[i]=filter565(composite(a,x0,y0),composite(b,x1,y0),composite(c,x0,y1),composite(d,x1,y1),
                         (fx>>8)&255,(fy>>8)&255).rgb565();
    }
}
template<bool Face>
void drawMeshSpan(uint16_t* out,int count,const Texture& tex,int tile,int tileCount,
                  const uint8_t* classes,int u,int v,int du,int dv) {
    constexpr int shift=16;
    int y=v>>shift,lastY=(v+dv*(count-1))>>shift;
    if(tex.samples){
        if(y==lastY && unsigned(y)<unsigned(tex.h)){
            const auto kind=classes[y*tileCount+tile];
            if(kind==Clear)return;
            if(kind==Solid){
                const auto* row=tex.samples+y*tex.w;
                for(int i=0;i<count;++i,u+=du){
                    const int x=u>>shift;
                    out[i]=faceColor<Face>(tex,x,y,uint16_t(row[x]));
                }
                return;
            }
        }
        drawCachedSpan<Face>(out,count,tex,u,v,du,dv);
        return;
    }
    if(y==lastY){
        if(unsigned(y)>=unsigned(tex.h))return;
        const auto type=classes[y*tileCount+tile];
        if(type==Clear)return;
        const int row=y*tex.w;
        if(type==Solid){
            for(int i=0;i<count;++i,u+=du){
                int x=u>>shift;out[i]=meshColor<Face>(tex,x,y,row+x);
            }
        }else{
            for(int i=0;i<count;++i,u+=du,v+=dv)drawEdgePixel<Face>(out[i],tex,u,v);
        }
    }else{
        for(int i=0;i<count;++i,u+=du,v+=dv){
            int ty=v>>shift;
            if(unsigned(ty)>=unsigned(tex.h))continue;
            drawEdgePixel<Face>(out[i],tex,u,v);
        }
    }
}
inline void mesh(Surface dst,const Camera& cam,const Pose& pose,const SecondaryPose* motion,
          const Texture& tex,int originX,int originY,float wag=0) {
    const auto* classes=tex.alpha==bodyAlpha?bodySpans.data():tex.alpha==backHairAlpha?
        hairSpans.data():tex.alpha==tailAlpha?tailSpans.data():legSpans.data();
    auto project=[&](int u,int v){
        int x=u+originX,y=v+originY;
        Point p=bodyPoint({float(x),float(y)},pose);
        if(motion){
            int gx=std::min(cols-1,(x+gridStep-1)/gridStep);
            int gy=std::min(rows-1,(y+gridStep-1)/gridStep);
            const auto* w=influence[gy*cols+gx];
            p.x+=(w[3]*motion->leftHair+w[4]*motion->rightHair+w[2]*motion->tuft+w[5]*motion->fringe)/255;
            p.y+=(-w[0]*motion->leftEar-w[1]*motion->rightEar+.61f*w[2]*motion->tuft+
                  .31f*(w[3]*motion->leftHair-w[4]*motion->rightHair))/255;
        }else{
            float bend=smooth((x-244)/89.f)*wag;p.x+=.34f*bend;p.y+=bend;
        }
        return cam.project(p);
    };
    constexpr int maxColumns=(bodyW+spanWidth-1)/spanWidth+1;
    int n=(tex.w+spanWidth-1)/spanWidth;
    ColumnEdge edge[maxColumns];
    float minY=float(dst.height),maxY=0;
    for(int i=0;i<=n;++i){
        auto& e=edge[i];e.u=std::min(tex.w,i*spanWidth);e.bottom=project(e.u,0);
        minY=std::min(minY,e.bottom.y);maxY=std::max(maxY,project(e.u,tex.h).y);
    }
    int lastRow=std::min(dst.endRow,int(ceilf(maxY-.5f)));
    for(int y=std::max(dst.firstRow,int(ceilf(minY-.5f)));y<lastRow;++y){
        const float center=y+.5f;
        for(int i=0;i<=n;++i){
            auto& e=edge[i];
            if(e.vEnd==0 || (center>=e.bottom.y && e.vEnd<tex.h)){
                int v0;
                do{
                    v0=e.vEnd;e.top=e.bottom;e.vEnd=std::min(tex.h,v0+spanHeight);
                    e.bottom=project(e.u,e.vEnd);
                }while(center>=e.bottom.y && e.vEnd<tex.h);
                float inv=1.f/(e.bottom.y-e.top.y);
                e.dx=(e.bottom.x-e.top.x)*inv;e.dv=(e.vEnd-v0)*inv;
                e.x=e.top.x+(center-e.top.y)*e.dx;e.v=v0+(center-e.top.y)*e.dv;
            }else{e.x+=e.dx;e.v+=e.dv;}
        }
        for(int i=0;i<n;++i){
            const auto& a=edge[i];const auto& b=edge[i+1];
            // Whole transparent runs are frequent around hair, shoes and tail.
            // Test both ends when the span straddles a source scanline.
            int ay=int(floorf(a.v)),by=int(floorf(b.v));
            if(unsigned(ay)<unsigned(tex.h) && unsigned(by)<unsigned(tex.h) &&
               std::abs(ay-by)<=1 && classes[ay*n+i]==Clear && classes[by*n+i]==Clear)continue;
            int x0=std::max(0,int(ceilf(a.x-.5f))),x1=std::min(dst.width,int(ceilf(b.x-.5f)));
            if(x1<=x0)continue;
            float inv=1.f/(b.x-a.x),offset=x0+.5f-a.x;
            float du=(b.u-a.u)*inv,dv=(b.v-a.v)*inv;
            int count=x1-x0,stepU=int(du*65536),stepV=int(dv*65536);
            int u=int((a.u+offset*du)*65536),v=int((a.v+offset*dv)*65536);
            // Roundoff on a pixel exactly at an edge must stay in its half-open tile.
            u=std::clamp(u,a.u*65536,b.u*65536-1);
            if(count>1 && u+(count-1)*stepU>=b.u*65536)stepU=(b.u*65536-1-u)/(count-1);
            uint16_t* out=dst.pixels+y*dst.stride+x0;
            if(tex.target && a.u<107+FaceWidth && b.u>107 &&
               std::min(a.v,b.v)<119+FaceHeight && std::max(a.v,b.v)>=119)
                drawMeshSpan<true>(out,count,tex,i,n,classes,u,v,stepU,stepV);
            else drawMeshSpan<false>(out,count,tex,i,n,classes,u,v,stepU,stepV);
        }
    }
}
