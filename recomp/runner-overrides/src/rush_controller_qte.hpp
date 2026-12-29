#pragma once
// Controller accessibility: adjust only original native balloon-pattern time
// limits in the already verified, in-memory Sonic Rush USA cartridge copy.
// No copyrighted asset bytes are bundled, no save or guest state is written.
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>
namespace rush_qte {
inline std::uint32_t u32(const std::vector<std::uint8_t>& rom,std::size_t p){
    return std::uint32_t(rom[p])|(std::uint32_t(rom[p+1])<<8)|(std::uint32_t(rom[p+2])<<16)|(std::uint32_t(rom[p+3])<<24);
}
inline bool apply(std::vector<std::uint8_t>& rom,const std::string& verified_sha1){
    constexpr std::size_t romSize=0x4000000, fileId=1998, fatEntry=0x1bd070;
    constexpr std::size_t start=0x3732800,end=0x3732c20,records=26;
    static_assert(end-start==16+40*records,"SSD record size");
    if(rom.size()!=romSize||verified_sha1!="bc617530bb9b6e4179f2e54d7816c38676812dde"||
       std::size_t(u32(rom,0x48))+fileId*8!=fatEntry||u32(rom,0x4c)<(fileId+1)*8||
       u32(rom,fatEntry)!=start||u32(rom,fatEntry+4)!=end)return false;
    if(u32(rom,start)!=0x20445353u||u32(rom,start+4)!=0x20202020u||u32(rom,start+8)!=16||u32(rom,start+12)!=records)return false;
    std::uint64_t h=14695981039346656037ull;
    for(std::size_t i=start;i<end;++i)h=(h^rom[i])*1099511628211ull;
    if(h!=0xa61f7c87caf56558ull)return false;
    // Validate every record before changing any one of them. Limits are native
    // halfwords at +0x20, used by the validator, countdown UI and native rank.
    for(std::size_t i=0;i<records;++i){
        const auto at=start+16+i*40+32;const auto raw=u32(rom,at);
        const unsigned limit=raw&65535u,count=raw>>16;
        if((limit!=60&&limit!=120&&limit!=180)||count<3||count>8)return false;
    }
    for(std::size_t i=0;i<records;++i){
        const auto at=start+16+i*40+32;const unsigned extended=(u32(rom,at)&65535u)*13u/10u;
        rom[at]=std::uint8_t(extended);rom[at+1]=std::uint8_t(extended>>8);
    }
    return true;
}
}
