#pragma once
#include <NiceGfxAvatar.h>
#include <algorithm>
#include <cstring>
#include <esp_heap_caps.h>

// At this height a 360-pixel-wide viewport uses exactly the same camera scale
// as the full landscape frame. The margins are static on both scene buffers.
class BodyScene {
public:
    static constexpr int Width=640, Height=384, ActorWidth=360, Left=(Width-ActorWidth)/2;
    void begin(){
        std::fill_n(background_,Width,uint16_t(0xe75f));
        scratch_=static_cast<uint16_t*>(heap_caps_malloc(ActorWidth*Height*sizeof(uint16_t),
                                                         MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT));
    }
    void draw(nice_gfx_avatar::NiceGfxAvatar& avatar,uint16_t* pixels){
        if(pixels!=buffers_[0] && pixels!=buffers_[1]){
            for(int y=0;y<Height;++y)std::memcpy(pixels+y*Width,background_,sizeof background_);
            buffers_[buffers_[0]?1:0]=pixels;
        }
        const int stride=scratch_?ActorWidth:Width;
        auto* canvas=scratch_?scratch_:pixels+Left;
        for(int y=0;y<Height;++y)std::memcpy(canvas+y*stride,background_,ActorWidth*sizeof(uint16_t));
        avatar.draw({canvas,ActorWidth,Height,stride});
        if(scratch_)for(int y=0;y<Height;++y)
            std::memcpy(pixels+y*Width+Left,canvas+y*ActorWidth,ActorWidth*sizeof(uint16_t));
    }
    ~BodyScene(){heap_caps_free(scratch_);}
    BodyScene()=default;
    BodyScene(const BodyScene&)=delete;
    BodyScene& operator=(const BodyScene&)=delete;
private:
    uint16_t* scratch_=nullptr;
    uint16_t* buffers_[2]{};
    uint16_t background_[Width]{};
};
