#include "NiceGfxAvatar.h"
#include "storage.h"
#include "warp.h"
#include "sample565.h"
#include <algorithm>
#include <cstdlib>
#include <cmath>
#include <cstring>

#ifdef ARDUINO_ARCH_ESP32
#include <FS.h>
#include <esp_heap_caps.h>
#endif

namespace nice_gfx_avatar {
namespace {
constexpr unsigned HeaderBytes = 36, LayerBytes = 12, AllMoods = 255;
struct PhotoWeights { float head, brows, eyes, cheeks; };
float smoothUnit(float v){
    v=std::clamp(v,0.f,1.f);
    return v*v*(3.f-2.f*v);
}
// The iris moves inside the eye opening. The edge of the lid and the frame
// stay registered. Read in the opposite direction to the in-place write.
void shiftIrises(Surface dst,const PhotoGesture& g,float visible){
    const float shift=g.lookX*visible;
    if(std::fabs(shift)<.02f || g.irisRadiusX<=0 || g.irisRadiusY<=0)return;
    for(const auto& eye:g.irises){
        const int left=std::max(1,int(std::floor(eye.x-g.irisRadiusX)));
        const int right=std::min(dst.width-2,int(std::ceil(eye.x+g.irisRadiusX)));
        const int top=std::max(0,int(std::floor(eye.y-g.irisRadiusY)));
        const int bottom=std::min(dst.height-1,int(std::ceil(eye.y+g.irisRadiusY)));
        if(left>right)continue;
        for(int y=top;y<=bottom;++y){
            const float v=(y-eye.y)/g.irisRadiusY;
            auto* row=dst.pixels+y*dst.stride;
            for(int i=0;i<=right-left;++i){
                const int x=shift>0?right-i:left+i;
                const float u=(x-eye.x)/g.irisRadiusX;
                const float weight=std::clamp(1.f-u*u-v*v,0.f,1.f);
                if(weight<=0)continue;
                const float sample=std::clamp(x-shift*weight,float(left-1),float(right+1));
                const int a=int(sample),b=std::min(dst.width-1,a+1);
                row[x]=filter565(row[a],row[b],row[a],row[b],unsigned((sample-a)*256),0).rgb565();
            }
        }
    }
}
unsigned u16(const std::uint8_t* p) {
    return unsigned(p[0]) | (unsigned(p[1]) << 8);
}
int s16(const std::uint8_t* p) {
    int value = int(u16(p));
    return value >= 32768 ? value - 65536 : value;
}
// Four registered exposures per strip. Frame zero is the underlying photograph.
void drawPhotoStrip(Surface target, Sprite strip, const Matrix& transform, float amount, float weight) {
    constexpr int stages = 4;
    if (!(amount > 0) || strip.height % stages != 0) return;
    strip.height /= stages;
    const std::size_t count = std::size_t(strip.width) * strip.height;
    const float position = std::min(amount, 1.f) * stages;
    const int first = int(position);
    auto draw = [&](int frame, float opacity) {
        Sprite tile = strip;
        tile.rgb565le += (frame - 1) * count * 2;
        tile.alpha += (frame - 1) * count;
        drawSpriteOpacity(target, tile, transform, opacity * weight);
    };
    if (first) draw(first, 1.f);
    if (first < stages && position > first) draw(first + 1, position - first);
}
void expandRgba(Surface src,std::uint8_t* dst){
    if(!dst)return;
    for(int y=0;y<src.height;y++)for(int x=0;x<src.width;x++){
        const auto p=src.pixels[std::size_t(y)*src.stride+x];
        *dst++=((p>>11)*255+15)/31;*dst++=(((p>>5)&63)*255+31)/63;
        *dst++=((p&31)*255+15)/31;*dst++=255;
    }
}
}

void* allocateAvatarStorage(std::size_t size) {
#ifdef ARDUINO_ARCH_ESP32
    if (auto* mem = heap_caps_malloc(size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)) return mem;
#endif
    return std::malloc(size);
}
void* AvatarRenderer::operator new(std::size_t size, const std::nothrow_t&) noexcept {
    return allocateAvatarStorage(size);
}
void AvatarRenderer::operator delete(void* storage) noexcept { std::free(storage); }
void AvatarRenderer::operator delete(void* storage, const std::nothrow_t&) noexcept { std::free(storage); }

bool NiceGfxAvatar::begin() {
    if (!startupModel_.load) return true;
    if (startupBackground_ < -1 || startupBackground_ > 0xffff ||
        !startupModel_.load(*this, startupBackground_)) return false;
    activeModel_ = startupModel_;
    resetPose();
    return true;
}

bool NiceGfxAvatar::loadRenderer(std::unique_ptr<AvatarRenderer> renderer, int width, int height) {
    if (!renderer || width <= 0 || height <= 0) return false;
    end();
    renderer_ = std::move(renderer);
    width_ = width;
    height_ = height;
    resetPose();
    return true;
}

NiceGfxAvatar::~NiceGfxAvatar() { end(); }
void NiceGfxAvatar::resetPose() {
    animator_.reset();
    animator_.usePhotoTransitions(photo_);
    mood_ = Mood::Calm;
}
void NiceGfxAvatar::end() {
    std::free(drawBuffer_);
    drawBuffer_ = nullptr;
    drawCapacity_ = 0;
    renderer_.reset();
    activeModel_ = {};
    destroyPortraitWarpWorker(warpWorker_);warpWorker_=nullptr;
    std::free(tileStorage_);tileStorage_=nullptr;
    std::free(ownedBytes_);
    ownedBytes_ = nullptr;
    std::free(photoStorage_);
    photoStorage_ = nullptr;
    closedLips_={};
    lipProfile_=nullptr;
    photoPrefix_ = 0;
    upperFace_={};
    layers_ = nullptr;
    layerCount_ = 0;
    photo_ = false;
    photoMatte_ = nullptr;
    photoBackdrop_ = -1;
    pack_ = {};
    width_ = height_ = 0;
}
bool NiceGfxAvatar::load(const void* bytes, std::size_t size) {
    const auto* data = static_cast<const std::uint8_t*>(bytes);
    if (!data || size < HeaderBytes || std::memcmp(data, "NSC1", 4) != 0) return false;
    unsigned width = u16(data + 4), height = u16(data + 6);
    const unsigned layerField = u16(data + 8);
    const bool transparent = (layerField & 0x8000) != 0;
    const unsigned count = layerField & 0x7fff;
    if (!width || !height || width > 1024 || height > 1024 || !count || count > 128) return false;
    unsigned offset = HeaderBytes + LayerBytes * count;
    Pack next;
    std::size_t spriteBytes;
    if (offset > size || !next.bind(data + offset, size - offset, &spriteBytes)) return false;
    const std::size_t motionOffset = offset + spriteBytes;
    EyeMorph upperFace;
    if (!upperFace.bind(data + motionOffset, size - motionOffset, width, height)) return false;
    Rig rig{};
    rig.bodyPivot = {float(s16(data + 12)), float(s16(data + 14))};
    rig.neckPivot = {float(s16(data + 16)), float(s16(data + 18))};
    rig.units = width / 320.f;
    for (unsigned i = 0; i < 8; ++i) {
        unsigned index = u16(data + 20 + 2 * i);
        if (index >= next.count()) return false;
        if (i < 6) rig.mouths[i] = index;
        else if (i == 6) rig.worriedMouth = index;
        else rig.closedEye = index;
    }
    const auto* layers = data + HeaderBytes;
    bool photo = false;
    int mouthLeft=int(width),mouthTop=int(height),mouthRight=0,mouthBottom=0;
    unsigned upperFaceLayer=count;
    for (unsigned i = 0; i < count; ++i) {
        const auto* l = layers + LayerBytes * i;
        if ((l[0] & 0x7f) > unsigned(Role::PhotoEyeRight) ||
            (l[1] != AllMoods && l[1] >= unsigned(Mood::Count)) ||
            u16(l + 2) >= next.count() || !u16(l + 8) || !u16(l + 10)) return false;
        const Role role = static_cast<Role>(l[0] & 0x7f);
        if(role==Role::PhotoMouth || role==Role::PhotoEyeLeft || role==Role::PhotoEyeRight)
            upperFaceLayer=std::min(upperFaceLayer,i);
        if (role == Role::PhotoMouth) {
            const int x=s16(l+4),y=s16(l+6);
            mouthLeft=std::min(mouthLeft,std::max(0,x));mouthTop=std::min(mouthTop,std::max(0,y));
            mouthRight=std::max(mouthRight,std::min(int(width),x+int(u16(l+8))));
            mouthBottom=std::max(mouthBottom,std::min(int(height),y+int(u16(l+10))));
            for (unsigned k = 1; k < 6; ++k)
                if (next.sprite(rig.mouths[k]).height % 4) return false;
            photo = true;
        } else if (role == Role::PhotoEyeLeft || role == Role::PhotoEyeRight) {
            if (next.sprite(u16(l + 2)).height % 4) return false;
            photo = true;
        }
    }
    Sprite plate;
    if (transparent) {
        // A registered photo uses the alpha of its full-canvas base as its silhouette.
        plate=next.sprite(u16(layers+2));
        if (!photo || layers[0]!=unsigned(Role::Fixed) || layers[1]!=AllMoods ||
            s16(layers+4)!=0 || s16(layers+6)!=0 || u16(layers+8)!=width || u16(layers+10)!=height ||
            plate.width!=int(width) || plate.height!=int(height)) return false;
    }
    // Two registered RGB565 planes plus inverse-grid coordinates and weights.
    constexpr unsigned nodes = 33*33;
    const int mouthWidth=std::max(0,mouthRight-mouthLeft),mouthHeight=std::max(0,mouthBottom-mouthTop);
    const auto planes=std::size_t(width)*height*4 + nodes*(sizeof(Displacement)+sizeof(PhotoWeights));
    void* photoStorage = photo ? allocateAvatarStorage(planes+3u*mouthWidth*mouthHeight) : nullptr;
    if (photo && !photoStorage) return false;
    auto background = u16(data + 10);
    end();
    layers_ = layers;
    layerCount_ = count;
    photo_ = photo;
    photoMatte_ = plate.alpha;
    upperFace_=upperFace;upperFaceLayer_=upperFaceLayer;
    rig_ = rig;
    pack_ = next;
    width_ = int(width);
    height_ = int(height);
    background_ = std::uint16_t(background);
    photoStorage_ = photoStorage;
    if (photo_) {
        const unsigned pixels = width*height;
        auto* base = static_cast<std::uint16_t*>(photoStorage_);
        if (photoMatte_) {
            // Compose expression patches in straight color; apply the shared matte once at output.
            for (unsigned i=0;i<pixels;++i) base[i]=std::uint16_t(u16(plate.rgb565le+2*i));
            photoPrefix_=1;
        } else {
            std::fill_n(base,pixels,background_);
        }
        Surface canvas{base,int(width),int(height),int(width)};
        for (; photoPrefix_<count; ++photoPrefix_) {
            const auto* l=layers_+photoPrefix_*LayerBytes;
            Role role=static_cast<Role>(l[0]&0x7f);
            if (l[1]!=AllMoods || (role!=Role::Fixed && role!=Role::Body && role!=Role::Head)) break;
            Layer layer{role,u16(l+2),{float(s16(l+4)),float(s16(l+6)),float(u16(l+8)),float(u16(l+10))},bool(l[0]&128)};
            auto draw=resolve(rig_,layer,Pose{});
            drawSprite(canvas,pack_.sprite(draw.sprite),draw.transform);
        }
        if(upperFace_.data){
            cachePhotoBases();
            if(!photoMatte_)warpWorker_=createPortraitWarpWorker();
        }
        if(mouthWidth && mouthHeight){
            closedLips_={mouthLeft,mouthTop,mouthWidth,mouthHeight,
                reinterpret_cast<std::uint16_t*>(static_cast<std::uint8_t*>(photoStorage_)+planes)};
            cacheClosedLips();
        }
        auto* grid=reinterpret_cast<Displacement*>(base+2*pixels);
        auto* weights=reinterpret_cast<PhotoWeights*>(grid+nodes);
        // Use the pack's registered eyelid locations. A mouth-only character
        // can still nod without guessing where its eyes should be.
        Point eye[2]{};
        bool found[2]{};
        for(unsigned i=0;i<count;++i){
            const auto* l=layers_+i*LayerBytes;
            const Role role=static_cast<Role>(l[0]&127);
            if(role!=Role::PhotoEyeLeft && role!=Role::PhotoEyeRight)continue;
            const int k=role==Role::PhotoEyeRight;
            if(!found[k] || l[1]==unsigned(Mood::Calm)){
                eye[k]={s16(l+4)+.5f*u16(l+8),s16(l+6)+.5f*u16(l+10)};
                found[k]=true;
            }
        }
        const float span=std::fabs(eye[1].x-eye[0].x);
        const float midX=.5f*(eye[0].x+eye[1].x);
        auto oval=[](float x,float y){
            const float a=std::max(0.f,1-x*x-y*y);
            return a*a;
        };
        for(int j=0;j<33;++j)for(int i=0;i<33;++i){
            float x=i/32.f,y=j/32.f;
            // Rigid central head field, with a smooth join at the hair boundary
            // and below the jaw. Neck registration follows the asset's pivot.
            float center=rig_.neckPivot.x/width,neck=rig_.neckPivot.y/height;
            auto& w=weights[j*33+i];
            w={smoothUnit((.51f-std::fabs(x-center))/.20f)*
               smoothUnit((y+.01f)/.09f)*smoothUnit((neck+.15f-y)/.12f),0,0,0};
            if(found[0] && found[1] && span>4){
                for(const auto& e:eye){
                    const float u=(x*(width-1)-e.x)/span, v=(y*(height-1)-e.y)/span;
                    const float outward=e.x<midX?-.23f:.23f;
                    w.brows=std::max(w.brows,oval(u/.48f,(v+.34f)/.32f));
                    w.eyes=std::max(w.eyes,oval(u/.27f,v/.18f));
                    w.cheeks=std::max(w.cheeks,oval((u-outward)/.33f,(v-.40f)/.32f));
                }
            }
        }
    }
    resetPose();
    return true;
}

#ifdef ARDUINO_ARCH_ESP32
bool NiceGfxAvatar::load(fs::FS& filesystem, const char* path) {
    if (!path) return false;
    auto file = filesystem.open(path, "r");
    if (!file || file.isDirectory() || file.size() < HeaderBytes) return false;
    const std::size_t size = file.size();
    auto* bytes = static_cast<std::uint8_t*>(allocateAvatarStorage(size));
    if (!bytes) return false;
    std::size_t done = 0;
    while (done < size) {
        std::size_t n = file.read(bytes + done, std::min<std::size_t>(16384, size - done));
        if (!n || n > size - done) break;
        done += n;
    }
    if (done != size || !load(bytes, size)) {
        std::free(bytes);
        return false;
    }
    ownedBytes_ = bytes;
    return true;
}
#endif

// Take the neutral mouth from its registered photograph once, including neutral-only art.
// A shared plate covers the union of the differently positioned yawn, kiss and smile.
void NiceGfxAvatar::cacheClosedLips(){
    auto& t=closedLips_;
    auto* mask=reinterpret_cast<std::uint8_t*>(t.data+t.w*t.h);
    std::memset(mask,0,t.w*t.h);
    const auto* base=static_cast<const std::uint16_t*>(photoStorage_);
    for(int y=0;y<t.h;y++)std::memcpy(t.data+y*t.w,base+(t.y+y)*width_+t.x,t.w*2);
    bool found=false;
    for(unsigned i=photoPrefix_;i<layerCount_;++i){
        const auto* l=layers_+i*LayerBytes;
        auto role=static_cast<Role>(l[0]&127);
        int x=s16(l+4),y=s16(l+6),w=u16(l+8),h=u16(l+10);
        const bool neutral=l[1]==AllMoods || l[1]==unsigned(Mood::Calm);
        Layer layer{role,u16(l+2),{float(x),float(y),float(w),float(h)},bool(l[0]&128)};
        const auto draw=resolve(rig_,layer,Pose{});
        Matrix m=draw.transform;
        if(role==Role::PhotoMouth){
            if(!found || neutral){speechPlacement_=m;found=true;}
            for(int py=std::max(t.y,y);py<std::min(t.y+t.h,y+h);++py){
                for(int px=std::max(t.x,x);px<std::min(t.x+t.w,x+w);++px){
                    const float edgeX=std::min(px-x+.5f,x+w-px-.5f)/w;
                    const float edgeY=std::min(py-y+.5f,y+h-py-.5f)/h;
                    float a=std::min(1.f,8.f*std::min(edgeX,edgeY));
                    auto& alpha=mask[(py-t.y)*t.w+px-t.x];
                    alpha=std::max(alpha,std::uint8_t(255*a*a*(3-2*a)+.5f));
                }
            }
        }else if(neutral && role!=Role::PhotoEyeLeft && role!=Role::PhotoEyeRight){
            m.x-=t.x;m.y-=t.y;
            drawSprite({t.data,t.w,t.h,t.w},pack_.sprite(draw.sprite),m);
        }
    }
}
void NiceGfxAvatar::cachePhotoBases(){
    // Cache only the registered static rectangle each mood contributes.
    // Reusing these rectangles avoids drawing two complete portraits at every handoff.
    std::size_t total=0;
    for(unsigned m=0;m<unsigned(Mood::Count);++m){
        int left=width_,top=height_,right=0,bottom=0;
        for(unsigned i=photoPrefix_;i<upperFaceLayer_;++i){
            const auto* l=layers_+i*LayerBytes;
            if(l[1]!=m && l[1]!=AllMoods)continue;
            const Role r=static_cast<Role>(l[0]&127);
            if(r!=Role::Head && r!=Role::Body && r!=Role::Fixed)return;
            int x=s16(l+4),y=s16(l+6);
            left=std::min(left,std::max(0,x));top=std::min(top,std::max(0,y));
            right=std::max(right,std::min(width_,x+int(u16(l+8))));
            bottom=std::max(bottom,std::min(height_,y+int(u16(l+10))));
        }
        auto& t=photoTiles_[m];
        t={left,top,std::max(0,right-left),std::max(0,bottom-top),nullptr};
        total+=std::size_t(t.w)*t.h;
    }
    if(!total || !(tileStorage_=allocateAvatarStorage(total*sizeof(std::uint16_t))))return;
    const auto* base=static_cast<const std::uint16_t*>(photoStorage_);
    auto* next=static_cast<std::uint16_t*>(tileStorage_);
    for(unsigned m=0;m<unsigned(Mood::Count);++m){
        auto& t=photoTiles_[m];if(!t.w || !t.h)continue;
        t.data=next;next+=t.w*t.h;
        for(int y=0;y<t.h;y++)std::memcpy(t.data+y*t.w,base+(t.y+y)*width_+t.x,t.w*2);
        for(unsigned i=photoPrefix_;i<upperFaceLayer_;++i){
            const auto* l=layers_+i*LayerBytes;
            if(l[1]!=m && l[1]!=AllMoods)continue;
            Layer layer{static_cast<Role>(l[0]&127),u16(l+2),{float(s16(l+4)),float(s16(l+6)),float(u16(l+8)),float(u16(l+10))},bool(l[0]&128)};
            auto d=resolve(rig_,layer,Pose{});d.transform.x-=t.x;d.transform.y-=t.y;
            drawSprite({t.data,t.w,t.h,t.w},pack_.sprite(d.sprite),d.transform);
        }
    }
}
#if defined(__GNUC__) && !defined(__clang__)
__attribute__((optimize("O3")))
#endif
void NiceGfxAvatar::paintPhotoBase(Surface dst,const float* weights) const{
    const auto* base=static_cast<const std::uint16_t*>(photoStorage_);
    int x0=width_,x1=0,y0=height_,y1=0;
    float sum=0;
    for(unsigned m=0;m<unsigned(Mood::Count);m++){
        const float w=weights[m];if(w<1.f/255)continue;
        const auto& t=photoTiles_[m];
        if(t.data){
            x0=std::min(x0,t.x);x1=std::max(x1,t.x+t.w);
            y0=std::min(y0,t.y);y1=std::max(y1,t.y+t.h);
        }
        if(sum==0){
            if(t.data)for(int y=0;y<t.h;y++)
                std::memcpy(dst.pixels+(t.y+y)*dst.stride+t.x,t.data+y*t.w,t.w*2);
        }else{
            unsigned b=std::min(256u,unsigned(w/(sum+w)*256+.5f)),a=256-b;
            for(int y=y0;y<y1;y++){
                const auto* bg=base+y*width_;
                auto* row=dst.pixels+y*dst.stride;
                const bool in=t.data && y>=t.y && y<t.y+t.h;
                auto span=[&](int begin,int end,const std::uint16_t* from){
                    for(int x=begin;x<end;x++,from++){
                        unsigned old=row[x],next=*from;
                        if(old==next)continue;
                        unsigned r=((old>>11)*a+(next>>11)*b+128)>>8;
                        unsigned g=(((old>>5)&63)*a+((next>>5)&63)*b+128)>>8;
                        unsigned blue=((old&31)*a+(next&31)*b+128)>>8;
                        row[x]=std::uint16_t((r<<11)|(g<<5)|blue);
                    }
                };
                if(in){
                    span(x0,t.x,bg+x0);
                    span(t.x,t.x+t.w,t.data+(y-t.y)*t.w);
                    span(t.x+t.w,x1,bg+t.x+t.w);
                }else span(x0,x1,bg+x0);
            }
        }
        sum+=w;
    }
}
bool NiceGfxAvatar::draw(Surface target, const Pose& pose, std::uint8_t* rgba) {
    return draw(target,pose,rgba,nullptr);
}
bool NiceGfxAvatar::draw(Surface target, const Pose& pose, std::uint8_t* rgba,const PhotoGesture* gesture) {
    if (renderer_) {
        if (!target.pixels || target.width <= 0 || target.height <= 0 ||
            target.stride < target.width || !renderer_->render(target, pose)) return false;
        expandRgba(target, rgba);
        return true;
    }
    if (!width_ || !target.pixels || target.width<=0 || target.height<=0 ||
        target.stride<target.width) return false;
    if (!photoMatte_ && (target.width!=width_ || target.height!=height_)) return false;
    Surface output=target;
    Pose registered;
    const Pose* geometry=&pose;
    if(photo_){
        registered=pose;
        registered.lean=registered.nod=registered.breath=registered.gaze=0;
        geometry=&registered;
        const auto pixels=std::size_t(width_)*height_;
        auto* base=static_cast<std::uint16_t*>(photoStorage_);
        target={base+pixels,width_,height_,width_};
        std::memcpy(target.pixels,base,pixels*sizeof(*base));
        if(tileStorage_)paintPhotoBase(target,pose.eyeWeights);
    } else {
        for (int y = 0; y < height_; ++y)
            std::fill_n(target.pixels + std::size_t(y) * target.stride, width_, background_);
    }
    for (unsigned i = tileStorage_?upperFaceLayer_:(photo_?photoPrefix_:0); i < layerCount_; ++i) {
        if(photo_ && i==upperFaceLayer_)upperFace_.draw(target,pose.eyeWeights);
        const auto* l = layers_ + i * LayerBytes;
        float opacity = l[1] == AllMoods ? 1.f : pose.eyeWeights[l[1]];
        if (opacity < 1.f / 255) continue;
        // Adjacent moods often reference the same photographic blink strip.
        // Composite that exposure once, so its coverage stays constant at a handoff.
        const auto role=static_cast<Role>(l[0]&127);
        if (photo_ && opacity<1.f && l[1]!=AllMoods &&
            (role==Role::PhotoEyeLeft || role==Role::PhotoEyeRight)) {
            static_assert(unsigned(Mood::Count)<=32);
            unsigned seen=1u<<l[1];
            while(i+1<layerCount_) {
                const auto* next=layers_+(i+1)*LayerBytes;
                if(next[0]!=l[0] || next[1]==AllMoods || (seen&(1u<<next[1])) ||
                   std::memcmp(l+2,next+2,LayerBytes-2)!=0)break;
                seen|=1u<<next[1];
                opacity+=pose.eyeWeights[next[1]];
                ++i;
            }
        }
        Layer layer{static_cast<Role>(l[0] & 0x7f), u16(l + 2),
                    {float(s16(l + 4)), float(s16(l + 6)), float(u16(l + 8)), float(u16(l + 10))},
                    bool(l[0] & 0x80)};
        auto draw = resolve(rig_, layer, *geometry);
        if (layer.role == Role::PhotoMouth) {
            const unsigned k = static_cast<unsigned>(pose.shape);
            if ((!closedLips_.data || pose.speechMouth<=0) && k > 0 && k < 6)
                drawPhotoStrip(target, pack_.sprite(rig_.mouths[k]), draw.transform, pose.open, opacity);
        } else if (layer.role==Role::Mouth && pose.shape==Viseme::Rest && draw.sprite!=rig_.mouths[0] && pose.speechMouth>0) {
            drawSpriteOpacity(target,pack_.sprite(rig_.mouths[0]),draw.transform,opacity);
            drawSpriteOpacity(target,pack_.sprite(draw.sprite),draw.transform,opacity*(1-pose.speechMouth));
        } else if (layer.role == Role::PhotoEyeLeft || layer.role == Role::PhotoEyeRight) {
            const float lid = layer.role == Role::PhotoEyeLeft ? pose.face.leftLid : pose.face.rightLid;
            const bool left = layer.role == Role::PhotoEyeLeft;
            const float wink = pose.eyeWeights[unsigned(left ? Mood::Winking : Mood::Silly)];
            const float smile = pose.eyeWeights[unsigned(Mood::Laughing)] +
                                pose.eyeWeights[unsigned(Mood::Funny)] + pose.eyeWeights[unsigned(Mood::Happy)];
            // Smile exposures contain their own raised lower eyelid. Explicit
            // winks can still close one eye all the way during a mood transition.
            const float held = std::clamp(lid * (.48f + .52f*wink) * (1.f - .94f*smile), 0.f, 1.f);
            drawPhotoStrip(target, pack_.sprite(layer.sprite), draw.transform,
                          held + (1.f - held) * pose.blink, opacity);
        } else {
            drawSpriteOpacity(target, pack_.sprite(draw.sprite), draw.transform, opacity);
        }
    }
    if(photo_){
        if(gesture)shiftIrises(target,*gesture,pose.eyeWeights[unsigned(Mood::Calm)]*(1.f-pose.blink));
        if(closedLips_.data && pose.speechMouth>0){
            const auto& t=closedLips_;
            const auto* rgb=reinterpret_cast<const std::uint8_t*>(t.data);
            Sprite closed{t.w,t.h,rgb,rgb+2*t.w*t.h};
            drawSpriteOpacity(target,closed,{float(t.w),0,0,float(t.h),float(t.x),float(t.y)},pose.speechMouth);
            const unsigned k=unsigned(pose.shape), prior=unsigned(pose.previousShape);
            const bool registered=lipProfile_ && drawRegisteredLips(target,speechPlacement_,pack_,rig_,*lipProfile_,pose);
            if(!registered && prior>0 && prior<6 && pose.shapeMix<1.f && prior!=k)
                drawPhotoStrip(target,pack_.sprite(rig_.mouths[prior]),speechPlacement_,pose.open,pose.speechMouth*(1.f-pose.shapeMix));
            if(!registered && k>0 && k<6)drawPhotoStrip(target,pack_.sprite(rig_.mouths[k]),speechPlacement_,pose.open,pose.speechMouth*pose.shapeMix);
        }
        const auto pixels=std::size_t(width_)*height_;
        auto* grid=reinterpret_cast<Displacement*>(target.pixels+pixels);
        const auto* weights=reinterpret_cast<const PhotoWeights*>(grid+33*33);
        // Apply one inverse rigid transform after composing all facial features.
        // There is no independently scaled eye, cheek, nose or lip carrier.
        const float angle=std::clamp(pose.lean*.60f,-.018f,.018f)+(gesture?gesture->roll:0.f);
        const float dx=pose.lean*.8f+(gesture?gesture->x:0.f);
        const float dy=pose.nod*.27f-pose.breath*.38f+(gesture?gesture->y:0.f);
        const float unit=width_/256.f;
        const float lift=std::clamp(pose.speechLift,0.f,1.f);
        const float brow=unit*(lift*(1.23f+.20f*std::clamp(pose.nod,-1.f,1.f))+1.8f*pose.browShift);
        const float cheek=unit*lift*(.63f+.12f*std::clamp(pose.breath,-1.f,1.f));
        const float glance=unit*(1.9f*pose.eyeGlance+lift*.22f*std::clamp(pose.gaze,-1.f,1.f));
        const bool still=!gesture && angle==0 && dx==0 && dy==0 && lift==0 && brow==0 && glance==0;
        if(still && !photoMatte_){
            for(int y=0;y<height_;++y)
                std::memcpy(output.pixels+std::size_t(y)*output.stride,target.pixels+std::size_t(y)*width_,width_*2);
            expandRgba(output,rgba);
        }else{
            const float c=std::cos(angle),s=std::sin(angle);
            const float pitch=gesture?std::clamp(gesture->pitchRadians,-.14f,.14f):0.f;
            const float secPitch=1.f/std::cos(pitch),tanPitch=std::sin(pitch)*secPitch;
            const float yaw=gesture?std::clamp(gesture->yawRadians,-.15f,.15f):0.f;
            const float cosYaw=std::cos(yaw),sinYaw=std::sin(yaw);
            const float secYaw=1.f/cosYaw,tanYaw=sinYaw*secYaw;
            const float invEarSpan=gesture && gesture->earHalfSpan>0 ? 1.f/gesture->earHalfSpan : 0.f;
            for(int j=0;j<33;++j){
                const float y=j*(height_-1)/32.f-rig_.neckPivot.y;
                const float fromEar=y+.295f*height_;
                const float faceRow=smoothUnit((1.48f-std::fabs(fromEar)*invEarSpan)/.76f);
                const float midFace=std::clamp((.31f-std::fabs(fromEar/height_-.012f))/.18f,0.f,1.f);
                const float noseHeight=(fromEar/height_-.083f)/.072f;
                const float noseRow=std::max(0.f,1.f-noseHeight*noseHeight);
                const float neck=std::clamp((y/height_+.08f)/.24f,0.f,1.f);
                const float torso=neck*neck*(3.f-2.f*neck);
                const float shoulder=torso*std::clamp((height_-1-(y+rig_.neckPivot.y))/(height_*.18f),0.f,1.f);
                const float underLip=(y/height_+.046f)/.064f;
                const float chin=std::max(0.f,1.f-underLip*underLip);
                for(int i=0;i<33;++i){
                    const float x=i*(width_-1)/32.f-rig_.neckPivot.x;
                    const int k=j*33+i;
                    const auto& w=weights[k];
                    const float head=gesture?1.f-torso:w.head;
                    grid[k]={head*((c-1)*x+s*y-c*dx-s*dy)-w.eyes*glance,
                             head*(-s*x+(c-1)*y+s*dx-c*dy)+w.brows*brow+w.eyes*unit*lift*.28f+w.cheeks*cheek};
                    if(gesture){
                        const float lateral=x/(width_*.165f);
                        const float jaw=chin*chin*std::max(0.f,1.f-lateral*lateral);
                        // Both lenses sit on the same depth plane. Taper the turn
                        // out towards the ears, hairline and collar.
                        const float faceX=std::clamp((.36f-std::fabs(x)/width_)/.12f,0.f,1.f);
                        const float faceY=std::clamp((.38f-std::fabs(y/height_+.24f))/.14f,0.f,1.f);
                        grid[k].x-=shoulder*gesture->shoulderX+faceX*faceY*gesture->turnDepth;
                        // Use the common frontal plane across both rims, then add
                        // a smooth nose relief below the bridge. Near the sides,
                        // depth falls away from the cheeks towards the ears.
                        const float noseWidth=x/(.070f*width_);
                        const float nose=noseRow*std::max(0.f,1.f-noseWidth*noseWidth);
                        // The frontal surface meets the ear axis at the temples
                        // and recedes towards the crown and the base of the neck.
                        const float temple=smoothUnit((1.f-std::fabs(x)*invEarSpan)/.22f);
                        const float depth=height_*(.014f+faceX*(.023f+.068f*midFace)+.036f*nose*nose);
                        const float yawDepth=faceRow*temple*depth;
                        // Invert an orthographic yaw followed by pitch. Sample the
                        // composed face once, with a smooth transition at the neck.
                        const float flatX=c*(x-dx)+s*(y-dy);
                        const float flatY=fromEar-s*(x-dx)+(c-1.f)*y-c*dy;
                        const float srcX=flatX*secYaw-yawDepth*tanYaw;
                        grid[k].x+=head*(srcX-flatX);
                        grid[k].y+=head*((secPitch-1.f)*flatY+tanPitch*(sinYaw*srcX-cosYaw*depth));
                        grid[k].y+=shoulder*gesture->shoulderLift+head*y*gesture->pitchScale-jaw*gesture->jawDrop;
                    }
                }
            }
            if(photoMatte_){
                for(std::size_t i=0;i<pixels;++i){
                    const unsigned a=photoMatte_[i];
                    if(a==255)continue;
                    const unsigned rgb=target.pixels[i];
                    const unsigned r=((rgb>>11)*a+127)/255;
                    const unsigned g=(((rgb>>5)&63)*a+127)/255;
                    const unsigned b=((rgb&31)*a+127)/255;
                    target.pixels[i]=std::uint16_t((r<<11)|(g<<5)|b);
                }
                compositePortrait(output,target,photoMatte_,grid,photoBackdrop_);
                expandRgba(output,rgba);
            }else if(rgba || !warpSplit(warpWorker_,output,target.pixels,width_,grid))
                warpRgb565(output,target.pixels,width_,grid,33,33,rgba);
        }
    }else expandRgba(output,rgba);
    return true;
}
}

