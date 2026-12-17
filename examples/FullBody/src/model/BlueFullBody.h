#pragma once
#include <NiceGfxAvatar.h>
#include "fullbody/performer.h"
#include "fullbody/performer.ipp"
#include "fullbody/renderer.ipp"
#include <new>
#if defined(CONFIG_IDF_TARGET_ESP32P4) && !CONFIG_FREERTOS_UNICORE
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include <esp_heap_caps.h>
#endif

namespace nice_gfx_avatar {
namespace fullbody {
class Renderer final : public AvatarRenderer, public Performer {
public:
    explicit Renderer(int background) : background_(background) {
#if defined(CONFIG_IDF_TARGET_ESP32P4) && !CONFIG_FREERTOS_UNICORE
        prepareMeshSamples();
        workerCore_=1-xPortGetCoreID();
        done_=xSemaphoreCreateBinary();
        if(done_ && xTaskCreatePinnedToCore(renderLowerBand,"avatar-body",8192,this,2,&worker_,workerCore_)!=pdPASS){
            vSemaphoreDelete(done_);done_=nullptr;worker_=nullptr;
        }
#endif
    }
    ~Renderer() override {
#if defined(CONFIG_IDF_TARGET_ESP32P4) && !CONFIG_FREERTOS_UNICORE
        if(worker_)vTaskDelete(worker_);
        if(done_)vSemaphoreDelete(done_);
        heap_caps_free(samples_);
#endif
    }
    void setMood(Mood mood) override { setExpression(moodKey(mood)); }
    void advance(float dt, const Speech& speech) override {
        setSpeech(speech);
        update(dt);
    }
    bool render(nice_gfx_avatar::Surface target, const nice_gfx_avatar::Pose&) override {
        if (background_ >= 0) {
            for (int y = 0; y < target.height; ++y)
                std::fill_n(target.pixels + y * target.stride, target.width, std::uint16_t(background_));
        }
        Surface surface{target.pixels,target.width,target.height,target.stride};
#if defined(CONFIG_IDF_TARGET_ESP32P4) && !CONFIG_FREERTOS_UNICORE
        if(worker_ && surface.height>=192 && xPortGetCoreID()!=workerCore_){
            lower_=surface;
            lower_.firstRow=surface.height*5/8;
            surface.endRow=lower_.firstRow;
            xTaskNotifyGive(worker_);
            const bool ok=draw(surface);
            xSemaphoreTake(done_,portMAX_DELAY);
            return ok && lowerOk_;
        }
#endif
        return draw(surface);
    }
private:
    int background_;
#if defined(CONFIG_IDF_TARGET_ESP32P4) && !CONFIG_FREERTOS_UNICORE
    uint32_t* samples_=nullptr;
    void prepareMeshSamples(){
        using namespace render_detail;
        const Texture layers[]={{backHairW,backHairH,backHairColor,backHairAlpha},{tailW,tailH,tailColor,tailAlpha},
                                {rightLegW,rightLegH,rightLegColor,rightLegAlpha},{bodyW,bodyH,bodyColor,bodyAlpha},
                                {leftW,leftH,leftColor,leftAlpha},{rightW,rightH,rightColor,rightAlpha},
                                {leftW,leftH,leftColor,leftSleeve},{rightW,rightH,rightColor,rightSleeve}};
        size_t count=0;
        for(const auto& layer:layers)count+=layer.w*layer.h;
        samples_=static_cast<uint32_t*>(heap_caps_malloc(count*sizeof(uint32_t),MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT));
        if(!samples_)return;
        auto* dest=samples_;
        for(unsigned layer=0;layer<sizeof(layers)/sizeof(layers[0]);++layer){
            const auto& t=layers[layer];
            meshSamples_[layer]=dest;
            for(int y=0;y<t.h;++y)for(int x=0;x<t.w;++x){
                unsigned all=255,any=0;
                for(int cy=std::max(0,y-1);cy<=std::min(y+1,t.h-1);++cy)
                    for(int cx=std::max(0,x-1);cx<=std::min(x+1,t.w-1);++cx){
                        const unsigned a=t.alpha[cy*t.w+cx];all&=a;any|=a;
                    }
                const int k=y*t.w+x;
                uint32_t kind=any==0?Clear:all==255?Solid:Mixed;
                // Hair and body share the same projected grid. Keep a two-
                // texel guard and leave the final, differently sized column alone.
                if(layer==0 && kind!=Clear && x>=2 && x<(backHairW/spanWidth)*spanWidth-2){
                    const int by=y+backHairY;
                    bool hidden=true;
                    for(int j=by-2;j<=by+2 && hidden;++j)
                        for(int i=x-2;i<=x+2;++i)if(bodyAlpha[j*bodyW+i]!=255){hidden=false;break;}
                    if(hidden)kind=Clear;
                }
                *dest++=t.color[k]|(uint32_t(t.alpha[k])<<16)|(kind<<24);
            }
        }
    }
    // Both bands share the camera and read the same pose until render returns.
    TaskHandle_t worker_=nullptr;
    SemaphoreHandle_t done_=nullptr;
    Surface lower_{};
    int workerCore_=0;
    bool lowerOk_=false;
    static void renderLowerBand(void* context){
        auto& renderer=*static_cast<Renderer*>(context);
        for(;;){
            ulTaskNotifyTake(pdTRUE,portMAX_DELAY);
            renderer.lowerOk_=renderer.draw(renderer.lower_);
            xSemaphoreGive(renderer.done_);
        }
    }
#endif
};

inline bool load(NiceGfxAvatar& avatar, int background) {
    return avatar.loadRenderer(std::unique_ptr<Renderer>(new(std::nothrow) Renderer(background)), 360, 412);
}
}
inline constexpr AvatarModel BlueFullBody{fullbody::load};

namespace fullbody {
inline Performer* performer(NiceGfxAvatar& avatar) {
    return static_cast<Renderer*>(avatar.renderer(BlueFullBody));
}
}
}
