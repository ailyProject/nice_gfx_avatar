#pragma once
#include <mbedtls/base64.h>

namespace blue {
// Optional serial WebSocket relay. The host only opens the official provisioned
// endpoint. Audio stays Opus on the wire. The board owns the Xiaozhi session.
bool usbMode=false;
uint32_t lastHost=0; bool usbTap=false,usbStop=false,usbStats=false;
class UsbTransport final : public xiaozhi::Transport {
    xiaozhi::TransportCallbacks cb;
    bool opened=false, pending=false;
    uint8_t payload[8193];
    char line[11000];
    size_t used=0;
    bool overflow=false;
    bool send(char kind,const uint8_t* data,size_t n) {
        if(!opened || n>8192) return false;
        // Independent TX storage allows a response from a callback.
        static unsigned char encoded[10932];
        size_t k=0;
        if(mbedtls_base64_encode(encoded,sizeof(encoded),&k,data,n)) return false;
        Serial.printf("@%c%s\n",kind,reinterpret_cast<char*>(encoded));
        return true;
    }
    void receive(){
        if(line[0]!='@') return;
        lastHost=millis();
        if(!strcmp(line,"@P")) return;
        if(!strcmp(line,"@tap")) {usbTap=true; return;}
        if(!strcmp(line,"@stop")) {usbStop=true; return;}
        if(!strcmp(line,"@stats")) {usbStats=true; return;}
        if(!strcmp(line,"@frame")) {snapshot=true; return;}
        if(!strcmp(line,"@X")) {
            bool active=opened||pending;
            opened=pending=false;
            if(active && cb.on_close) cb.on_close();
        } else if(!strcmp(line,"@O") && pending) {
            opened=true; pending=false;
            if(cb.on_open) cb.on_open();
        } else if(opened && (line[1]=='B' || line[1]=='T')) {
            size_t n=0;
            if(mbedtls_base64_decode(payload,sizeof(payload)-1,&n,
                reinterpret_cast<uint8_t*>(line+2),strlen(line+2))) return;
            if(line[1]=='B' && n<=4112 && cb.on_binary) cb.on_binary(payload,n);
            if(line[1]=='T' && cb.on_text) cb.on_text(payload,n);
        }
    }
public:
    void setCallbacks(xiaozhi::TransportCallbacks next) override {cb=std::move(next);}
    bool asynchronous() const override {return true;}
    bool connected() const override {return opened;}
    bool connect(const xiaozhi::TransportRequest&) override {
        close(); pending=true; Serial.println("@C"); return true;
    }
    bool sendText(const uint8_t* p,size_t n) override {return send('T',p,n);}
    bool sendBinary(const uint8_t* p,size_t n) override {return send('B',p,n);}
    void close() override {
        if(opened || pending) Serial.println("@X");
        opened=pending=false;
    }
    void loop() override {
        for(int i=0;i<12288 && Serial.available();++i) {
            int c=Serial.read();
            if(c=='\r') continue;
            if(c=='\n') {
                line[used]=0;
                if(!overflow && used) receive();
                used=0; overflow=false;
            } else if(used+1<sizeof line) line[used++]=char(c);
            else overflow=true;
        }
    }
} usb;
xiaozhi::Client wired(usb);
void usbHello() {
    Serial.printf("@ID %s %s %s\n",xiaozhi::Esp32Identity::deviceId().c_str(),
        xiaozhi::Esp32Identity::persistentClientId().c_str(),xiaozhi::Esp32Identity::firmwareVersion().c_str());
}
}

