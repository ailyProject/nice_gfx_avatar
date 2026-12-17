#include "warp.h"
#include "sample565.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#ifdef ARDUINO_ARCH_ESP32
#include <sdkconfig.h>
#endif
#if defined(CONFIG_IDF_TARGET_ESP32P4) && !CONFIG_FREERTOS_UNICORE
#include <new>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/semphr.h>
#endif
#if defined(CONFIG_IDF_TARGET_ESP32P4) || defined(ARDUINO_ARCH_ESP32)
#include "warp_fixed.h"
#endif
namespace nice_gfx_avatar {
#if defined(CONFIG_IDF_TARGET_ESP32P4) && !CONFIG_FREERTOS_UNICORE
struct PortraitWarpWorker {
    TaskHandle_t task=nullptr;
    SemaphoreHandle_t done=nullptr;
    Surface out{};
    Surface portrait{};
    const std::uint8_t* alpha=nullptr;
    int backdrop=-1;
    const std::uint16_t* source=nullptr;
    const Displacement* nodes=nullptr;
    int stride=0,core=0;
    bool ok=false;
};
PortraitWarpWorker* createPortraitWarpWorker(){
    auto* w=new(std::nothrow) PortraitWarpWorker;
    if(!w)return nullptr;
    w->done=xSemaphoreCreateBinary();w->core=1-xPortGetCoreID();
    auto run=[](void* p){
        auto* job=static_cast<PortraitWarpWorker*>(p);
        for(;;){
            ulTaskNotifyTake(pdTRUE,portMAX_DELAY);
            if(job->alpha)
                compositePortraitRows(job->out,job->portrait,job->alpha,job->nodes,job->backdrop,job->out.height/2,job->out.height);
            else job->ok=warpPortraitGrid(job->out,job->source,job->stride,job->nodes,job->out.height/2,job->out.height);
            xSemaphoreGive(job->done);
        }
    };
    if(!w->done || xTaskCreatePinnedToCore(run,"avatar-warp",4096,w,2,&w->task,w->core)!=pdPASS){
        if(w->done)vSemaphoreDelete(w->done);
        delete w;return nullptr;
    }
    return w;
}
void destroyPortraitWarpWorker(PortraitWarpWorker* w){
    if(w){vTaskDelete(w->task);vSemaphoreDelete(w->done);delete w;}
}
bool warpSplit(PortraitWarpWorker* w,Surface dst,const std::uint16_t* source,int stride,const Displacement* grid){
    if(!w || xPortGetCoreID()==w->core)return false;
    w->out=dst;w->source=source;w->stride=stride;w->nodes=grid;w->alpha=nullptr;
    xTaskNotifyGive(w->task);
    const bool ok=warpPortraitGrid(dst,source,stride,grid,0,dst.height/2);
    xSemaphoreTake(w->done,portMAX_DELAY);
    return ok && w->ok;
}
#else
PortraitWarpWorker* createPortraitWarpWorker(){return nullptr;}
void destroyPortraitWarpWorker(PortraitWarpWorker*){}
bool warpSplit(PortraitWarpWorker*,Surface,const std::uint16_t*,int,const Displacement*){return false;}
#endif
void compositePortrait(Surface dst,Surface source,const std::uint8_t* alpha,const Displacement* grid,
                       int backdrop,PortraitWarpWorker* worker){
#if defined(CONFIG_IDF_TARGET_ESP32P4) && !CONFIG_FREERTOS_UNICORE
    if(worker && dst.height>=64 && xPortGetCoreID()!=worker->core){
        // A premultiplied portrait over black needs only its color plane.
        // Inspect the visible rectangle so transparent rendering on any
        // other background continues to sample both color and coverage.
        if(dst.width==source.width && dst.height==source.height){
            bool black=backdrop==0;
            if(backdrop<0){
                black=true;
                for(int y=0;y<dst.height && black;++y){
                    const auto* row=dst.pixels+size_t(y)*dst.stride;
                    black=std::all_of(row,row+dst.width,[](uint16_t value){return value==0;});
                }
            }
            if(black)backdrop=0;
        }
        worker->out=dst;worker->portrait=source;worker->alpha=alpha;worker->nodes=grid;worker->backdrop=backdrop;
        xTaskNotifyGive(worker->task);
        compositePortraitRows(dst,source,alpha,grid,backdrop,0,dst.height/2);
        xSemaphoreTake(worker->done,portMAX_DELAY);
        return;
    }
#else
    (void)worker;
#endif
    compositePortraitRows(dst,source,alpha,grid,backdrop,0,dst.height);
}
void warpRgb565(Surface out,const std::uint16_t* src,int stride,const Displacement* grid,int cols,int rows){
    warpRgb565(out,src,stride,grid,cols,rows,nullptr);
}
void warpRgb565(Surface out,const std::uint16_t* src,int stride,const Displacement* grid,int cols,int rows,std::uint8_t* rgba){
    if(!out.pixels||!src||!grid||cols<2||rows<2||out.width<2||out.height<2||
       out.stride<out.width||stride<out.width)return;
    const int w=out.width,h=out.height;
#if defined(CONFIG_IDF_TARGET_ESP32P4) || defined(ARDUINO_ARCH_ESP32)
    if(!rgba && cols==33 && rows==33 && warpPortraitGrid(out,src,stride,grid))return;
#endif
    const float cellW=float(w-1)/(cols-1);
    for(int y=0;y<h;++y){
        float gy=y*float(rows-1)/(h-1);
        int j=std::min(int(gy),rows-2);
        float fy=gy-j;
        auto* row=out.pixels+std::size_t(y)*out.stride;
        const Displacement* upper=grid+j*cols;
        const Displacement* lower=upper+cols;
        Displacement left{upper[0].x+(lower[0].x-upper[0].x)*fy,upper[0].y+(lower[0].y-upper[0].y)*fy};
        int x=0;
        for(int i=0;i<cols-1;++i){
            Displacement right{upper[i+1].x+(lower[i+1].x-upper[i+1].x)*fy,
                               upper[i+1].y+(lower[i+1].y-upper[i+1].y)*fy};
            int end=i==cols-2?w:std::min(w,int(std::ceil((i+1)*cellW)));
            float du=(right.x-left.x)/cellW,dv=(right.y-left.y)/cellW;
            float u=x+left.x+(x-i*cellW)*du,v=y+left.y+(x-i*cellW)*dv;
#if defined(CONFIG_IDF_TARGET_ESP32P4) || defined(ARDUINO_ARCH_ESP32)
            if(!rgba && w<=4096 && h<=4096 && std::fabs(left.x)<4096 && std::fabs(left.y)<4096 &&
               std::fabs(right.x)<4096 && std::fabs(right.y)<4096 && cellW>=1){
                if(left.x==0 && left.y==0 && right.x==0 && right.y==0){
                    std::memcpy(row+x,src+std::size_t(y)*stride+x,(end-x)*sizeof(*row));
                    x=end;
                }else{
                    constexpr int one=4096;
                    int su=std::lround(u*one),sv=std::lround(v*one);
                    int incU=std::lround((1+du)*one),incV=std::lround(dv*one);
                    for(;x<end;++x,su+=incU,sv+=incV){
                        int sx=std::clamp(su,0,(w-1)*one),sy=std::clamp(sv,0,(h-1)*one);
                        int ix=sx>>12,iy=sy>>12,jx=std::min(ix+1,w-1);
                        const auto* a=src+std::size_t(iy)*stride;
                        const auto* b=iy+1<h?a+stride:a;
                        unsigned fx=((sx&4095)+8)>>4,fy=((sy&4095)+8)>>4;
                        row[x]=filter565(a[ix],a[jx],b[ix],b[jx],fx,fy).rgb565();
                    }
                }
                left=right;continue;
            }
#endif
            for(;x<end;++x,u+=1+du,v+=dv){
                float sx=std::clamp(u,0.f,float(w-1)),sy=std::clamp(v,0.f,float(h-1));
                int ix=int(sx),iy=int(sy),ix2=std::min(ix+1,w-1),iy2=std::min(iy+1,h-1);
                unsigned fx=unsigned((sx-ix)*256+.5f),f=unsigned((sy-iy)*256+.5f);
                auto* a=src+std::size_t(iy)*stride;
                auto* b=src+std::size_t(iy2)*stride;
                const auto color=filter565(a[ix],a[ix2],b[ix],b[ix2],fx,f);
                row[x]=color.rgb565();
                if(rgba)color.rgba8(rgba+4*(std::size_t(y)*w+x));
            }
            left=right;
        }
    }
}
}

