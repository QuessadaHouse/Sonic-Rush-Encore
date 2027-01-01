#pragma once
// Encore data-only cosmetic palette mods. No executable mod code, arbitrary
// resource paths, raw assets, original ROM writes, save access or external data.
// Only verified USA player_lz7.narc BMD0 TEX0 palette entries may change.
#include <algorithm>
#include <array>
#include <cstdint>
#include <fstream>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>
#ifdef _WIN32
// main.cpp deliberately keeps windows.h out to preserve Winsock ordering.
// This single kernel32 import has the same documented Windows ABI.
extern "C" __declspec(dllimport) unsigned long __stdcall GetFileAttributesW(const wchar_t*);
#endif

namespace rush_mod_skin {
inline constexpr size_t ConfigMax=65536,MaxMods=16,MaxRules=64;
struct Slot {const char* name;size_t off;unsigned count;};
inline constexpr Slot slots[]={
    {"sonic-body0",121028,16},{"sonic-body1",121060,16},{"sonic-eye",121092,16},
    {"sonic-face",121124,16},{"sonic-shoes",121156,16},{"sonic-spin0",121188,8},{"sonic-spin1",121204,16},
    {"blaze-body0",603964,8},{"blaze-body1",603980,16},{"blaze-eye",604012,16},
    {"blaze-face",604044,8},{"blaze-shoes",604060,16},{"blaze-spin0",604092,16},{"blaze-spin1",604124,16},
    {"blaze-spin2",604156,16},{"blaze-spin3",604188,16}
};
inline constexpr size_t SlotCount=sizeof(slots)/sizeof(slots[0]);
using Rules=std::array<std::array<int,16>,SlotCount>;
inline void empty(Rules& r){for(auto& s:r)s.fill(-1);}
// Only set once the verified cartridge overlay actually succeeds. The native
// Burning Blaze spin transition can authenticate the expected modded ordinary
// palette without accepting arbitrary guest VRAM or broad matching.
inline Rules committedRules=[](){Rules r{};empty(r);return r;}();
inline uint16_t authorizedBlazeSpinColor(unsigned palette,unsigned index,uint16_t original){
    if(palette<1||palette>3||index==0||index>=16)return original;
    const int c=committedRules[12+palette][index];
    return c>=0&&c<=0x7fff?uint16_t((original&0x8000u)|uint16_t(c)):original;
}
inline bool id_ok(std::string_view s){
    if(s.empty()||s.size()>40)return false;
    for(char c:s)if(!((c>='a'&&c<='z')||(c>='0'&&c<='9')||c=='-'||c=='_'))return false;
    return true;
}
inline bool name_ok(std::string_view s){
    if(s.empty()||s.size()>64||s.front()==' '||s.back()==' ')return false;
    for(char c:s)if(!((c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='-'||c=='_'||c=='.'||c==' '))return false;
    return true;
}
inline bool num(std::string_view s,unsigned limit,unsigned& out){
    if(s.empty()||s.size()>2)return false;unsigned n=0;
    for(char c:s){if(c<'0'||c>'9')return false;n=n*10u+unsigned(c-'0');}
    if(n>limit)return false;out=n;return true;
}
inline std::vector<std::string_view> split(std::string_view s,char separator){
    std::vector<std::string_view> v;size_t a=0;
    for(;;){const size_t b=s.find(separator,a);v.push_back(s.substr(a,b==s.npos?s.npos:b-a));if(b==s.npos)break;a=b+1;}
    return v;
}
// Parse the manager's canonical single atomic catalog. Later enabled packages
// win only for identical palette indices. A malformed catalog is all-or-none.
inline bool parse(std::string_view text,Rules& out,std::string& error){
    Rules next{};empty(next);empty(out);
    auto fail=[&](const char* what){error=what;return false;};
    if(text.empty()||text.size()>ConfigMax||text.back()!='\n')return fail("Invalid mod catalog length");
    for(unsigned char c:text)if(c!='\r'&&c!='\n'&&c!='\t'&&(c<32||c>126))return fail("Mod catalog must contain limited ASCII data");
    auto lines=split(text,'\n');if(lines.size()>MaxMods*(MaxRules+2)+2)return fail("Too many mod catalog lines");
    auto trimcr=[](std::string_view l){if(!l.empty()&&l.back()=='\r')l.remove_suffix(1);return l;};
    if(trimcr(lines.front())!="encore-mods-v1"||!lines.back().empty())return fail("Unsupported mod catalog version");
    bool inside=false,enabled=false;std::vector<std::string_view> ids;size_t count=0;Rules local{};empty(local);
    for(size_t i=1;i+1<lines.size();++i){
        auto l=trimcr(lines[i]);if(l.size()>160)return fail("Oversized catalog line");
        auto fields=split(l,'\t');
        if(!inside){
            if(fields.size()!=4||fields[0]!="mod"||!id_ok(fields[1])||!name_ok(fields[3])||
               (fields[2]!="0"&&fields[2]!="1")||ids.size()==MaxMods||
               std::find(ids.begin(),ids.end(),fields[1])!=ids.end())return fail("Invalid or duplicate mod record");
            ids.push_back(fields[1]);enabled=fields[2]=="1";inside=true;count=0;empty(local);continue;
        }
        if(l=="end"){
            if(!count)return fail("Mod contains no palette colors");
            if(enabled)for(size_t slot=0;slot<SlotCount;++slot)for(unsigned j=1;j<slots[slot].count;++j)
                if(local[slot][j]>=0)next[slot][j]=local[slot][j];
            inside=false;continue;
        }
        if(fields.size()!=6||fields[0]!="color"||++count>MaxRules)return fail("Invalid palette record");
        size_t slot=0;while(slot<SlotCount&&fields[1]!=slots[slot].name)++slot;
        unsigned index=0,r=0,g=0,b=0;
        if(slot==SlotCount||!num(fields[2],slots[slot].count-1,index)||!index||
           !num(fields[3],31,r)||!num(fields[4],31,g)||!num(fields[5],31,b)||local[slot][index]>=0)
            return fail("Unknown palette, transparent index, duplicate color or out-of-range RGB");
        local[slot][index]=int(r|(g<<5)|(b<<10));
    }
    if(inside)return fail("Unclosed mod record");
    out=next;return true;
}
inline uint32_t read32(const std::vector<uint8_t>& b,size_t p){return uint32_t(b[p])|(uint32_t(b[p+1])<<8)|(uint32_t(b[p+2])<<16)|(uint32_t(b[p+3])<<24);}
inline void write32(std::vector<uint8_t>& b,size_t p,uint32_t x){for(unsigned k=0;k<4;++k)b[p+k]=uint8_t(x>>(8*k));}
inline uint32_t crc32(const uint8_t* p,size_t n){uint32_t c=~0u;for(size_t i=0;i<n;++i){c^=p[i];for(unsigned k=0;k<8;++k)c=(c>>1)^((c&1)?0xedb88320u:0u);}return ~c;}
inline constexpr size_t RomSize=67108864,FileId=1816,OriginalStart=0xfe8800,OriginalEnd=0x104baad,
                        RawSize=617356,ModTail=0x3f40000;
static_assert(RawSize+(RawSize+7)/8+4<=RomSize-ModTail,"Bounded LZ10 worst case must fit skin reserve");
static_assert(slots[SlotCount-1].off+2*slots[SlotCount-1].count<=RawSize,"Palette range exceeds player archive");
inline bool unpack(const uint8_t* p,size_t n,std::vector<uint8_t>& raw,size_t target){
    if(n<5||p[0]!=0x10||size_t(p[1]|(unsigned(p[2])<<8)|(unsigned(p[3])<<16))!=target||target>RawSize)return false;
    raw.clear();raw.reserve(target);size_t pos=4;
    while(raw.size()<target){
        if(pos>=n)return false;const unsigned flags=p[pos++];
        for(unsigned bit=128;bit&&raw.size()<target;bit>>=1){
            if(flags&bit){
                if(pos>n||n-pos<2)return false;
                const unsigned pair=(unsigned(p[pos])<<8)|p[pos+1];pos+=2;
                const unsigned d=(pair&4095u)+1,len=(pair>>12)+3;
                if(d>raw.size()||len>target-raw.size())return false;
                for(unsigned j=0;j<len;++j)raw.push_back(raw[raw.size()-d]);
            }else{if(pos>=n)return false;raw.push_back(p[pos++]);}
        }
    }
    return true;
}
// LZ10 hash-chain encoder bounded to 64 candidates per input position.
// Uses only local verified decompressed data, no third-party libraries.
inline bool pack(const std::vector<uint8_t>& raw,std::vector<uint8_t>& out){
    const size_t n=raw.size();if(!n||n>RawSize)return false;
    out.clear();out.reserve(n+(n+7)/8+4);
    out={0x10,uint8_t(n),uint8_t(n>>8),uint8_t(n>>16)};
    std::vector<int> head(65536,-1),prev(n,-1);
    auto hash=[&](size_t i){return unsigned(((unsigned(raw[i])*251u+raw[i+1])*251u+raw[i+2])&65535u);};
    auto add=[&](size_t i){if(i+2<n){const unsigned h=hash(i);prev[i]=head[h];head[h]=int(i);}};
    size_t p=0;
    while(p<n){
        const size_t flagsAt=out.size();out.push_back(0);uint8_t flags=0;
        for(unsigned bit=128;bit&&p<n;bit>>=1){
            size_t best=0,distance=0;
            if(p+2<n){
                const size_t limit=std::min(size_t(18),n-p);
                for(int i=head[hash(p)],probes=0;i>=0&&probes<64&&p-size_t(i)<=4096;i=prev[size_t(i)],++probes){
                      // Nitro's original archive has no distance-one tokens.
                      // Halfword-output LZ16 cannot read the pending low byte.
                      if(p-size_t(i)<2)continue;
                    size_t m=0;while(m<limit&&raw[size_t(i)+m]==raw[p+m])++m;
                    if(m>best){best=m;distance=p-size_t(i);if(m==limit)break;}
                }
            }
            if(best>=3){
                flags|=uint8_t(bit);const unsigned v=unsigned((best-3)<<12)|(unsigned(distance)-1u);
                out.push_back(uint8_t(v>>8));out.push_back(uint8_t(v));
                for(size_t j=0;j<best;++j)add(p+j);p+=best;
            }else{out.push_back(raw[p]);add(p++);}
        }
        out[flagsAt]=flags;
    }
    return out.size()<=RomSize-ModTail;
}
// Decode through committed halfwords only. The original Nitro archive uses
// distances >=2; a distance-one LZ10 token can reference the low byte of an
// uncommitted halfword and is not a valid stream for this output convention.
// Keep this validator independent of the permissive byte-stream decoder.
inline bool unpackNative16(const uint8_t* p,size_t n,std::vector<uint8_t>& out,size_t target){
    out.clear();
    if(n<5||p[0]!=0x10||size_t(p[1]|(unsigned(p[2])<<8)|(unsigned(p[3])<<16))!=target||
       !target||(target&1)||target>RawSize)return false;
    out.reserve(target);size_t pos=4,produced=0;uint8_t low=0;
    auto emit=[&](uint8_t b){if(!(produced&1))low=b;else{out.push_back(low);out.push_back(b);}++produced;};
    while(produced<target){
        if(pos>=n)return false;const unsigned flags=p[pos++];
        for(unsigned bit=128;bit&&produced<target;bit>>=1){
            if(!(flags&bit)){if(pos>=n)return false;emit(p[pos++]);continue;}
            if(n-pos<2)return false;const unsigned a=p[pos++],b=p[pos++];
            const size_t length=(a>>4)+3,distance=((a&15)<<8|b)+1;
            if(distance<2||distance>produced||length>target-produced)return false;
            for(size_t j=0;j<length;++j){
                const size_t source=produced-distance;
                if(source>=out.size())return false; // never read pending halfword byte
                const uint8_t byte=out[source];emit(byte);
            }
        }
    }
    return pos==n&&out.size()==target;
}
// Minimal rewrite of the exact original verified LZ10 token stream, not a
// fresh greedy compressor. Preserve every valid native back-reference and
// replace only a token whose decoded output no longer matches the edited
// palette data with literal bytes. This keeps all unchanged native encoder
// behavior and cannot introduce a new or unsupported back-reference.
inline bool repackOriginal(const uint8_t* source,size_t size,const std::vector<uint8_t>& edited,std::vector<uint8_t>& out){
    const size_t target=edited.size();
    if(size<5||source[0]!=0x10||!target||target>RawSize||
       size_t(source[1]|(unsigned(source[2])<<8)|(unsigned(source[3])<<16))!=target)return false;
    out.clear();out.reserve(target+(target+7)/8+4);
    out={0x10,uint8_t(target),uint8_t(target>>8),uint8_t(target>>16)};
    size_t pos=4,at=0,flagsAt=0;unsigned bitOut=0;
    auto beginToken=[&](){if(!bitOut){flagsAt=out.size();out.push_back(0);bitOut=128;}};
    auto literal=[&](uint8_t v){beginToken();out.push_back(v);bitOut>>=1;};
    auto reference=[&](uint8_t a,uint8_t b){beginToken();out[flagsAt]|=uint8_t(bitOut);out.push_back(a);out.push_back(b);bitOut>>=1;};
    while(at<target){
        if(pos>=size)return false;const unsigned flags=source[pos++];
        for(unsigned bit=128;bit&&at<target;bit>>=1){
            if(!(flags&bit)){if(pos>=size)return false;++pos;literal(edited[at++]);continue;}
            if(size-pos<2)return false;const uint8_t a=source[pos++],b=source[pos++];
            const size_t length=(a>>4)+3,distance=((a&15)<<8|b)+1;
            if(distance<2||distance>at||length>target-at)return false;
            bool same=true;
            for(size_t j=0;j<length;++j)if(edited[at+j]!=edited[at-distance+j]){same=false;break;}
            if(same)reference(a,b);
            else for(size_t j=0;j<length;++j)literal(edited[at+j]);
            at+=length;
        }
    }
    return pos==size&&out.size()<=RomSize-ModTail;
}
inline unsigned applyColors(std::vector<uint8_t>& raw,const Rules& rules){
    unsigned changed=0;
    for(size_t slot=0;slot<SlotCount;++slot)for(unsigned j=1;j<slots[slot].count;++j){
        const int c=rules[slot][j];if(c<0)continue;
        const size_t at=slots[slot].off+2*j;
        const uint16_t old=uint16_t(raw[at])|(uint16_t(raw[at+1])<<8);
        const uint16_t next=(old&0x8000u)|uint16_t(c);
        if(next!=old){raw[at]=uint8_t(next);raw[at+1]=uint8_t(next>>8);++changed;}
    }
    return changed;
}
// All checks precede the first write. Original archive bytes remain intact;
// only exact original FAT entry 1816 is redirected to a verified blank tail.
// Existing dialogue/menu/voice overlays already applied: refuse any overlap.
inline bool apply(std::vector<uint8_t>& rom,const std::string& originalSha1,const Rules& rules,unsigned& changed,std::string& error){
    changed=0;bool enabled=false;
    for(size_t i=0;i<SlotCount;++i)for(unsigned j=1;j<slots[i].count;++j){
        if(rules[i][j]>0x7fff||rules[i][j]<-1){error="Invalid palette color";return false;}
        if(rules[i][j]>=0)enabled=true;
    }
    if(!enabled)return true;
    auto fail=[&](const char* why){error=why;changed=0;return false;};
    if(originalSha1!="bc617530bb9b6e4179f2e54d7816c38676812dde"||rom.size()!=RomSize||
       read32(rom,0x48)!=0x1b9200||read32(rom,0x4c)!=0x4638)return fail("Unsupported cartridge or filesystem layout");
    const size_t fat=read32(rom,0x48),fs=read32(rom,0x4c),entry=fat+8*FileId;
    if(read32(rom,entry)!=OriginalStart||read32(rom,entry+4)!=OriginalEnd||
       crc32(rom.data()+OriginalStart,OriginalEnd-OriginalStart)!=0xe1938345u)return fail("Original player archive identity mismatch");
    std::vector<uint8_t> raw,encoded,verified;
    const auto* original=rom.data()+OriginalStart;
    constexpr size_t originalSize=OriginalEnd-OriginalStart;
    if(!unpack(original,originalSize,raw,RawSize)||crc32(raw.data(),raw.size())!=0xd228318au||
       !unpackNative16(original,originalSize,verified,RawSize)||verified!=raw)
        return fail("Unexpected player NARC content or native token layout");
    changed=applyColors(raw,rules);if(!changed)return true;
    if(!repackOriginal(original,originalSize,raw,encoded)||
       !unpack(encoded.data(),encoded.size(),verified,RawSize)||verified!=raw||
       !unpackNative16(encoded.data(),encoded.size(),verified,RawSize)||verified!=raw)
        return fail("Player archive native compression verification failed");
    const size_t end=ModTail+encoded.size();
    for(size_t p=fat;p<fat+fs;p+=8){
        const size_t a=read32(rom,p),b=read32(rom,p+4);
        if(a>b||b>RomSize||(a<end&&b>ModTail))return fail("Another local overlay occupies reserved skin area");
    }
    if(!std::all_of(rom.begin()+ModTail,rom.begin()+end,[](uint8_t x){return x==0;}))return fail("The skin area is not blank");
    std::copy(encoded.begin(),encoded.end(),rom.begin()+ModTail);
    write32(rom,entry,uint32_t(ModTail));write32(rom,entry+4,uint32_t(end));return true;
}
inline bool load_apply(std::vector<uint8_t>& rom,const std::string& sha,unsigned& changed,std::string& error){
    changed=0;empty(committedRules);
    const std::filesystem::path path="mods.cfg";
    try{
        std::error_code ec;
        auto st=std::filesystem::symlink_status(path,ec);
        if(st.type()==std::filesystem::file_type::not_found||ec==std::errc::no_such_file_or_directory)return true;
        if(ec||!std::filesystem::is_regular_file(st)){error="Mod catalog is not a normal file";return false;}
#ifdef _WIN32
        const unsigned long attrs=GetFileAttributesW(path.c_str());
        if(attrs==0xfffffffful||(attrs&0x400ul)){error="Redirected mod catalog refused";return false;}
#endif
        std::ifstream in(path,std::ios::binary|std::ios::ate);
        if(!in){error="Cannot read mod catalog";return false;}
        const auto size=in.tellg();
        if(size<=0||size>std::streamoff(ConfigMax)){error="Mod catalog exceeds limit";return false;}
        std::string text(size_t(size),'\0');in.seekg(0);
        if(!in.read(text.data(),static_cast<std::streamsize>(size))||in.peek()!=std::char_traits<char>::eof()){error="Mod catalog changed during read";return false;}
        Rules rules{};if(!parse(text,rules,error))return false;
        if(!apply(rom,sha,rules,changed,error))return false;
        if(changed)committedRules=rules;
        return true;
    }catch(const std::exception&){error="Could not load the mod catalog; original colors retained";return false;}
}
}
