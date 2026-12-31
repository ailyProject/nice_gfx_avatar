#pragma once
#include <Arduino.h>
#include <atomic>
#include <algorithm>
#include <driver/i2c_master.h>
#include <driver/i2s_std.h>
#include <NiceGfxAvatar.h>
#include <mp3dec.h>
#include <esp_timer.h>
// Each sketch supplies its ES8311 driver header before including this player.
#include "BlueVoiceClips.h"

namespace playback {
using nice_gfx_avatar::Speech;
using nice_gfx_avatar::Voice;
constexpr int block=256,descriptors=5,ringSize=16;
constexpr unsigned blockUs=16000;
#ifndef NICE_GFX_AVATAR_AMP_GPIO
#if CONFIG_ESP32P4_REV_MIN_FULL >= 300
#define NICE_GFX_AVATAR_AMP_GPIO 53
#else
#define NICE_GFX_AVATAR_AMP_GPIO 11
#endif
#endif
constexpr gpio_num_t amp=gpio_num_t(NICE_GFX_AVATAR_AMP_GPIO);
struct BlockInfo { Speech speech{}; unsigned seq=~0u; int clip=-1; };
static BlockInfo ahead[ringSize];
static portMUX_TYPE lock=portMUX_INITIALIZER_UNLOCKED;
static std::atomic<unsigned> completed{0}, errors{0}, voiceMask{0};
static bool repeatPlaylist=false;
static std::atomic<bool> running{false};
static std::atomic<int> requested{-1};
static i2s_chan_handle_t tx;
static Voice voice;
static uint32_t blockStartedUs=0;
// Stop on the audio task. Blocks already queued to the DAC are still audible.
constexpr int stopCommand=-2;
inline void stop(){requested.store(stopCommand);}
inline Speech current(uint32_t leadUs=0, int* clip=nullptr){
    if(clip)*clip=-1;
    if(!running.load())return {};
    portENTER_CRITICAL(&lock);
    const unsigned playing=completed.load(std::memory_order_relaxed);
    const uint32_t phase=std::min<uint32_t>(uint32_t(esp_timer_get_time())-blockStartedUs,blockUs-1);
    unsigned offset=(phase+std::min<uint32_t>(leadUs,descriptors*blockUs))/blockUs;
    while(offset && ahead[(playing+offset)%ringSize].seq!=playing+offset)--offset;
    const unsigned seq=playing+offset;
    const BlockInfo info=ahead[seq%ringSize];
    portEXIT_CRITICAL(&lock);
    if(info.seq!=seq)return {};
    if(clip)*clip=info.clip;
    return info.speech;
}
static bool IRAM_ATTR sent(i2s_chan_handle_t,i2s_event_data_t*,void*){
    if(running.load(std::memory_order_relaxed)){
        portENTER_CRITICAL_ISR(&lock);
        blockStartedUs=uint32_t(esp_timer_get_time());
        completed.fetch_add(1,std::memory_order_relaxed);
        portEXIT_CRITICAL_ISR(&lock);
    }
    return false;
}
inline void pump(void*) {
    unsigned seq=0, nextClip=0;
    unsigned char* input=nullptr;
    int remaining=0, available=0, cursor=0, activeClip=-1;
    HMP3Decoder decoder=nullptr;
    int16_t decoded[1152],mono[block],stereo[block*2];
    for(;;++seq){
        BlockInfo info{};
        int command=requested.exchange(-1);
        if(command==stopCommand){
            if(decoder)MP3FreeDecoder(decoder);
            decoder=nullptr;
            repeatPlaylist=false;
            voice.reset();
        }
        if(command<0 && repeatPlaylist && !decoder) command=nextClip;
        if(command>=0){
            activeClip=command;
            if(decoder)MP3FreeDecoder(decoder);
            decoder=MP3InitDecoder();
            if(!decoder){++errors;Serial.println("MP3 decoder allocation failed");break;}
            const auto& clip=blue_voice::clips[command];
            input=const_cast<unsigned char*>(clip.data);
            remaining=clip.length;cursor=available=0;
            nextClip=(command+1)%blue_voice::clipCount;
            Serial.printf("Playing %s\n",clip.name);
            voice.reset();
        }
        info.seq=seq;
        info.clip=decoder?activeClip:-1;
        memset(mono,0,sizeof mono);
        for(int out=0;decoder && out<block;){
            if(cursor==available){
                if(remaining==0){MP3FreeDecoder(decoder);decoder=nullptr;break;}
                int consumedBefore=remaining;
                int err=MP3Decode(decoder,&input,&remaining,decoded,0);
                MP3FrameInfo frame{};
                MP3GetLastFrameInfo(decoder,&frame);
                if(err || frame.nChans!=1 || frame.samprate!=16000 || frame.outputSamps<=0 ||
                   frame.outputSamps>1152 || remaining>=consumedBefore){
                    ++errors;Serial.println("MP3 frame error");MP3FreeDecoder(decoder);decoder=nullptr;break;
                }
                available=frame.outputSamps;cursor=0;
            }
            int n=std::min(block-out,available-cursor);
            memcpy(mono+out,decoded+cursor,2*n);out+=n;cursor+=n;
        }
        for(unsigned i=0;i<block;++i) {
            stereo[2*i]=stereo[2*i+1]=mono[i];
        }
        info.speech=voice.push(mono);
        voiceMask.fetch_or(1u<<unsigned(info.speech.shape),std::memory_order_relaxed);

        portENTER_CRITICAL(&lock);
        ahead[seq%ringSize]=info;
        portEXIT_CRITICAL(&lock);
        size_t written=0;
        esp_err_t res=seq<descriptors ? i2s_channel_preload_data(tx,stereo,sizeof stereo,&written)
                                      : i2s_channel_write(tx,stereo,sizeof stereo,&written,500);
        if(res!=ESP_OK || written!=sizeof stereo) {++errors;Serial.println("I2S output error");break;}
        if(seq==descriptors-1) {
            gpio_set_level(amp,1);
            portENTER_CRITICAL(&lock);
            blockStartedUs=uint32_t(esp_timer_get_time());
            running=true;
            portEXIT_CRITICAL(&lock);
            if(i2s_channel_enable(tx)!=ESP_OK) {++errors;Serial.println("I2S output error");break;}
        }
    }
    running=false;
    if(decoder)MP3FreeDecoder(decoder);
    gpio_set_level(amp,0);
    vTaskDelete(nullptr);
}
inline bool begin(bool repeat=false, int playbackVolume=58, bool reuseBus=true) {
    repeatPlaylist=repeat;
    gpio_set_direction(amp,GPIO_MODE_OUTPUT);gpio_set_level(amp,0);
    i2c_master_bus_config_t cfg{};
    cfg.i2c_port=I2C_NUM_0;cfg.sda_io_num=GPIO_NUM_7;cfg.scl_io_num=GPIO_NUM_8;
    cfg.clk_source=I2C_CLK_SRC_DEFAULT;cfg.glitch_ignore_cnt=7;cfg.flags.enable_internal_pullup=true;
    i2c_master_bus_handle_t bus{};
    // Looking up an unopened bus emits an error on ESP-IDF 6.1. Sketches
    // that own I2C0 can create it directly, without the shared-bus lookup.
    if(!reuseBus || i2c_master_get_bus_handle(I2C_NUM_0,&bus)!=ESP_OK) {
        if(i2c_new_master_bus(&cfg,&bus)!=ESP_OK)return false;
    }
    if(i2c_master_probe(bus,ES8311_ADDRESS_0,100)!=ESP_OK)return false;
    i2s_chan_config_t ch=I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0,I2S_ROLE_MASTER);
    ch.dma_frame_num=block;ch.dma_desc_num=descriptors;ch.auto_clear_after_cb=true;
    if(i2s_new_channel(&ch,&tx,nullptr)!=ESP_OK)return false;
    i2s_std_config_t fmt{};
    fmt.clk_cfg=I2S_STD_CLK_DEFAULT_CONFIG(16000);
    fmt.slot_cfg=I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT,I2S_SLOT_MODE_STEREO);
    fmt.gpio_cfg.mclk=GPIO_NUM_13;fmt.gpio_cfg.bclk=GPIO_NUM_12;fmt.gpio_cfg.ws=GPIO_NUM_10;
    fmt.gpio_cfg.dout=GPIO_NUM_9;fmt.gpio_cfg.din=I2S_GPIO_UNUSED;
    i2s_event_callbacks_t cb{};cb.on_sent=sent;
    if(i2s_channel_init_std_mode(tx,&fmt)!=ESP_OK || i2s_channel_register_event_callback(tx,&cb,nullptr)!=ESP_OK)return false;
    auto codec=es8311_create(I2C_NUM_0,ES8311_ADDRESS_0);
    es8311_clock_config_t clock{};
    clock.mclk_from_mclk_pin=true;clock.sample_frequency=16000;clock.mclk_frequency=16000*256;
    if(i2s_channel_enable(tx)!=ESP_OK)return false;
    int volume=0;
    bool ready=codec && es8311_init(codec,&clock,ES8311_RESOLUTION_16,ES8311_RESOLUTION_16)==ESP_OK &&
        es8311_voice_volume_set(codec,playbackVolume,nullptr)==ESP_OK && es8311_voice_volume_get(codec,&volume)==ESP_OK &&
        volume>0 && es8311_voice_mute(codec,false)==ESP_OK;
    if(i2s_channel_disable(tx)!=ESP_OK || !ready)return false;

    return xTaskCreatePinnedToCore(pump,"avatar-voice",12288,nullptr,6,nullptr,0)==pdPASS;
}
}
