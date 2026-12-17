#include "NiceGfxAvatar.h"
#include "storage.h"
#include <cstdlib>
#include <cstring>

namespace nice_gfx_avatar {
namespace {
bool unpackPortrait(const std::uint8_t* src, std::size_t size, std::uint8_t* dst, std::size_t packBytes) {
    const auto* end=src+size;
    auto* next=dst;
    auto* limit=dst+packBytes;
    auto length=[&](unsigned nibble,std::size_t& n){
        n=nibble;
        if(nibble==15){
            unsigned extension;
            do {
                if(src==end)return false;
                extension=*src++; n+=extension;
            }while(extension==255);
        }
        return true;
    };
    while(src<end){
        const unsigned token=*src++;
        std::size_t n;
        if(!length(token>>4,n) || n>std::size_t(end-src) || n>std::size_t(limit-next))return false;
        std::memcpy(next,src,n);next+=n;src+=n;
        if(src==end)return next==limit;
        if(end-src<2)return false;
        const unsigned distance=src[0]+256u*src[1];src+=2;
        if(!distance || distance>std::size_t(next-dst) || !length(token&15,n))return false;
        n+=4;
        if(n>std::size_t(limit-next))return false;
        // Matches can overlap the bytes being produced.
        auto* match=next-distance;
        while(n--)*next++=*match++;
    }
    return false;
}
}

bool NiceGfxAvatar::loadCompressedCharacter(const std::uint8_t* data, std::size_t size,
                                           std::size_t packBytes, int background) {
    if (!data || !size || packBytes < 36 || background < -1 || background > 0xffff) return false;
    auto* bytes=static_cast<std::uint8_t*>(allocateAvatarStorage(packBytes));
    if(!bytes)return false;
    if(unpackPortrait(data,size,bytes,packBytes)){
        if (background >= 0) {
            bytes[10]=std::uint8_t(background);bytes[11]=std::uint8_t(background>>8);
        }
        if(load(bytes,packBytes)){
            ownedBytes_=bytes;
            photoBackdrop_=background;
            return true;
        }
    }
    std::free(bytes);
    return false;
}
}
