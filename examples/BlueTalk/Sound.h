#pragma once
#include <atomic>
#include "VoiceFrontEnd.h"
#include <esp_heap_caps.h>

namespace blue {
using nice_gfx_avatar::Speech;
using nice_gfx_avatar::Voice;
using nice_gfx_avatar::Viseme;
std::atomic<uint32_t> micPackets{0}, micPeak{0}, lipBlocks{0}, voiced{0};
struct Cue { uint32_t at; Speech speech; };
Cue cues[12]{};
portMUX_TYPE cueLock = portMUX_INITIALIZER_UNLOCKED;
uint32_t cueCount = 0;

// Called by the I2S output worker only, after successful (possibly partial) writes.
// 5 x 10 ms DMA. Estimate presentation at the middle of each accepted 16 ms block.
void onPlayback(const int16_t* pcm, size_t frames, size_t channels, uint32_t generation) {
    static Voice voice;
    static int16_t mono[256];
    static unsigned used = 0;
    static uint32_t previous = 0, lastWrite = 0, predicted = 0;
    uint32_t now = micros();
    if (generation != previous || now-lastWrite > 90000 || !lastWrite) {
        used = 0;
        voice.reset();
        previous = generation;
        predicted = now;
        portENTER_CRITICAL(&cueLock);
        cueCount = 0;
        portEXIT_CRITICAL(&cueLock);
    }
    lastWrite = now;
    for (size_t i=0; i<frames; ++i) {
        mono[used++] = pcm[i*channels];
        if (used != 256) continue;
        used = 0;
        Speech s = voice.push(mono);
        ++lipBlocks;
        if (s.shape != Viseme::Rest) ++voiced;
        predicted += 16000;
        if (int32_t(predicted-now) < 0 || int32_t(predicted-now) > 50000) predicted = now + 32000;
        portENTER_CRITICAL(&cueLock);
        cues[cueCount++ % 12] = {predicted, s};
        portEXIT_CRITICAL(&cueLock);
    }
}
Speech currentSpeech(uint32_t lead) {
    const uint32_t target = micros() + std::min<uint32_t>(lead, 45000);
    Speech s{};
    portENTER_CRITICAL(&cueLock);
    for (uint32_t i=0; i<12 && i<cueCount; ++i) {
        auto& c = cues[(cueCount-1-i)%12];
        if (int32_t(target-c.at) < 0) continue;
        if (target-c.at < 60000) s = c.speech;
        break;
    }
    portEXIT_CRITICAL(&cueLock);
    return s;
}
void onMic(uint32_t peak, uint32_t) {
    micPeak.store(peak);
    ++micPackets;
    if(front::speaking.load()) ++front::overlap;
}

constexpr auto profileMode=xiaozhi::PerformanceProfile::Performance;
I2sOpusAudioPort::Config makeAudio() {
    auto cfg = I2sOpusAudioPort::Config::forCompiledProfile();
    auto& out = cfg.hardware.output;
    out.sampleRate = 16000;
    out.mclk = 13; out.bclk = 12; out.ws = 10; out.data = 9;
    cfg.hardware.input = out;
    cfg.hardware.input.data = 11;
    auto& codec = cfg.hardware.es8311;
    codec.wire = &Wire;
    codec.initializeWire = false;
    codec.i2cSda = 7; codec.i2cScl = 8;
    codec.paPin = 53;
    codec.noDacReference = false;
    codec.microphoneGainDb = 30;
    // ES8311 stays at unity. Runtime volume scales playback only.
    cfg.hardware.amplifier.volumePercent = 100;
    codec.outputVolumeDb = 0.0f;
    cfg.captureChannel = I2sOpusAudioPort::CaptureChannel::Left;
    xiaozhi::tuneAudio(cfg,profileMode);
    cfg.outputTaskStackBytes = 10240;
    cfg.decoderTaskStackBytes = 40960;
    cfg.processingStacksInPsram = true;  // P4X has 32 MiB PSRAM
    cfg.inputTaskStackBytes = 24576;
    cfg.enableWakeDetection = false;
    cfg.idleInputEnabled = front::idleEnabled;
    cfg.idleInput = front::idle;
    cfg.processInput = front::process;
    cfg.captureLogIntervalPackets = 65535;
    cfg.playbackPcm = onPlayback;
    cfg.captureLevel = onMic;
    return cfg;
}
I2sOpusAudioPort audio(makeAudio());
xiaozhi::AsyncTransportConfig makeTransport() {
    auto cfg=xiaozhi::transportFor(profileMode);
    cfg.prefer_psram_payloads=true;
    cfg.receive_text_pool_depth=3;
    // A remote goodbye ends this conversation. Require a new wake or tap.
    cfg.reconnect_after_disconnect=false;
    return cfg;
}
xiaozhi::Assistant assistant(makeTransport());

namespace volume {
constexpr int start=64, end=184, center=340;
int value=60, saved=60;
bool dragging=false;
uint32_t changedAt=0;
void set(int percent) {
    value=std::max(0,std::min(100,percent));
    audio.setOutputPercent(value);
    changedAt=millis();
}
void load(Preferences& prefs) {
    set(prefs.getUChar("volume",60));
    saved=value;
}
void persist() {
    if (dragging || value==saved || millis()-changedAt<550) return;
    changedAt=millis();
    Preferences p;
    if (p.begin("blue-talk",false)) {
        if (p.putUChar("volume",value)==1) saved=value;
        p.end();
    }
}
bool hit(int x,int y) {return x>=10 && x<265 && y>=309 && y<374;}
void move(int x) {
    if (x>=0) set(((x-start)*100+(end-start)/2)/(end-start));
}
}

// Local loopback runs before network startup. Only encoded packets in RAM,
// never upload diagnostic audio. The output is queued only after capture stops.
class Echo {
    struct Packet { uint16_t n; uint8_t data[1275]; };
    Packet* packets = nullptr;
    uint32_t started=0, count=0, index=0, peak=0;
    bool replay=false;
public:
    bool active() const { return packets != nullptr; }
    void start() {
        if (active()) return;
        packets = (Packet*)heap_caps_calloc(20,sizeof(Packet),MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
        if (!packets) return;
        count=index=peak=0;
        replay=false;
        if (!audio.begin({}, [this](const uint8_t* data,size_t n,uint32_t) {
            if (!replay && count<20 && n<=1275) {
                auto& p=packets[count++]; p.n=n; memcpy(p.data,data,n);
            }
            return true;
        })) {
            Serial.println("ECHO audio init failed");
            free(packets); packets=nullptr;
            return;
        }
        audio.setCaptureEnabled(true);
        started=millis();
        Serial.println("ECHO recording locally");
    }
    void poll() {
        if (!active()) return;
        audio.loop();
        if (!replay) {
            peak=std::max(peak,micPeak.load());
            if (count<20 && millis()-started<2200) return;
            replay=true;
            audio.setCaptureEnabled(false);
            Serial.printf("ECHO packets=%u peak=%u\n",unsigned(count),unsigned(peak));
        }
        if (index<count && audio.queuedPlaybackMs()<300) {
            auto& p=packets[index++];
            audio.play(xiaozhi::AudioFrameView{{},0,p.data,p.n});
        } else if ((index==count && audio.playbackIdle()) || millis()-started>6000) {
            audio.end();
            free(packets); packets=nullptr;
            Serial.printf("ECHO done blocks=%u voiced=%u\n",unsigned(lipBlocks.load()),unsigned(voiced.load()));
        }
    }
} echo;
}

