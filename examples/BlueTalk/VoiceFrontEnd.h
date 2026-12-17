#pragma once
#include <atomic>
#include <esp_partition.h>
#include <esp_rom_crc.h>
#include <esp_aec.h>
#include <esp_mn_models.h>
#include <model_path.h>

namespace blue::front {
// ES8311 register 44 = 0x58. Left is the microphone, right is the
// synchronized DAC reference. Only the filtered left channel is encoded.
aec_handle_t* canceller=nullptr;
int block=0;
constexpr int capacity=1024;
alignas(16) int16_t mic[capacity],reference[capacity],clean[capacity];
std::atomic<uint32_t> blocks{0},refBlocks{0},micRms{0},refRms{0},outRms{0},maxUs{0};
std::atomic<uint32_t> overlap{0},hits{0},windows{0},score{0},wakeUs{0};
std::atomic<bool> speaking{false},armed{false},trigger{false};
bool duplex=false,enabled=true;
char word[49]="xiao lan xiao lan";
constexpr char defaultWord[]="xiao lan xiao lan";

uint32_t rms(const int16_t* x,int n) {
    uint64_t energy=0;
    for(int i=0;i<n;i++) energy+=int32_t(x[i])*x[i];
    return uint32_t(sqrtf(float(energy)/n));
}
void process(int16_t* pcm,size_t frames,size_t channels,uint32_t generation) {
    if(!duplex || channels!=2) return;
    static uint32_t previous=UINT32_MAX;
    static int used=0;
    if(previous!=generation) {
        previous=generation;
        used=0;
        // Drain the DSP's delayed samples locally. Never send old PCM after
        // closing and reopening a session.
        memset(mic,0,sizeof mic);
        memset(reference,0,sizeof reference);
        for(int i=0;i<3;i++) aec_process(canceller,mic,reference,clean);
        memset(clean,0,sizeof clean);
    }
    for(size_t i=0;i<frames;i++) {
        mic[used]=pcm[i*2];
        reference[used]=pcm[i*2+1];
        pcm[i*2]=clean[used];
        if(++used!=block) continue;
        used=0;
        const uint32_t t=micros();
        aec_process(canceller,mic,reference,clean);
        maxUs=std::max(maxUs.load(),uint32_t(micros()-t));
        ++blocks;
        uint32_t ref=rms(reference,block);
        if(ref>4) {
            ++refBlocks;
            refRms=ref;
            micRms=rms(mic,block);
            outRms=rms(clean,block);
        }
    }
}

// Local-only idle stream. No encoder or socket touches these samples.
esp_mn_iface_t* net=nullptr;
model_iface_data_t* model=nullptr;
esp_mn_phrase_t phrase{};
esp_mn_node_t command{},root{};
int window=0;
alignas(16) int16_t samples[1024];
std::atomic<uint32_t> epoch{0};
bool wakeReady=false;
void arm(bool value) {
    value=value && enabled && wakeReady;
    if(value==armed.load()) return;
    if(!value) {
        armed=false;
        ++epoch;
        trigger=false;
    } else armed=true;
}
bool idleEnabled() {return armed.load();}
void idle(const int16_t* interleaved,size_t frames,size_t channels) {
    static uint32_t seen=UINT32_MAX;
    static int filled=0;
    auto current=epoch.load();
    if(seen!=current) {
        net->clean(model);
        seen=current;
        filled=0;
    }
    for(size_t i=0;i<frames && armed.load();i++) {
        samples[filled++]=interleaved[i*channels];
        if(filled!=window) continue;
        filled=0;
        const uint32_t t=micros();
        const auto state=net->detect(model,samples);
        wakeUs=std::max(wakeUs.load(),uint32_t(micros()-t));
        ++windows;
        if(state==ESP_MN_STATE_DETECTED) {
            const auto* result=net->get_results(model);
            if(result && result->num && result->command_id[0]==1) {
                score=uint32_t(result->prob[0]*1000);
                if(armed.load() && epoch.load()==current) {
                    ++hits;
                    trigger=true;
                }
            }
        }
        if(state!=ESP_MN_STATE_DETECTING) net->clean(model);
    }
}
bool valid(const char* s) {
    int count=0,n=0;
    if(!s || strlen(s)>=sizeof word) return false;
    for(;*s;s++) {
        if(*s==' ') {
            if(!n) return false;
            ++count; n=0;
        } else if(*s<'a' || *s>'z' || ++n>6) return false;
    }
    return n && count>=2 && count<8 && net && model && net->check_speech_command(model,s);
}
bool initWake() {
    // Keep the tested partition table. Never mount FFat on this board.
    const auto* part=esp_partition_find_first(ESP_PARTITION_TYPE_DATA,ESP_PARTITION_SUBTYPE_DATA_FAT,"ffat");
    constexpr size_t bytes=2681351;
    const void* blob=nullptr;
    static esp_partition_mmap_handle_t mapping;
    if(!part || part->address!=0xa60000 ||
       esp_partition_mmap(part,0x1c0000,bytes,ESP_PARTITION_MMAP_DATA,&blob,&mapping)!=ESP_OK) return false;
    if(esp_rom_crc32_le(0,static_cast<const uint8_t*>(blob),bytes)!=0x52158b79) {
        Serial.println("VOICE model CRC mismatch");
        esp_partition_munmap(mapping);
        return false;
    }
    auto* models=srmodel_load(blob);
    auto* name=models?esp_srmodel_filter(models,"mn7_cn",nullptr):nullptr;
    if(!name || !(net=esp_mn_handle_from_name(name))) return false;
    model=net->create(name,4000);
    if(!model || net->get_samp_rate(model)!=16000) return false;
    window=net->get_samp_chunksize(model);
    if(window<1 || window>1024) return false;
    if(!valid(word)) strcpy(word,defaultWord);
    if(!valid(word)) return false;
    // Arduino's generic command helper was compiled for English G2P.
    // Supply Chinese pinyin directly using the MultiNet command list ABI.
    phrase.command_id=1; phrase.string=word;
    command.phrase=&phrase; root.next=&command;
    auto* errors=net->set_speech_commands(model,&root);
    if(!errors || errors->num) return false;
    net->set_det_threshold(model,0.68f);
    return true;
}
std::atomic<bool> initialized{false};
void initTask(void*) {
    if(duplex) {
        canceller=aec_create(16000,4,1,AEC_MODE_FD_HIGH_PERF);
        block=canceller?aec_get_chunksize(canceller):0;
        duplex=block>0 && block<=capacity;
    }
    Serial.printf("VOICE aec=%d block=%d\n",duplex,block);
    wakeReady=initWake();
    Serial.printf("VOICE model=%d window=%d stack=%u\n",wakeReady,window,unsigned(uxTaskGetStackHighWaterMark(nullptr)));
    initialized=true;
    vTaskDelete(nullptr);
}
void begin(Preferences& p) {
    enabled=p.getBool("wakeOn",true);
    // Start this release in half duplex; re-enable explicitly in Voice settings.
    duplex=p.getBool("duplexV2",false);
    p.getString("wakeWord",defaultWord).toCharArray(word,sizeof word);
    if(xTaskCreate(initTask,"voice_init",32768,nullptr,3,nullptr)!=pdPASS) {
        duplex=false;
        return;
    }
    while(!initialized.load()) delay(10);
}
void stats() {
    Serial.printf("VOICE duplex=%d aec=%u ref=%u rawRms=%u refRms=%u cleanRms=%u maxUs=%u overlap=%u model=%d armed=%d windows=%u hits=%u score=%u wakeUs=%u\n",
        duplex,blocks.load(),refBlocks.load(),micRms.load(),refRms.load(),outRms.load(),maxUs.load(),overlap.load(),
        wakeReady,armed.load(),windows.load(),hits.load(),score.load(),wakeUs.load());
}
}
