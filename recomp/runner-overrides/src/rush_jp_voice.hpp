#pragma once
// Windows optional voice-only overlay. All replacement samples come from
// the local user's verified Japanese cartridge, never from this source tree.
#include <algorithm>
#include <array>
#include <cstdint>
#include <fstream>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>
#include <cstring>
#include "sha1.h"
namespace rush_jp_voice {
using Bytes=std::vector<uint8_t>;
inline constexpr size_t legacy_pack_size=2364060;
inline constexpr size_t pack_size=2399756;
inline constexpr uint32_t legacy_count=424, title_count=425;
inline constexpr char legacy_pack_sha1[]="bfad727f94f105796ef3a279d1c92249fba77f7f";
inline constexpr char pack_sha1[]="1f558f7fb2220dde9bf5523bc53300eff9bd31ca";
inline void require(bool b) {if(!b) throw std::runtime_error("Invalid voice overlay structure");}
inline uint32_t u32(const Bytes& b,size_t i) {
    require(i<=b.size() && b.size()-i>=4);
    return uint32_t(b[i])|uint32_t(b[i+1])<<8|uint32_t(b[i+2])<<16|uint32_t(b[i+3])<<24;
}
inline void put(Bytes& b,size_t i,uint32_t v) {
    require(i<=b.size() && b.size()-i>=4);
    for(unsigned j=0;j<4;j++)b[i+j]=uint8_t(v>>(8*j));
}
inline bool magic(const Bytes& b,size_t i,const char* tag) {return i<=b.size() && b.size()-i>=4 && !std::memcmp(b.data()+i,tag,4);}
inline Bytes part(const Bytes& b,size_t a,size_t z) {require(a<=z&&z<=b.size());return Bytes(b.begin()+a,b.begin()+z);}
inline void align(Bytes& b,size_t a){b.resize((b.size()+a-1)&~(a-1),0);}
inline Bytes load(const char* path){
    std::ifstream f(path,std::ios::binary|std::ios::ate);
    if(!f)return {};
    const auto length=f.tellg();
    const bool legacy=length==std::streamoff(legacy_pack_size);
    if(!legacy&&length!=std::streamoff(pack_size))return {};
    Bytes b(legacy?legacy_pack_size:pack_size);f.seekg(0);
    if(!f.read(reinterpret_cast<char*>(b.data()),b.size()))return {};
    if(gba::sha1(b.data(),b.size()).hex()!=(legacy?legacy_pack_sha1:pack_sha1))return {};
    if(!magic(b,0,"RJV1")||u32(b,4)!=(legacy?legacy_count:title_count))return {};
    return b;
}
inline uint32_t reference_count(const char* path="voice-jp.rjv"){
    const auto b=load(path);return b.empty()?0:u32(b,4);
}
inline bool available(const char* path="voice-jp.rjv"){return reference_count(path)!=0;}
using Samples=std::map<uint32_t,Bytes>;
using Waves=std::map<uint32_t,Samples>;
inline Bytes wave(const Bytes& w,const Samples& changes,size_t& used) {
    require(magic(w,0,"SWAR")&&magic(w,16,"DATA")&&u32(w,8)==w.size());
    uint32_t n=u32(w,0x38);
    require(n>0&&n<100000&&0x3c+4ull*n<=w.size());
    const size_t first=u32(w,0x3c);
    require(first>=0x3c+4ull*n&&first<=w.size());
    Bytes out=part(w,0,first);
    for(uint32_t i=0;i<n;++i) {
        const size_t a=u32(w,0x3c+4*i), z=i+1<n?u32(w,0x40+4*i):w.size();
        require(a>=first&&a<z&&z<=w.size());
        put(out,0x3c+4*i,uint32_t(out.size()));
        auto it=changes.find(i);
        if(it==changes.end())out.insert(out.end(),w.begin()+a,w.begin()+z);
        else {out.insert(out.end(),it->second.begin(),it->second.end());++used;}
    }
    put(out,8,uint32_t(out.size()));put(out,20,uint32_t(out.size()-16));
    return out;
}
inline Bytes sdat(const Bytes& s,const Waves& changes,size_t& used){
    require(magic(s,0,"SDAT")&&u32(s,8)==s.size());
    uint32_t fat=u32(s,32),fio=u32(s,40);
    require(magic(s,fat,"FAT ")&&magic(s,fio,"FILE"));
    uint32_t n=u32(s,fat+8);
    require(n&&n<100000&&size_t(fat)+12+16ull*n<=fio);
    size_t first=u32(s,fat+12);
    require(first>=fio+12&&first<=s.size()&&(first%32)==0);
    Bytes out=part(s,0,first);
    size_t prev=first;
    for(uint32_t i=0;i<n;++i){
        size_t e=fat+12+16*i,a=u32(s,e),z=a+u32(s,e+4);
        require(a>=prev&&z>=a&&z<=s.size()&&a%32==0);prev=z;
        align(out,32);put(out,e,uint32_t(out.size()));
        auto it=changes.find(i);
        if(it==changes.end())out.insert(out.end(),s.begin()+a,s.begin()+z);
        else {
            Bytes w=wave(part(s,a,z),it->second,used);
            put(out,e+4,uint32_t(w.size()));out.insert(out.end(),w.begin(),w.end());
        }
    }
    align(out,32);
    put(out,8,uint32_t(out.size()));put(out,44,uint32_t(out.size()-fio));put(out,fio+4,uint32_t(out.size()-fio));
    return out;
}
inline bool apply(Bytes& rom,const std::string& identity,const char* path,std::string& error,size_t* applied=nullptr) {
    if(applied)*applied=0;
    try {
        require(identity=="bc617530bb9b6e4179f2e54d7816c38676812dde");
        Bytes pack=load(path);
        if(pack.empty()){error="No verified Japanese voice import";return false;}
        const auto count=u32(pack,4);
        require(magic(pack,0,"RJV1")&&(count==legacy_count||count==title_count));
        std::map<uint32_t,Waves> overlay;
        size_t pos=8;
        for(unsigned i=0;i<count;++i){
            uint32_t id=u32(pack,pos), archive=u32(pack,pos+4), sample=u32(pack,pos+8), size=u32(pack,pos+12);pos+=16;
            require(id>=1965&&id<=1997&&size&&size<=pack.size()-pos);
            require(overlay[id][archive].emplace(sample,part(pack,pos,pos+size)).second);pos+=size;
        }
        require(pos==pack.size());
        size_t fat=u32(rom,0x48), nf=u32(rom,0x4c)/8;
        require(nf>1997&&fat+nf*8<=rom.size());
        struct File{uint32_t id;size_t start,end;};
        std::vector<File> files;
        for(uint32_t id=1965;id<=1997;id++){
            size_t a=u32(rom,fat+8*id),z=u32(rom,fat+8*id+4);
            require(a<z&&z<=rom.size()&&magic(rom,a,"SDAT")&&(a%512)==0);
            files.push_back({id,a,z});
        }
        std::sort(files.begin(),files.end(),[](auto& a,auto& b){return a.start<b.start;});
        const size_t begin=files.front().start, end=files.back().end;
        require(begin==0x171e600&&end==0x372ca40);
        for(size_t id=0;id<nf;++id)if(id<1965||id>1997){
            size_t a=u32(rom,fat+8*id),z=u32(rom,fat+8*id+4);
            require(a<=z&&(z<=begin||a>=end||a==z));
        }
        Bytes region;region.reserve(end-begin);
        std::array<std::pair<size_t,size_t>,33> positions{};
        size_t used=0,prev=begin;
        for(auto& f:files){
            require(f.start>=prev);prev=f.end;
            align(region,512);
            const size_t a=region.size()+begin;
            auto it=overlay.find(f.id);
            if(it==overlay.end())region.insert(region.end(),rom.begin()+f.start,rom.begin()+f.end);
            else {Bytes b=sdat(part(rom,f.start,f.end),it->second,used);region.insert(region.end(),b.begin(),b.end());}
            positions[f.id-1965]={a,region.size()+begin};
        }
        require(used==count&&region.size()<=end-begin);
        // All verification and allocation complete before touching the loaded ROM.
        std::copy(region.begin(),region.end(),rom.begin()+begin);
        std::fill(rom.begin()+begin+region.size(),rom.begin()+end,0);
        for(size_t n=0;n<positions.size();n++){
            put(rom,fat+8*(1965+n),uint32_t(positions[n].first));
            put(rom,fat+8*(1965+n)+4,uint32_t(positions[n].second));
        }
        if(applied)*applied=used;
        return true;
    } catch(const std::exception& e){error=e.what();return false;}
}
}
