#pragma once
#include "Sound.h"
#include "View.h"
#include "UsbTransport.h"
#include <esp_wifi.h>
#include <esp_netif.h>

namespace blue {
bool launched=false;
uint32_t sttCount=0,ttsCount=0;

void startup(const xiaozhi::AssistantStartup& s) {
    Serial.printf("START %s %s\n",xiaozhi::assistantStageName(s.stage),s.message.c_str());
    switch(s.stage) {
    case AssistantStage::WifiConnecting: show(Phase::Wifi); break;
    case AssistantStage::Provisioning: if(code.empty()) show(Phase::Service); break;
    case AssistantStage::Activating:
        if(!s.activation_code.empty()) code=s.activation_code;
        show(Phase::Pair); Serial.printf("ACTIVATE %s\n",code.c_str()); break;
    case AssistantStage::Ready: code.clear(); show(Phase::Ready); break;
    case AssistantStage::Retrying: show(Phase::Retry); break;
    case AssistantStage::Error: show(Phase::Fault); break;
    default: break;
    }
}
void stateChanged(State old,State next) {
    Serial.printf("STATE %s -> %s\n",xiaozhi::stateName(old),xiaozhi::stateName(next));
    front::speaking=next==State::Speaking;
    front::arm(false);
    switch(next) {
    case State::Idle: emotion.clear(); show(Phase::Ready); break;
    case State::Connecting: show(Phase::Calling); break;
    case State::Listening:
        if (old!=State::Speaking || audio.playbackIdle()) show(Phase::Listen);
        break;
    case State::Speaking: show(Phase::Speak); break;
    case State::FatalError: show(Phase::Fault); break;
    default: break;
    }
}
void eventReceived(const xiaozhi::Event& e) {
    if(e.type==xiaozhi::EventType::Stt) {
        ++sttCount;
        if(phase==Phase::Listen) show(Phase::Think);
    } else if(e.type==xiaozhi::EventType::TtsSentence) {
        ++ttsCount;
    } else if(e.type==xiaozhi::EventType::Emotion) {
        emotion=e.emotion;
        express();
    }
}
void connect() {
    if (launched || echo.active() || usbMode) return;
    if (!codecOK) { show(Phase::MicFault); return; }
    auto profile=readNetwork();
    if (!profile.ssid[0]) return;
    xiaozhi::AssistantConfig cfg;
    // The dual-band C5 scan can take 12+ s before DHCP even starts.
    cfg.wifi_timeout_ms=45000;
    cfg.wifi_ssid=profile.ssid; cfg.wifi_password=profile.pass;
    cfg.official.board_type="esp32-p4-function-ev-board";
    cfg.official.board_name="BlueTalk P4X-C5";
    cfg.bootstrap_task_stack_size=16384;
    xiaozhi::tuneAssistant(cfg,profileMode);
    cfg.client.enable_device_aec=front::duplex;
    cfg.client.enable_voice_barge_in=front::duplex;
    cfg.client.enable_server_aec=false;
    xiaozhi::AssistantCallbacks cb;
    cb.on_startup=startup;
    cb.on_state_changed=stateChanged;
    cb.on_event=eventReceived;
    cb.on_error=[](xiaozhi::ErrorCode e,const std::string& msg) {
        Serial.printf("ERROR %s %.128s\n",xiaozhi::errorName(e),msg.c_str());
    };
    launched=assistant.attachAudioPort(&audio) && assistant.begin(cfg,std::move(cb));
    show(launched?Phase::Wifi:Phase::Fault);
}
// The C5 owns the physical station address. lwIP must use that same
// address for DHCP and ARP. Never modify the radio, eFuse or saved identity.
std::atomic<uint32_t> associatedAt{0};
void checkStaAddress() {
    const uint32_t stamp=associatedAt.load();
    if(!stamp || millis()-stamp<1800 || WiFi.status()==WL_CONNECTED) return;
    if(associatedAt.exchange(0)!=stamp) return;
    auto* sta=esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    uint8_t radio[6]{},host[6]{},zero[6]{};
    if(!sta) return;
    auto a=esp_wifi_get_mac(WIFI_IF_STA,radio);
    auto b=esp_netif_get_mac(sta,host);
    const bool valid=a==ESP_OK && !(radio[0]&1) && memcmp(radio,zero,6);
    const bool same=valid && b==ESP_OK && !memcmp(host,radio,6);
    Serial.printf("NET sta radioRead=%d hostRead=%d valid=%d sameAddr=%d\n",
                  int(a),int(b),valid,same);
    if(!valid || b!=ESP_OK || same) return;
    esp_netif_ip_info_t address{};
    if(esp_netif_get_ip_info(sta,&address)!=ESP_OK || address.ip.addr ||
       WiFi.status()==WL_CONNECTED) return;
    const auto stopped=esp_netif_dhcpc_stop(sta);
    if(stopped!=ESP_OK && stopped!=ESP_ERR_ESP_NETIF_DHCP_ALREADY_STOPPED) return;
    auto changed=esp_netif_set_mac(sta,radio);
    auto started=esp_netif_dhcpc_start(sta);
    Serial.printf("NET alignHost=%d dhcp=%d\n",int(changed),int(started));
}
// Run radio diagnostics on demand, outside the Wi-Fi event task.
void radioStatus(bool renew) {
    if (usbMode || !launched) return;
    auto* sta=esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    wifi_ap_record_t ap{};
    esp_netif_dhcp_status_t dhcp=ESP_NETIF_DHCP_INIT;
    esp_netif_ip_info_t address{};
    uint8_t radio[6]{},host[6]{};
    int info=esp_wifi_sta_get_ap_info(&ap);
    if(!sta || esp_netif_dhcpc_get_status(sta,&dhcp)!=ESP_OK ||
       esp_netif_get_ip_info(sta,&address)!=ESP_OK) {
        Serial.println("NET no STA interface");
        return;
    }
    bool same=esp_wifi_get_mac(WIFI_IF_STA,radio)==ESP_OK &&
        esp_netif_get_mac(sta,host)==ESP_OK && !memcmp(host,radio,6);
    Serial.printf("NET ap=%d ch=%d rssi=%d dhcp=%d ip=%d sameAddr=%d\n",
        info,ap.primary,ap.rssi,int(dhcp),address.ip.addr!=0,same);
    if(renew && info==ESP_OK && !address.ip.addr && !assistant.ready() &&
       WiFi.status()!=WL_CONNECTED && assistant.stage()==AssistantStage::WifiConnecting) {
        auto stop=esp_netif_dhcpc_stop(sta);
        auto start=esp_netif_dhcpc_start(sta);
        Serial.printf("NET dhcp restart stop=%d start=%d\n",int(stop),int(start));
    }
}
void initWifiEvents() {
    WiFi.persistent(false);
    WiFi.setSleep(false);
    WiFi.onEvent([](arduino_event_t* ev) {
        switch (ev->event_id) {
        case ARDUINO_EVENT_WIFI_STA_DISCONNECTED:
            associatedAt=0;
            Serial.printf("WIFI disconnected reason=%u\n",ev->event_info.wifi_sta_disconnected.reason);
            break;
        case ARDUINO_EVENT_WIFI_STA_CONNECTED:
            associatedAt=millis();
            Serial.printf("WIFI associated ch=%d\n",ev->event_info.wifi_sta_connected.channel);
            break;
        case ARDUINO_EVENT_WIFI_STA_GOT_IP: associatedAt=0; Serial.println("WIFI got IP"); break;
        default: break;
        }
    });
}
void tap(bool held) {
    front::arm(false);
    if(usbMode && wired.ready()) {
        if(!held && wired.state()==State::Idle) audio.armLocalStart();
        if(held || wired.state()==State::Connecting) wired.closeSession();
        else if(wired.state()==State::Listening && phase==Phase::Speak) wired.closeSession();
        else wired.toggleChat();
        return;
    }
    if (!assistant.ready() || (WiFi.status()!=WL_CONNECTED && !held)) {
        if (body) body->setAction(Action::Wave);
        return;
    }
    State state=assistant.runtime().state();
    if(!held && state==State::Idle) audio.armLocalStart();
    if (held || state==State::Connecting) {
        if (state!=State::Idle) assistant.requestCloseSession();
    } else if (state==State::Listening && phase==Phase::Speak) {
        assistant.requestCloseSession();
    } else if (!assistant.requestToggleChat()) Serial.println("BUSY");
}
void input() {
    static uint32_t last=0,down=0,seen=0;
    static bool active=false,held=false,settings=false,badge=false,voiceButton=false;
    static int startX=-1,startY=-1;
    const uint32_t now=millis();
    if(now-last<8) return;
    last=now;
    int x,y;
    if(pressed(x,y)) {
        seen=now;
        if(!active) {
            active=true; held=false; down=now;
            startX=x; startY=y;
            settings=netui::active();
            badge=x>=0 && x<181 && y<72;
            voiceButton=!usbMode && x>=490 && y<72 && phase==Phase::Ready;
            volume::dragging=!settings && volume::hit(x,y);
        }
        if(volume::dragging) {
            if(startX<=volume::end+13 || abs(x-startX)>8) volume::move(x);
        } else if(settings) {
            netui::fingerX=x;
            netui::fingerY=y;
            if(abs(startX-x)>24 || abs(startY-y)>24) held=true;
        } else if(!badge && !voiceButton && !held && now-down>=800) { held=true; tap(true); }
    } else if(active && now-seen>=26) {
        active=false;
        if(volume::dragging) {
            volume::dragging=false;
            volume::changedAt=now;
            return;
        }
        netui::fingerX=netui::fingerY=-1;
        if(held || settings!=netui::active()) return;
        if(settings) {
            if(startX<0) netui::back();
            else netui::hit(startX,startY);
        } else if(voiceButton) {
            if(phase==Phase::Ready) netui::voiceSettings();
        } else if(badge && !echo.active()) {
            if(usbMode) {
                Preferences p;
                if(p.begin("blue-talk",false) && p.putBool("setupOnce",true)) ESP.restart();
            } else netui::open();
        } else tap(false);
    }
}
void report() {
    Serial.printf("BLUE lcd=%d touch=%d es8311=%d frames=%u stage=%s state=%s mic=%u peak=%u pcm=%u voiced=%u stt=%u tts=%u heap=%u internal=%u volume=%d\n",
        screenOK,touchOK,codecOK,screenOK?unsigned(display.stats().presented):0,
        wired.ready()?"usb":xiaozhi::assistantStageName(assistant.stage()),wired.ready()?wired.stateName():assistant.ready()?assistant.runtime().stateName():"offline",
        unsigned(micPackets.load()),unsigned(micPeak.load()),unsigned(lipBlocks.load()),unsigned(voiced.load()),
        unsigned(sttCount),unsigned(ttsCount),unsigned(ESP.getFreeHeap()),unsigned(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)),volume::value);
}
void performance() {
#if !CONFIG_FREERTOS_SMP && configGENERATE_RUN_TIME_STATS && INCLUDE_xTaskGetIdleTaskHandle
    // Raw microsecond counters. Subtract consecutive samples modulo 2^32.
    const uint32_t stamp=micros();
    const uint32_t idle0=ulTaskGetIdleRunTimeCounterForCore(0);
    const uint32_t idle1=ulTaskGetIdleRunTimeCounterForCore(1);
    Serial.printf("CPU us=%u idle0=%u idle1=%u heap=%u minHeap=%u psram=%u\n",
        unsigned(stamp),unsigned(idle0),unsigned(idle1),unsigned(ESP.getFreeHeap()),
        unsigned(ESP.getMinFreeHeap()),unsigned(ESP.getFreePsram()));
#endif
    if(body && screenOK) {
        auto* renderer=static_cast<Renderer*>(body);
        const auto d=display.stats();
        Serial.printf("GFX restoreUs=%lu avatarUs=%lu overlayUs=%lu upperUs=%lu lowerUs=%lu split=%d frames=%lu vsync=%lu ppaUs=%lu\n",
            restoreUs,avatarUs,overlayUs,renderer->topUs,renderer->bottomUs,renderer->split,d.presented,d.vsync,
            uint32_t(d.ppaMicros/std::max<uint32_t>(d.presented,1)));
    }
    Serial.printf("NET status=%d hasIP=%d largest=%u reset=%d\n",
        int(WiFi.status()),WiFi.status()==WL_CONNECTED && uint32_t(WiFi.localIP())!=0,
        unsigned(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT)),int(esp_reset_reason()));
    front::stats();
    auto a=audio.pipelineStats();
    Serial.printf("AUDIO volume=%d saved=%d staged=%lu sent=%lu played=%lu dropIn=%lu dropOut=%lu errors=%lu encMaxUs=%lu decMaxUs=%lu\n",
        volume::value,volume::saved,a.staged,a.sent,a.played,a.inputDrops,a.outputDrops,a.errors,a.encodeUs,a.decodeUs);
    if(assistant.ready()) {
        auto t=assistant.transportStats();
        Serial.printf("LINK attempts=%lu connectUs=%lu sendP95Us=%lu dispatchP95Us=%lu rxDrop=%lu txDrop=%lu ctrl=%lu audio=%lu textDrop=%lu\n",
            t.connection_attempts,t.connect_timing.max_us,t.send_timing.p95_us,
            t.receive_dispatch_timing.p95_us,t.receive_binary_dropped,t.transmit_audio_rejected,
            t.control_messages_sent,t.audio_messages_sent,t.receive_text_dropped);
    }
}
void command(char* line) {
    if (netui::active()) {
        if (!strcmp(line,"back")) netui::back();
        else if (!strcmp(line,"state")) Serial.printf("NET page=%d scan=%d count=%d error=%d\n",int(netui::page),netui::scanning,netui::count,netui::message!=nullptr);
        else if (!strncmp(line,"netpoint ",9)) {
            int x,y;
            if (sscanf(line+9,"%d %d",&x,&y)==2 && unsigned(x)<W && unsigned(y)<H)
                netui::hit(x,y);
        }
        return;
    }
    if (!strcmp(line,"radio")) { radioStatus(false); return; }
    if (!strcmp(line,"renew")) { radioStatus(true); return; }
    if (!strcmp(line,"perf")) { performance(); return; }
    if (!strcmp(line,"voicesetup") && phase==Phase::Ready && !usbMode) {
        netui::voiceSettings(); return;
    }
    if (!strncmp(line,"volume ",7)) {
        char* tail=nullptr;
        long value=strtol(line+7,&tail,10);
        if (tail!=line+7 && !*tail && value>=0 && value<=100) volume::set(int(value));
        return;
    }
    if (!strcmp(line,"netsetup") && !usbMode && !echo.active()) { netui::open(); return; }
    if(!strcmp(line,"usb") && !echo.active()) {
        if(usbMode) {lastHost=millis(); usbHello(); return;}
        Preferences p;
        if(p.begin("blue-talk",false) && p.putBool("usbOnce",true)) {
            p.end(); Serial.println("USB restart"); Serial.flush(); ESP.restart();
        }
    } else if(usbMode && !strncmp(line,"pair ",5)) {
        lastHost=millis(); code=line+5; show(Phase::Pair);
    } else if(usbMode && !strcmp(line,"ping")) {
        lastHost=millis();
    } else if(usbMode && !strncmp(line,"online ",7) && !wired.ready()) {
        xiaozhi::ClientConfig cfg;
        cfg.device_id=xiaozhi::Esp32Identity::deviceId();
        cfg.client_id=xiaozhi::Esp32Identity::persistentClientId();
        cfg.websocket_url="wss://relay.invalid/";
        cfg.protocol_version=atoi(line+7);
        cfg.enable_voice_barge_in=cfg.enable_server_aec=false;
        cfg.handshake_timeout_ms=15000;
        xiaozhi::Callbacks callbacks;
        callbacks.on_state_changed=stateChanged;
        callbacks.on_event=eventReceived;
        callbacks.on_error=[](xiaozhi::ErrorCode e,const std::string&) {
            Serial.printf("ERROR %s\n",xiaozhi::errorName(e));
        };
        lastHost=millis();
        if(wired.attachAudioPort(&audio) && wired.begin(cfg,std::move(callbacks))) {
            Serial.println("@READY"); Serial.flush();
            Serial.updateBaudRate(921600);
            show(Phase::Ready);
        } else show(Phase::Fault);
    } else if(!strcmp(line,"state")) report();
    else if(!strcmp(line,"tap")) tap(false);
    else if(!strcmp(line,"stop")) tap(true);
    else if(!strcmp(line,"frame")) snapshot=true;
    else if(!strcmp(line,"echo") && !launched) echo.start();
    else if(!strcmp(line,"reboot")) ESP.restart();
    else if(!strncmp(line,"wifi ",5) && !echo.active()) {
        char* ssid=line+5;
        char* password=strchr(ssid,'\t');
        if(!password) return;
        *password++=0;
        if(!*ssid || strlen(ssid)>32 || strlen(password)>63) return;
        bool saved=storeNetwork(ssid,password);
        if(!saved) { Serial.println("NVS write failed"); return; }
        Serial.println("WIFI saved");
        if(launched) { Serial.flush(); ESP.restart(); }
        else connect();
    }
}
void console() {
    static char buf[112];
    static unsigned used=0;
    static bool overflow=false;
    for(int i=0;i<96 && Serial.available();++i) {
        int c=Serial.read();
        if(c=='\r') continue;
        if(c=='\n') {
            if(!overflow) { buf[used]=0; command(buf); }
            memset(buf,0,sizeof buf); used=0; overflow=false;
        } else if(used+1<sizeof buf) buf[used++]=char(c);
        else overflow=true;
    }
}
void begin() {
    Serial.setRxBufferSize(24576);
    Serial.begin(115200);
    delay(200);
    Serial.println("BlueTalk P4X / 1.4.3 / Xiaozhi " XIAOZHI_ARDUINO_VERSION);
    initView();
    initWifiEvents();
    bool setupOnce=false;
    Preferences p;
    volume::set(60);
    if(p.begin("blue-talk",false)) {
        volume::load(p);
        usbMode=p.getBool("usbOnce",false);
        if(usbMode) p.remove("usbOnce");
        if(!usbMode && codecOK) front::begin(p);
        setupOnce=p.getBool("setupOnce",false);
        if(setupOnce) p.remove("setupOnce");
        p.end();
    }
    if(usbMode) {
        show(Phase::Service); lastHost=millis(); usbHello();
    } else if(setupOnce) netui::open();
    else if (digitalRead(35)==HIGH) connect();
    report();
}
void tick() {
    checkStaAddress();
    volume::persist();
    if(netui::active()) {
        if(netui::page==netui::Page::Voice && launched) assistant.loop(12);
        console();
        input();
        render();
        netui::poll();
        delay(1);
        return;
    }
    if(usbMode && millis()-lastHost>60000) ESP.restart();
    if(usbMode && wired.ready()) {
        const auto previous=wired.state();
        wired.loop();
        // Unlike ClientRuntime, the USB owner has no audio event notifier.
        // Service staged frames after hello and before drawing the next pose.
        if(previous==State::Connecting && wired.state()==State::Listening) wired.loop();
        if(usbTap) { usbTap=false; tap(false); }
        if(usbStop) { usbStop=false; tap(true); }
        if(usbStats) { usbStats=false; performance(); report(); }
        if(phase==Phase::Speak && wired.state()==State::Listening && audio.playbackIdle()) show(Phase::Listen);
        if(phase==Phase::Think && millis()-phaseSince>15000) show(Phase::Listen);
    } else if(launched) {
        assistant.loop(12);
        if(assistant.ready()) {
            static bool closingOffline=false;
            if(WiFi.status()!=WL_CONNECTED) {
                if(assistant.runtime().state()!=State::Idle && !closingOffline)
                    closingOffline=assistant.requestCloseSession();
                show(Phase::Wifi);
            } else {
                closingOffline=false;
                if(phase==Phase::Wifi && assistant.runtime().state()==State::Idle) show(Phase::Ready);
            }
        }
        static uint32_t lastIntent=0;
        bool canWake=phase==Phase::Ready && assistant.ready() &&
            assistant.runtime().state()==State::Idle && millis()-phaseSince>1000 &&
            millis()-lastIntent>1800 && audio.playbackIdle();
        front::arm(canWake);
        if(canWake && front::armed.load() && front::trigger.exchange(false)) {
            lastIntent=millis();
            Serial.println("VOICE wake");
            tap(false);
        }
        if (phase==Phase::Speak && assistant.ready() && assistant.runtime().state()==State::Listening &&
            audio.playbackIdle()) show(Phase::Listen);
        if (phase==Phase::Think && millis()-phaseSince>15000) show(Phase::Listen);
    } else echo.poll();
    if(!wired.ready()) console();
    input();
    render();
    delay(1);
}
}

