#pragma once
#include <Arduino.h>
#include <atomic>
#include <cstdarg>
#include <esp_heap_caps.h>

namespace telemetry {
constexpr int shotWidth=400,shotHeight=240;
struct Message { int scene;char line[176]; };
inline QueueHandle_t queue=nullptr;
inline uint16_t* snapshot=nullptr;
inline std::atomic<bool> occupied{false};

inline void transmit(void*){
    Message msg{};
    for(;;){
        xQueueReceive(queue,&msg,portMAX_DELAY);
        if(msg.scene==0){Serial.print(msg.line);continue;}
        Serial.printf("RGB565LE %d %d scene=%d\n",shotWidth,shotHeight,msg.scene);
        Serial.write(reinterpret_cast<const uint8_t*>(snapshot),shotWidth*shotHeight*2);
        Serial.println("\nFRAME_END");occupied=false;
    }
}
inline void begin(){
    queue=xQueueCreate(16,sizeof(Message));
    if(queue && xTaskCreatePinnedToCore(transmit,"avatar-uart",3072,nullptr,1,nullptr,0)==pdPASS)
        snapshot=(uint16_t*)heap_caps_malloc(shotWidth*shotHeight*2,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    else {if(queue)vQueueDelete(queue);queue=nullptr;}
}
inline void print(const char* format,...){
    Message msg{};va_list args;va_start(args,format);
    vsnprintf(msg.line,sizeof msg.line,format,args);va_end(args);
    if(queue)xQueueSend(queue,&msg,0);else Serial.print(msg.line);
}
inline void capture(const uint16_t* pixels,int stride,int scene){
    if(!snapshot || occupied.exchange(true)){print("FRAME_BUSY\n");return;}
    for(int y=0;y<shotHeight;y++){
        const uint16_t* row=pixels+2*y*stride;
        for(int x=0;x<shotWidth;x++)snapshot[y*shotWidth+x]=row[2*x];
    }
    Message msg{};msg.scene=scene;
    if(xQueueSend(queue,&msg,0)!=pdTRUE)occupied=false;
}
}
