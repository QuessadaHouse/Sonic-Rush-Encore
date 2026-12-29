#pragma once
// Local-only user-supplied menu assets. Original verified ROM remains unchanged on disk.
#include "rush_ptbr_overlay.hpp"
#include <set>
namespace rush_ptbr {


// USA ARM9 result captions are fixed-size animation-index arrays. Keep the
// original character count, positions and animation glyphs; no code patched.
struct ResultCaption {size_t at;const char* before;const char* after;};
inline constexpr ResultCaption resultCaptions[]={
  {0x77294,"ACT CLEAR!","ATO ZERADO"},
  {0x772a0,"ACT1 CLEAR!","ATO1 ZERADO"},
  {0x772ac,"ACT2 CLEAR!","ATO2 ZERADO"},
  {0x772c8,"VS BOSS CLEAR!","BATALHA GANHA!"},
};
inline bool apply_result_words(std::vector<uint8_t>& rom,bool write) {
  constexpr char alphabet[]="SNICTDEHOGBLAZVR12! ";
  for(const auto& line:resultCaptions) {
    size_t n=std::char_traits<char>::length(line.before);
    if(n!=std::char_traits<char>::length(line.after)||line.at>rom.size()||n>rom.size()-line.at)return false;
    for(size_t j=0;j<n;++j){const auto* a=std::char_traits<char>::find(alphabet,20,line.before[j]);const auto* b=std::char_traits<char>::find(alphabet,20,line.after[j]);if(!a||!b||rom[line.at+j]!=a-alphabet)return false;}
  }
  if(write)for(const auto& line:resultCaptions)for(size_t j=0;line.after[j];++j)rom[line.at+j]=uint8_t(std::char_traits<char>::find(alphabet,20,line.after[j])-alphabet);
  return true;
}

// The only additional archive identities are the USA polygon captions and
// the verified common-stage NARC. Neither permits edits to unrelated entries.
inline bool same_range(const std::vector<uint8_t>& a,size_t p,size_t n,const std::vector<uint8_t>& b,size_t q,size_t m) {
  return n==m && p<=a.size() && n<=a.size()-p && q<=b.size() && m<=b.size()-q && std::equal(a.begin()+p,a.begin()+p+n,b.begin()+q);
}
inline bool unpack_menu_narc(const std::vector<uint8_t>& v,size_t p,size_t n,std::vector<uint8_t>& out) {
  if(p>v.size()||n>v.size()-p||n<5||v[p]!=0x10) return false;
  size_t target=size_t(v[p+1])|(size_t(v[p+2])<<8)|(size_t(v[p+3])<<16),end=p+n;
  if(target<16||target>1024*1024) return false;
  p+=4;out.clear();out.reserve(target);
  while(out.size()<target) {
    if(p>=end)return false;const unsigned mask=v[p++];
    for(unsigned bit=128;bit && out.size()<target;bit>>=1) {
      if(mask&bit) {
        if(end-p<2)return false;const unsigned pair=(unsigned(v[p])<<8)|v[p+1];p+=2;
        const size_t dist=(pair&4095)+1,len=(pair>>12)+3;
        if(dist>out.size()||len>target-out.size())return false;
        for(size_t k=0;k<len;++k)out.push_back(out[out.size()-dist]);
      } else {if(p>=end)return false;out.push_back(v[p++]);}
    }
  }
  return true;
}
struct MenuNarc {size_t names=0,namesSize=0,payload=0;std::vector<std::pair<size_t,size_t>> entries;};
inline bool menu_narc_layout(const std::vector<uint8_t>& v,MenuNarc& out) {
  if(v.size()<16||u32(v,0)!=0x4352414e||u32(v,4)!=0x0100fffe||u32(v,8)!=v.size()||u32(v,12)!=0x00030010)return false;
  size_t p=16;const uint32_t tags[]={0x46415442,0x464e5442,0x46494d47};size_t at[3],sz[3];
  for(unsigned k=0;k<3;++k) {
    if(v.size()-p<8||u32(v,p)!=tags[k])return false;size_t n=u32(v,p+4);
    if(n<8||n>v.size()-p)return false;at[k]=p+8;sz[k]=n-8;p+=n;
  }
  if(p!=v.size()||sz[0]!=4+8*47||u32(v,at[0])!=47)return false;
  out.names=at[1];out.namesSize=sz[1];out.payload=at[2];out.entries.clear();size_t prev=0;
  for(size_t k=0;k<47;++k){size_t a=u32(v,at[0]+4+k*8),b=u32(v,at[0]+8+k*8);if(a<prev||a>b||b>sz[2])return false;out.entries.emplace_back(at[2]+a,b-a);prev=b;}
  return true;
}
inline bool same_bac_geometry(const std::vector<uint8_t>& a,size_t p,size_t n,const std::vector<uint8_t>& b,size_t q,size_t m) {
  if(n<24||m<24||u32(a,p)!=0x0a434142||u32(b,q)!=0x0a434142)return false;
  size_t off[5],last=24;
  for(unsigned k=0;k<5;++k){off[k]=u32(a,p+4+4*k);if(off[k]!=u32(b,q+4+4*k)||off[k]<last||off[k]>n||off[k]>m)return false;last=off[k];}
  return same_range(a,p,off[1],b,q,off[1]) && same_range(a,p+off[2],off[4]-off[2],b,q+off[2],off[4]-off[2]);
}
inline bool valid_common_menu_narc(const std::vector<uint8_t>& rom,size_t a,size_t n,const std::vector<uint8_t>& v,size_t p,size_t m) {
  std::vector<uint8_t> original,edited;MenuNarc x,y;
  if(!unpack_menu_narc(rom,a,n,original)||!unpack_menu_narc(v,p,m,edited)||!menu_narc_layout(original,x)||!menu_narc_layout(edited,y)||!same_range(original,x.names,x.namesSize,edited,y.names,y.namesSize))return false;
  for(size_t k=0;k<47;++k) {
    auto [a0,an]=x.entries[k];auto [b0,bn]=y.entries[k];
    if(k==25||k==38){if(!same_bac_geometry(original,a0,an,edited,b0,bn))return false;}
    else if(!same_range(original,a0,an,edited,b0,bn))return false;
  }
  return true;
}
inline bool valid_poly_menu_bb(const std::vector<uint8_t>& rom,size_t a,size_t n,const std::vector<uint8_t>& v,size_t p,size_t m) {
  constexpr size_t count=212,table=8+count*8;
  if(n<table||m<table||u32(rom,a)!=0x00004242||u32(v,p)!=0x00004242||u32(rom,a+4)!=count||u32(v,p+4)!=count)return false;
  size_t oldPrev=table,newPrev=table;
  for(size_t k=0;k<count;++k){
    size_t o=u32(rom,a+8+k*8),on=u32(rom,a+12+k*8),q=u32(v,p+8+k*8),qn=u32(v,p+12+k*8);
    if(o!=oldPrev||q!=newPrev||on<32||qn<32||o>n||on>n-o||q>m||qn>m-q)return false;
    if(u32(rom,a+o)!=0x00474242||u32(v,p+q)!=0x00474242||u32(rom,a+o+4)!=on||u32(v,p+q+4)!=qn||u32(rom,a+o+24)!=u32(v,p+q+24))return false;
    if(k<37||k>71){if(!same_range(rom,a+o,on,v,p+q,qn))return false;}
    else {
      size_t op=u32(rom,a+o+16),np=u32(v,p+q+16);if(op<32||op>on||np<32||np>qn||!same_range(rom,a+o+op,on-op,v,p+q+np,qn-np))return false;
    }
    oldPrev=o+on;newPrev=q+qn;
  }
  return oldPrev==n && newPrev==m;
}

inline bool apply_menus(std::vector<uint8_t>& rom,const std::string& sha,const std::string& path,std::string& error) {
  constexpr size_t R=67108864, Tail=0x3CB0000;
  if(sha!="bc617530bb9b6e4179f2e54d7816c38676812dde" || rom.size()!=R) {error="Menu base ROM mismatch";return false;}
  std::ifstream f(path,std::ios::binary|std::ios::ate);
  if(!f) {error="Cannot open menu overlay";return false;}
  auto n=f.tellg();if(n<8 || n>static_cast<std::streamoff>(R-Tail)){error="Menu overlay size invalid";return false;}
  std::vector<uint8_t> v(static_cast<size_t>(n));f.seekg(0);
  if(!f.read(reinterpret_cast<char*>(v.data()),n)||u32(v,0)!=0x314d5552){error="Menu overlay format invalid";return false;}
  const size_t fat=u32(rom,0x48), fs=u32(rom,0x4c), count=u32(v,4);
  if(fat>R||fs%8||fs>R-fat||count==0||count>256){error="Menu table invalid";return false;}
  size_t next=Tail;
  for(size_t i=0;i<fs;i+=8){size_t a=u32(rom,fat+i),b=u32(rom,fat+i+4);if(a>b||b>R){error="Invalid ROM FAT";return false;}next=std::max(next,b);}
  next=(next+3)&~size_t(3);
  struct Entry {size_t fat,start,size,source;};std::vector<Entry> entries;std::set<size_t> ids;
  size_t p=8,first=next;
  for(size_t k=0;k<count;++k){
    if(p>v.size()||v.size()-p<16){error="Truncated menu table";return false;}
    size_t id=u32(v,p),a=u32(v,p+4),b=u32(v,p+8),len=u32(v,p+12);p+=16;
    if(id>=fs/8 || !ids.insert(id).second || a>=b || b>Tail || len<24||len%4||len>v.size()-p||len>R-next){error="Menu entry range invalid";return false;}
    size_t at=fat+8*id;const auto magic=u32(v,p);
    if(u32(rom,at)!=a||u32(rom,at+4)!=b){error="Menu entry identity invalid";return false;}
    if(id==1811) {
      if(!valid_common_menu_narc(rom,a,b-a,v,p,len)){error="Invalid common UI NARC";return false;}
    } else if(id==1090) {
      if(!valid_poly_menu_bb(rom,a,b-a,v,p,len)){error="Invalid polygon caption BB";return false;}
    } else if(u32(rom,a)!=magic||(magic!=0x0a434142&&magic!=0x00474242)){error="Menu entry identity invalid";return false;}
    if(magic==0x00474242) {
      if(len<32||b-a<32||u32(v,p+4)!=len||u32(rom,a+24)!=u32(v,p+24)){error="Invalid BBG geometry";return false;}
      const size_t oa=u32(rom,a+16),na=u32(v,p+16);
      if(oa<32||oa>b-a||na<32||na>len||b-a-oa!=len-na||!std::equal(rom.begin()+a+oa,rom.begin()+b,v.begin()+p+na)){error="Invalid BBG palette";return false;}
    }
    entries.push_back({at,next,len,p});p+=len;next+=len;
  }
  if(p!=v.size()||!std::all_of(rom.begin()+first,rom.begin()+next,[](uint8_t x){return x==0;})){error="Menu ROM tail not empty";return false;}
  const bool resultWords=ids.count(214)&&ids.count(1811);
  if(resultWords&&!apply_result_words(rom,false)){error="Result caption identity invalid";return false;}
  if(resultWords)apply_result_words(rom,true);
  for(auto e:entries){std::copy_n(v.begin()+e.source,e.size,rom.begin()+e.start);put32(rom,e.fat,uint32_t(e.start));put32(rom,e.fat+4,uint32_t(e.start+e.size));}
  return true;
}
}
