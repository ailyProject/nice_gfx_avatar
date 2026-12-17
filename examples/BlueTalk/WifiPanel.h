#pragma once
#include "NetworkFont.h"

namespace blue {
void connect();
extern bool launched;

// Commit SSID and password together, including for an open network.
struct NetworkProfile {
    char ssid[33]{};
    char pass[64]{};
};
NetworkProfile readNetwork() {
    NetworkProfile n{};
    Preferences prefs;
    if (prefs.begin("blue-talk",true)) {
        if (prefs.getBytesLength("network")==sizeof(n)) {
            prefs.getBytes("network",&n,sizeof(n));
            n.ssid[32]=0;
            n.pass[63]=0;
        } else {
            prefs.getString("ssid",n.ssid,sizeof(n.ssid));
            prefs.getString("pass",n.pass,sizeof(n.pass));
        }
        prefs.end();
    }
    return n;
}
bool storeNetwork(const char* ssid,const char* pass) {
    NetworkProfile n{};
    if (!*ssid || strlen(ssid)>32 || strlen(pass)>63) return false;
    Preferences prefs;
    if (!prefs.begin("blue-talk",false)) return false;
    strcpy(n.ssid,ssid);
    strcpy(n.pass,pass);
    bool ok=prefs.putBytes("network",&n,sizeof(n))==sizeof(n);
    if (ok) {
        if (prefs.isKey("pass")) prefs.remove("pass");
        if (prefs.isKey("ssid")) prefs.remove("ssid");
    }
    prefs.end();
    return ok;
}

namespace netui {
constexpr uint16_t ink=0x116d, blueInk=0x1bdb, paper=0xf79f, tint=0xe71f,
                   muted=0x536f, white=0xffff, green=0x0470, errorInk=0xb9c7;
constexpr int rows=4;
struct AccessPoint { String name; int signal; bool secure; };
AccessPoint networks[40];
enum class Page { Closed, List, Edit, Joining, Success, Voice };
String draft;
bool wakeOn=false,live=false;
void voiceSettings();
Page page=Page::Closed;
enum class Keyboard { Lower, Upper, Symbols };
Keyboard keyboard=Keyboard::Lower;
int count=0, first=0;
bool scanning=false, preparing=false, refresh=false, tryNext=false, changed=false;
bool hidden=true, editingName=false, requirePassword=false, closing=false;
uint32_t since=0;
String saved, name, password;
const char16_t* message=nullptr;
int fingerX=-1, fingerY=-1;
bool active() {return page!=Page::Closed;}
void clearPassword() {
    for (size_t i=0;i<password.length();++i) password.setCharAt(i,' ');
    password.clear();
    hidden=true;
}
void open() {
    front::arm(false);
    saved=readNetwork().ssid;
    name=saved;
    clearPassword();
    page=Page::List;
    first=count=0;
    preparing=refresh=true;
    changed=closing=tryNext=false;
    message=nullptr;
    if (assistant.ready()) assistant.requestCloseSession();
    Serial.println("NET setup");
}
void voiceSettings() {
    front::arm(false);
    draft=front::word;
    wakeOn=front::enabled && front::wakeReady;
    live=front::duplex;
    page=Page::Voice;
    keyboard=Keyboard::Lower;
    message=nullptr;
    closing=preparing=refresh=scanning=changed=false;
    if(assistant.ready()) assistant.requestCloseSession();
}
void finish() {
    clearPassword();
    page=Page::Closed;
    WiFi.setAutoReconnect(true);
    if (changed) {
        // Reinitialize the assistant and its transport with the committed profile.
        ESP.restart();
        return;
    }
    show(Phase::Setup);
    connect();
}
void back() {
    if(page==Page::Voice) {page=Page::Closed;message=nullptr;return;}
    if (page==Page::Success) return;
    if (page==Page::Joining) {
        tryNext=false;
        if (changed) WiFi.disconnectAsync();
        page=Page::Edit;
        message=nullptr;
        return;
    }
    clearPassword();
    if (page==Page::Edit) {
        page=Page::List;
        message=nullptr;
    } else {
        closing=true;
        refresh=false;
    }
}
void edit(const String& ssid,bool secure) {
    name=ssid;
    requirePassword=secure;
    editingName=!name.length();
    clearPassword();
    keyboard=Keyboard::Lower;
    page=Page::Edit;
    message=nullptr;
}
void collect(int total) {
    count=first=0;
    for(int i=0;i<total && i<256 && count<40;++i) {
        String s=WiFi.SSID(i);
        if (!s.length() || s.length()>32) continue;
        int j=0;
        while (j<count && networks[j].name!=s) ++j;
        if (j==count) networks[count++]={s,WiFi.RSSI(i),WiFi.encryptionType(i)!=WIFI_AUTH_OPEN};
    }
    WiFi.scanDelete();
    scanning=false;
    Serial.printf("NET scan result=%d unique=%d\n",total,count);
}
void submit() {
    if (name.isEmpty()) { editingName=true; message=u"请输入热点名称"; return; }
    if ((requirePassword || password.length()) && password.length()<8) {
        editingName=false;
        message=u"密码至少8位";
        return;
    }
    hidden=true;
    message=nullptr;
    page=Page::Joining;
    tryNext=true;
    refresh=false;
}
void poll() {
    if (!active() || page==Page::Voice) return;
    if (preparing) {
        // Release Wi-Fi ownership before the scan, even during bootstrap retries.
        if (launched && !assistant.end(10)) return;
        launched=false;
        if (closing) { finish(); return; }
        WiFi.persistent(false);
        WiFi.setAutoReconnect(false);
        if (WiFi.mode(WIFI_STA) && WiFi.status()!=WL_CONNECTED) WiFi.disconnectAsync();
        preparing=false;
        since=millis();
    }
    if (scanning) {
        const int n=WiFi.scanComplete();
        if (n==WIFI_SCAN_RUNNING) return;
        collect(n);
    }
    if (closing) { finish(); return; }
    if (refresh && millis()-since>=300) {
        refresh=false;
        WiFi.setScanTimeout(15000);
        int result=WiFi.scanNetworks(true,false,false,160);
        if (result==WIFI_SCAN_RUNNING) scanning=true;
        else collect(result);
    }
    if (page==Page::Success && millis()-since>1400) {finish();return;}
    if (page!=Page::Joining) return;
    if (tryNext) {
        tryNext=false;
        changed=true;
        WiFi.disconnect(false,false,1000);
        WiFi.begin(name.c_str(),password.c_str());
        since=millis();
        Serial.println("NET testing");
        return;
    }
    if (WiFi.status()==WL_CONNECTED && WiFi.SSID()==name && uint32_t(WiFi.localIP())!=0) {
        if (storeNetwork(name.c_str(),password.c_str())) {
            clearPassword();
            page=Page::Success;
            since=millis();
            Serial.println("NET connected and saved");
            return;
        }
        message=u"保存失败";
    } else if (millis()-since>=23000) {
        message=u"请检查热点或密码";
    } else return;
    WiFi.disconnectAsync();
    Serial.println("NET failed, profile retained");
    page=Page::Edit;
}

// One grid for drawing and hit testing. All offsets use the 640 x 384 canvas.
struct Box {
    int x,y,w,h;
    bool contains(int px,int py) const {
        return px>=x && px<x+w && py>=y && py<y+h;
    }
    int cx() const {return x+w/2;}
    int cy() const {return y+h/2;}
};
constexpr Box backBox{12,8,84,44}, refreshBox{528,8,100,44},
              currentBox{16,60,608,52}, manualBox{16,328,200,48},
              prevBox{316,328,94,48}, nextBox{534,328,90,48},
              nameBox{16,58,608,43}, passBox{16,105,510,43}, eyeBox{530,105,94,43},
              joinBox{516,8,108,44};
Box row(int i) {return {16,118+51*i,608,48};}
constexpr Box shiftBox{10,335,106,44}, symbolBox{120,335,104,44},
              spaceBox{228,335,168,44}, clearBox{400,335,108,44}, deleteBox{512,335,118,44};
const char* keys(int i) {
    static const char* const keymap[][4]={
        {"1234567890","qwertyuiop","asdfghjkl","zxcvbnm.-_"},
        {"1234567890","QWERTYUIOP","ASDFGHJKL","ZXCVBNM.-_"},
        {"!@#$%^&*()","-_=+[]{}|\\",";:'\",.<>/?","~\x60"}
    };
    return keymap[int(keyboard)][i];
}
Box key(int i,int j) {
    int width=std::min(100,620/int(strlen(keys(i))));
    return {(W-width*int(strlen(keys(i))))/2+j*width,153+i*45,width,45};
}
constexpr Box wakeBox{16,56,295,44},duplexBox{329,56,295,44};
void voiceHit(int x,int y) {
    message=nullptr;
    if(joinBox.contains(x,y)) {
        draft.trim();
        if(wakeOn && (!front::wakeReady || !front::valid(draft.c_str()))) {
            message=u"请检查输入";
            return;
        }
        Preferences pref;
        bool ok=pref.begin("blue-talk",false) &&
            (!wakeOn || pref.putString("wakeWord",draft)==draft.length()) &&
            pref.putBool("wakeOn",wakeOn) && pref.putBool("duplexV2",live);
        pref.end();
        if(ok) ESP.restart();
        else message=u"保存失败";
    } else if(wakeBox.contains(x,y)) {
        if(front::wakeReady) wakeOn=!wakeOn;
        else message=u"启动失败";
    } else if(duplexBox.contains(x,y)) live=!live;
    else if(clearBox.contains(x,y)) draft.clear();
    else if(deleteBox.contains(x,y)) {
        if(draft.length()) draft.remove(draft.length()-1);
    } else if(shiftBox.contains(x,y)) draft=front::defaultWord;
    else if(symbolBox.contains(x,y)) draft="ni hao xiao lan";
    else if(draft.length()<sizeof(front::word)-1) {
        if(spaceBox.contains(x,y) && draft.length() && !draft.endsWith(" ")) draft+=' ';
        for(int r=1;r<4;r++) for(int j=0;keys(r)[j];j++) {
            const char c=keys(r)[j];
            if(c>='a' && c<='z' && key(r,j).contains(x,y)) draft+=c;
        }
    }
}
void hit(int x,int y) {
    if (closing || page==Page::Success) return;
    if (backBox.contains(x,y)) {back();return;}
    if (page==Page::Voice) {voiceHit(x,y);return;}
    if (page==Page::List) {
        if (manualBox.contains(x,y)) edit("",false);
        else if (currentBox.contains(x,y) && saved.length()) edit(saved,false);
        else if (refreshBox.contains(x,y) && !scanning) {refresh=true;count=first=0;}
        else if (prevBox.contains(x,y) && first>=rows) first-=rows;
        else if (nextBox.contains(x,y) && first+rows<count) first+=rows;
        else for(int i=0;i<rows && first+i<count;++i) {
            const auto& ap=networks[first+i];
            if (row(i).contains(x,y)) {edit(ap.name,ap.secure); break;}
        }
        return;
    }
    if (page!=Page::Edit) return;
    message=nullptr;
    String& field=editingName?name:password;
    if (joinBox.contains(x,y)) submit();
    else if (nameBox.contains(x,y)) editingName=true;
    else if (passBox.contains(x,y)) editingName=false;
    else if (eyeBox.contains(x,y)) hidden=!hidden;
    else if (shiftBox.contains(x,y)) keyboard=keyboard==Keyboard::Upper?Keyboard::Lower:Keyboard::Upper;
    else if (symbolBox.contains(x,y)) keyboard=keyboard==Keyboard::Symbols?Keyboard::Lower:Keyboard::Symbols;
    else if (clearBox.contains(x,y)) {
        if (editingName) { name.clear(); requirePassword=false; }
        else clearPassword();
    }
    else if (deleteBox.contains(x,y)) {
        int i=int(field.length())-1;
        while (i>0 && (field[i]&0xc0)==0x80) --i;
        if(i>=0) {
            field.remove(i);
            if (editingName) requirePassword=false;
        }
    } else {
        char c=spaceBox.contains(x,y)?' ':0;
        for(int i=0;i<4;++i)
            for(int j=0;keys(i)[j];++j)
                if (key(i,j).contains(x,y)) c=keys(i)[j];
        if (!c) return;
        if (field.length()<(editingName?32:63)) {
            field+=c;
            if(editingName) requirePassword=false;
        }
        else message=editingName?u"名称最多32字节":u"密码最多63字节";
    }
}

void panel(uint16_t* pixels,Box box,uint16_t fill,int radius=9) {
    for(int y=0;y<box.h;++y) {
        int v=radius-std::min(y,box.h-1-y);
        int inset=v>0?radius-int(sqrtf(radius*radius-v*v)):0;
        std::fill_n(pixels+(box.y+y)*W+box.x+inset,box.w-inset*2,fill);
    }
}
void button(uint16_t* pixels,Box b,const char16_t* title,uint16_t fill=white,uint16_t fg=ink) {
    if (b.contains(fingerX,fingerY)) {fill=blueInk;fg=white;}
    panel(pixels,b,fill);
    label(pixels,title,b.cx(),b.cy()-12,fg);
}
void signal(uint16_t* p,int x,int y,int strength,uint16_t color) {
    for (int i=0;i<4;++i) {
        int h=5+5*i;
        panel(p,{x+i*6,y+10-h,4,h},i<strength?color:0xcedc,1);
    }
}
int bars(int rssi) {return rssi>=-55?4:rssi>=-67?3:rssi>=-80?2:1;}
void networkText(uint16_t* pixels,const String& s,int left,int cy,int limit,bool mask=false) {
    char16_t chars[64]{};
    int n=0, width=0;
    auto b=reinterpret_cast<const unsigned char*>(s.c_str());
    while (*b && n<63) {
        unsigned c=*b++;
        if (c>=128) {
            int bytes=c<0xc0?0:c<0xe0?1:c<0xf0?2:3;
            c=bytes?c&(0x3f>>bytes):'?';
            while(bytes-->0) {
                if ((*b&0xc0)!=0x80) {c='?';break;}
                c=(c<<6)|(*b++&63);
            }
        }
        if (mask) c='*';
        chars[n++]=c<32 || c>65535?'?':c;
        width+=c<128?13:18;
    }
    int start=0;
    while(width>limit && start<n) width-=chars[start++]<128?13:18;
    for (int i=start;i<n;++i) {
        const auto c=chars[i];
        if (c>=128) {
            auto g=std::lower_bound(std::begin(networkFont),std::end(networkFont),c,
                [](const HanGlyph& a,char16_t code){return a.code<code;});
            if(g!=std::end(networkFont) && g->code==c) {
                for(int j=0;j<256;++j)
                    if(g->mask[j/8]&(128>>(j%8))) pixels[(cy-8+j/16)*W+left+j%16]=ink;
            } else label(pixels,u"?",left+8,cy-12,muted);
            left+=18;
        } else {
            const char16_t single[]={c,0};
            if(mask) capsule(pixels,left+6,cy,8,8,ink);
            else label(pixels,single,left+6,cy-12,ink);
            left+=13;
        }
    }
}
void drawList(uint16_t* p) {
    const bool busy=refresh || scanning || preparing;
    label(p,u"Wi-Fi 设置",320,18,ink);
    button(p,refreshBox,busy?u"扫描中":u"刷新",tint,blueInk);
    bool connected=!preparing && WiFi.status()==WL_CONNECTED && !changed;
    panel(p,currentBox,0xe6df);
    label(p,connected?u"已连接":u"已保存",70,74,connected?green:blueInk);
    if (saved.length()) {
        networkText(p,saved,128,86,410);
        label(p,u"修改",578,74,blueInk);
    } else label(p,u"未设置",178,74,muted);
    for (int i=0;i<rows && first+i<count;++i) {
        Box b=row(i);
        auto& ap=networks[first+i];
        panel(p,b,b.contains(fingerX,fingerY)?tint:white);
        signal(p,36,b.cy(),bars(ap.signal),blueInk);
        networkText(p,ap.name,82,b.cy(),422);
        label(p,ap.secure?u"加密":u"开放",540,b.cy()-12,muted);
        label(p,u">",597,b.cy()-12,blueInk);
    }
    if (!count) label(p,busy?u"正在扫描附近热点":u"未找到热点",320,203,muted);
    button(p,manualBox,u"手动添加",blueInk,white);
    if (count>rows) {
        button(p,prevBox,u"上页",white,first?ink:muted);
        button(p,nextBox,u"下页",white,first+rows<count?ink:muted);
        String pages=String(first/rows+1)+"/"+String((count+rows-1)/rows);
        networkText(p,pages,472-int(pages.length())*6,352,85);
    }
}
void drawEdit(uint16_t* p) {
    label(p,message?message:u"连接热点",310,18,message?errorInk:ink);
    button(p,joinBox,u"连接",blueInk,white);
    for(int i=0;i<2;++i) {
        bool focus=editingName==(i==0);
        Box b=i?passBox:nameBox;
        panel(p,b,focus?blueInk:0xd6fd);
        panel(p,{b.x+2,b.y+2,b.w-4,b.h-4},white,7);
        label(p,i?u"密码":u"名称",57,b.cy()-12,focus?blueInk:muted);
        const String& s=i?password:name;
        if (s.isEmpty()) {
            if(!i) label(p,u"输入热点名称",164,b.cy()-12,muted);
            else if (requirePassword) label(p,u"输入密码",143,b.cy()-12,muted);
            else label(p,u"开放热点无需密码",184,b.cy()-12,muted);
        } else networkText(p,s,101,b.cy(),b.w-103,i && hidden);
    }
    button(p,eyeBox,hidden?u"显示":u"隐藏",tint,blueInk);
    for(int i=0;i<4;++i) for (int j=0;keys(i)[j];++j) {
        Box b=key(i,j);
        char16_t glyph[]={char16_t(keys(i)[j]),0};
        button(p,{b.x+2,b.y+2,b.w-4,b.h-4},glyph);
    }
    button(p,shiftBox,keyboard==Keyboard::Upper?u"小写":u"大写",tint,blueInk);
    button(p,symbolBox,keyboard==Keyboard::Symbols?u"字母":u"符号",tint,blueInk);
    button(p,spaceBox,u"空格");
    button(p,clearBox,u"清空",tint,blueInk);
    button(p,deleteBox,u"删除",tint,blueInk);
}
void drawVoice(uint16_t* p) {
    if(message) label(p,message,316,18,errorInk);
    else networkText(p,"语音设置",284,30,130);
    button(p,joinBox,u"保存",blueInk,white);
    panel(p,wakeBox,wakeOn?0xcefb:white);
    panel(p,duplexBox,live?0xcefb:white);
    networkText(p,!front::wakeReady?"唤醒模型未加载":wakeOn?"语音唤醒   已开启":"语音唤醒   已关闭",83,78,218);
    networkText(p,live?"全双工   已开启":"全双工   已关闭",411,78,205);
    panel(p,{16,106,608,42},white);
    networkText(p,draft,31,127,570);
    networkText(p,"输入 3 至 8 个拼音  空格分开  保存后重启",112,175,520);
    for(int r=1;r<4;r++) for(int j=0;keys(r)[j];j++) {
        if(keys(r)[j]<'a' || keys(r)[j]>'z') continue;
        Box b=key(r,j);
        char16_t glyph[]={char16_t(keys(r)[j]),0};
        button(p,{b.x+2,b.y+2,b.w-4,b.h-4},glyph);
    }
    button(p,shiftBox,u"小蓝小蓝",tint,blueInk);
    panel(p,symbolBox,tint);
    networkText(p,"你好小蓝",136,357,82);
    button(p,spaceBox,u"空格");
    button(p,clearBox,u"清空",tint,blueInk);
    button(p,deleteBox,u"删除",tint,blueInk);
}
void draw(uint16_t* p) {
    std::fill_n(p,W*H,paper);
    if (page!=Page::Success) button(p,backBox,page==Page::Joining?u"取消":u"返回");
    if (closing) label(p,u"正在返回",320,180,ink);
    else if (page==Page::Voice) drawVoice(p);
    else if (page==Page::List) drawList(p);
    else if (page==Page::Edit) drawEdit(p);
    else {
        const bool done=page==Page::Success;
        panel(p,{64,92,512,200},white,18);
        signal(p,309,135,done?4:1+(millis()/280)%4,done?green:blueInk);
        label(p,done?u"已连接并保存":u"正在连接热点",320,177,done?green:blueInk);
        networkText(p,name,320-int(name.length())*6,235,425);
    }
}
} // namespace netui
} // namespace blue


