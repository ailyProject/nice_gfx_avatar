#pragma once
#include <Arduino.h>
#include <atomic>
#include <algorithm>
#include <driver/i2c_master.h>
#include <driver/i2s_std.h>
#include <NiceGfxAvatar.h>
#include <mp3dec.h>
#include "src/KorvoAudioCodec.h"
#include <esp32-hal-i2c.h>
#include "assets.h"
#include <../examples/shared/BlueVoiceClips.h>
#include "telemetry.h"

namespace playback {
using nice_gfx_avatar::Speech;
using nice_gfx_avatar::Voice;
constexpr int block=256,descriptors=3,ringSize=16;
static game_audio::Codec codec;
static std::atomic<int> activeClip{-1};
static std::atomic<unsigned> voicedBlocks{0}, ioErrors{0};
struct BlockInfo { Speech speech{}; unsigned seq=~0u; };
static BlockInfo ahead[ringSize];
static portMUX_TYPE lock=portMUX_INITIALIZER_UNLOCKED;
static std::atomic<unsigned> completed{0};
static std::atomic<bool> running{false};
static std::atomic<int> requested{-1};
static i2s_chan_handle_t tx;
static Voice voice;
inline Speech current(){
    unsigned seq=completed.load();
    portENTER_CRITICAL(&lock);
    const auto info=ahead[seq%ringSize];
    portEXIT_CRITICAL(&lock);
    return info.seq==seq && running.load()?info.speech:Speech{};
}
static bool IRAM_ATTR sent(i2s_chan_handle_t,i2s_event_data_t*,void*){
    if(running.load(std::memory_order_relaxed))completed.fetch_add(1,std::memory_order_relaxed);
    return false;
}
inline void pump(void*) {
    unsigned seq=0,id=0; bool draining=false; unsigned endSeq=0;
    unsigned char* input=nullptr;
    int remaining=0, available=0, cursor=0;
    HMP3Decoder decoder=nullptr;
    int16_t decoded[1152],mono[block],stereo[block*2];
    for(;;++seq){
        BlockInfo info{};
        int command=requested.exchange(-1);
        if(command>=0){
            if(decoder)MP3FreeDecoder(decoder);
            decoder=MP3InitDecoder();
            if(!decoder){telemetry::print("MP3 decoder allocation failed\n");break;}
            id=command;activeClip=id;voicedBlocks=0;draining=false;input=const_cast<unsigned char*>(blue_voice::clips[id].data);
            remaining=blue_voice::clips[id].length;cursor=available=0;
            voice.reset();
        }
        info.seq=seq;
        memset(mono,0,sizeof mono);
        for(int out=0;decoder && out<block;){
            if(cursor==available){
                if(remaining==0){MP3FreeDecoder(decoder);decoder=nullptr;draining=true;endSeq=seq;break;}
                int consumedBefore=remaining;
                int err=MP3Decode(decoder,&input,&remaining,decoded,0);
                MP3FrameInfo frame{};
                MP3GetLastFrameInfo(decoder,&frame);
                if(err || frame.nChans!=1 || frame.samprate!=16000 || frame.outputSamps<=0 ||
                   frame.outputSamps>1152 || remaining>=consumedBefore){
                    ++ioErrors;activeClip=-1;telemetry::print("MP3 frame error\n");MP3FreeDecoder(decoder);decoder=nullptr;break;
                }
                available=frame.outputSamps;cursor=0;
            }
            int n=std::min(block-out,available-cursor);
            memcpy(mono+out,decoded+cursor,2*n);out+=n;cursor+=n;
        }
        for(unsigned i=0;i<block;++i) {
            stereo[2*i]=stereo[2*i+1]=mono[i];

        }
        info.speech=decoder || available ? voice.push(mono) : Speech{};
        if(!decoder)available=cursor=0;
        if(info.speech.energy>.015f)voicedBlocks.fetch_add(1);
        if(draining && completed.load()>endSeq){draining=false;activeClip=-1;telemetry::print("DONE dp%u voiced=%u errors=%u\n",id+1,voicedBlocks.load(),ioErrors.load());}

        portENTER_CRITICAL(&lock);
        ahead[seq%ringSize]=info;
        portEXIT_CRITICAL(&lock);
        size_t written=0;
        esp_err_t res=seq<descriptors ? i2s_channel_preload_data(tx,stereo,sizeof stereo,&written)
                                      : i2s_channel_write(tx,stereo,sizeof stereo,&written,500);
        if(res!=ESP_OK || written!=sizeof stereo) {++ioErrors;telemetry::print("I2S output error\n");break;}
        if(seq==descriptors-1) {
            digitalWrite(7,HIGH);
            running=true;
            if(i2s_channel_enable(tx)!=ESP_OK) {++ioErrors;telemetry::print("I2S output error\n");break;}
        }
    }
    running=false;
    if(decoder)MP3FreeDecoder(decoder);
    digitalWrite(7,LOW);
    vTaskDelete(nullptr);
}
inline bool begin(){
    pinMode(7,OUTPUT);digitalWrite(7,LOW);
    auto *bus=i2cBusHandle(0);
    if(!bus)return false;
    i2s_chan_config_t ch=I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_1,I2S_ROLE_MASTER);
    ch.dma_frame_num=block;ch.dma_desc_num=descriptors;ch.auto_clear_after_cb=true;
    if(i2s_new_channel(&ch,&tx,nullptr)!=ESP_OK)return false;
    i2s_std_config_t fmt{};fmt.clk_cfg=I2S_STD_CLK_DEFAULT_CONFIG(16000);
    fmt.slot_cfg=I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT,I2S_SLOT_MODE_STEREO);
    fmt.slot_cfg.slot_bit_width=I2S_SLOT_BIT_WIDTH_16BIT;
    fmt.gpio_cfg.mclk=I2S_GPIO_UNUSED;fmt.gpio_cfg.bclk=GPIO_NUM_3;fmt.gpio_cfg.ws=GPIO_NUM_4;
    fmt.gpio_cfg.dout=GPIO_NUM_5;fmt.gpio_cfg.din=I2S_GPIO_UNUSED;
    if(i2s_channel_init_std_mode(tx,&fmt)!=ESP_OK)return false;
    i2s_event_callbacks_t cb{};cb.on_sent=sent;
    if(i2s_channel_register_event_callback(tx,&cb,nullptr)!=ESP_OK)return false;
    if(!codec.begin(bus,tx,16000,int(I2S_NUM_1)) || !codec.setVolume(62) || !codec.mute(false)){
        telemetry::print("AUDIO_INIT %s code=%d\n",codec.error(),codec.errorCode());return false;
    }
    // Codec startup may have enabled the borrowed channel; preload from a stopped channel.
    const auto off=i2s_channel_disable(tx);
    if(off!=ESP_OK && off!=ESP_ERR_INVALID_STATE)return false;
    return xTaskCreatePinnedToCore(pump,"korvo-voice",12288,nullptr,5,nullptr,0)==pdPASS;
}
}
