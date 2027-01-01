#pragma once
// Private normal-act Super Sonic / Burning Blaze Act Clear QA only. This object is independent of stage Visual
// ownership and never takes a stage actor or cached material record.
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
#include <algorithm>
#include "state.h"
#include "vram.h"

bool rush_super_result_shadow_qa(const uint8_t*, size_t, const uint8_t*, size_t);
namespace encore_super_poc {
class ResultVisual {
    struct Patch { unsigned bank, offset; uint32_t address; bool palette; uint8_t cnt; std::vector<uint8_t> before, after; };
    std::vector<Patch> patches;
    uint32_t task=0,work=0,model=0,obj=0,joint=0,originalAnm=0,originalFrame=0,originalFlags=0;
    uint32_t stage=0,shadowPose=0;
    uint8_t character=0;
    struct Profile {uint32_t fileSize,nativeBody,nativeMats,firstMat,blobSize,bodyBytes,superMats,copyCount,nativeAnm,nativeHeader,poseOffset;const char* blob;};
    static constexpr Profile Sonic{121080,68072,6,0x8c8,114876,29920,7,7,0x8b74,0x0024012d,0x2c4,"sr_super_son.bin"};
    static constexpr Profile Blaze{129908,73208,9,0x95c,124580,34840,10,5,0x102e8,0x002400ab,0x754,"sr_super_blz.bin"};
    static constexpr uint32_t shadowModel=0x0e000000u,shadowPoseBase=0x0e00a000u;
    static bool range(uint32_t a,uint32_t n){return a>=0x02000000u&&a<=0x02400000u&&n<=0x02400000u-a;}
    static uint32_t rd(uint32_t a){return bus_device_read32(9,a);}
    static void wr(uint32_t a,uint32_t v){bus_device_write32(9,a,v);}
    static uint32_t get(const std::vector<uint8_t>& b,size_t p){uint32_t v;std::memcpy(&v,b.data()+p,4);return v;}
    static void put(std::vector<uint8_t>& b,size_t p,uint32_t v){std::memcpy(b.data()+p,&v,4);}
    static bool load(const char* path,std::vector<uint8_t>& b){FILE* f=fopen(path,"rb");if(!f)return false;const bool ok=fread(b.data(),1,b.size(),f)==b.size()&&fgetc(f)==EOF;fclose(f);return ok;}
    static uint32_t crc(const std::vector<uint8_t>& b){uint32_t c=0xffffffffu;for(auto v:b){c^=v;for(unsigned i=0;i<8;++i)c=(c>>1)^((c&1u)?0xedb88320u:0u);}return ~c;}
    static bool mapping(bool pal,uint32_t adr,uint32_t size,unsigned& bank,unsigned& off){
        unsigned hits=0;
        for(unsigned i=pal?4:0;i<(pal?7:4);++i){
            const unsigned c=nds_vramcnt(i);if((c&0x87)!=0x83)continue;
            unsigned base=0,cap=0;if(!pal){base=((c>>3)&3)*0x20000u;cap=0x20000u;}else if(i==4)cap=0x10000u;
            else{const unsigned ofs=(c>>3)&7;base=((ofs&1)+((ofs&2)<<1))*0x4000u;cap=0x4000u;}
            if(adr>=base&&adr-base<cap&&size<=cap-(adr-base)){++hits;bank=i;off=adr-base;}
        }return hits==1;
    }
    bool plan(bool pal,uint32_t a,const std::vector<uint8_t>& b){
        if(b.empty())return true;
        unsigned bank=0,off=0;if(!mapping(pal,a,uint32_t(b.size()),bank,off))return false;
        for(const auto& x:patches)if(x.bank==bank&&off<x.offset+x.after.size()&&x.offset<off+b.size())return false;
        const auto* ptr=nds_vram_bank_data(bank);if(!ptr)return false;
        patches.push_back({bank,off,a,pal,nds_vramcnt(bank),std::vector<uint8_t>(ptr+off,ptr+off+b.size()),b});return true;
    }
    bool taskOwner()const{
        const auto& spec=character?Blaze:Sonic;
        return task&&range(work,0x1638)&&task>=0x022b49a8u&&task<0x022b49a8u+256*28u&&
            (task-0x022b49a8u)%28u==0&&rd(task+8)==0x02047ecdu&&rd(task+0xc)==0x02047d2du&&
            !(rd(task+0x14)&1u)&&rd(task+0x10)==work&&rd(work+0x388)==model-96&&
            rd(model-96)==0x30444d42u&&rd(model-96+8)==spec.fileSize&&rd(model)==spec.nativeBody&&
            (rd(0x022c457cu)&0xffffu)==stage&&bus_debug_read8(9,0x022c4560u)==character;
    }
    bool owner()const{return taskOwner()&&(rd(obj)==model||rd(obj)==shadowModel)&&rd(obj+0x34)==0u;}
    bool poseOwner()const{return owner()&&joint&&range(joint,0x64)&&rd(work+0x14+0xe4)==joint&&rd(joint+8)==shadowPose;}
public:
    bool active()const{return task!=0u;}
    bool begin(uint32_t w){
        const uint8_t selected=bus_debug_read8(9,0x022c4560u);
        if(active()||!range(w,0x1638)||selected>1||rd(w+0x10)!=0x02046a41u)return false;
        const auto& spec=selected?Blaze:Sonic;
        const uint32_t za=rd(0x022c457cu)&0xffffu;
        if((za&255u)>=7u||za>>8>=2u)return false;
        uint32_t t=0;
        for(unsigned i=0;i<256;++i){const auto p=0x022b49a8u+28*i;if(rd(p+8)==0x02047ecdu&&rd(p+0xc)==0x02047d2du&&!(rd(p+0x14)&1u)&&rd(p+0x10)==w){if(t)return false;t=p;}}
        if(!t)return false;
        const uint32_t ro=w+0xa8u,md=rd(ro),f=rd(w+0x388),a=w+0x14u;
        if(!range(f,spec.fileSize)||md!=f+96||rd(f)!=0x30444d42u||rd(f+8)!=spec.fileSize||rd(md)!=spec.nativeBody||
            bus_debug_read8(9,md+23)!=36||bus_debug_read8(9,md+24)!=spec.nativeMats||rd(ro+0x34)!=0||rd(ro+4)!=0)return false;
        const uint32_t j=rd(a+0xe4u),oldRes=range(j,0x64)?rd(j+8):0;
        if(!range(oldRes,12)||rd(oldRes)!=0x4341004au||rd(oldRes+4)!=spec.nativeHeader||!range(rd(w+0x38c),349432)||
            oldRes!=rd(w+0x38c)+spec.nativeAnm)return false;
        // Exact native result animation object has sequential 36-joint map.
        if((rd(j+0x18)&0xffffu)!=0x247fu)return false;
        for(unsigned i=0;i<36;++i){const auto p=j+0x1au+2*i;const uint32_t byte=bus_debug_read8(9,p)|(uint32_t(bus_debug_read8(9,p+1))<<8);if(byte!=0x100u+i)return false;}
        std::vector<uint8_t> pack(spec.blobSize),pose(9700);
        if(!load(spec.blob,pack)||get(pack,0)!=0x4d535253u||get(pack,4)!=1||get(pack,8)!=96||get(pack,12)!=spec.bodyBytes||
           !load("sr_super_result_pose.bin",pose)||crc(pose)!=0x1f7fae0du||get(pose,spec.poseOffset)!=0x4341004au||get(pose,spec.poseOffset+4)!=0x0024002eu)return false;
        std::vector<uint8_t> body(pack.begin()+16,pack.begin()+16+spec.bodyBytes);
        if(get(body,0)!=spec.bodyBytes||body[23]!=36||body[24]!=spec.superMats)return false;
        size_t pos=16+spec.bodyBytes;if(get(pack,pos)!=spec.superMats)return false;pos+=4;
        for(unsigned i=0;i<spec.superMats;++i){const uint32_t to=get(pack,pos),from=get(pack,pos+4);pos+=8;
            if(to>body.size()-36||from<spec.firstMat||from>spec.firstMat+(spec.nativeMats-1)*44u||(from-spec.firstMat)%44u)return false;
            // Extra bblaze_eye TEX0 has color-index 0 transparent (0x2e400500).
            // Its mapped normal Blaze atlas does not; keep the original flame cutout.
            const uint32_t texture=rd(f+from+20)|((selected&&from==0xa0cu)?0x20000000u:0u);
            put(body,to+20,texture);put(body,to+24,rd(f+from+24));
            put(body,to+28,(get(body,to+28)&0xffff0000u)|(rd(f+from+28)&0xffffu));put(body,to+32,rd(f+from+32));
        }
        patches.clear();if(get(pack,pos)!=spec.copyCount)return false;pos+=4;
        for(unsigned i=0;i<spec.copyCount;++i){if(pos+16>pack.size())return false;const uint32_t mat=get(pack,pos),fmt=get(pack,pos+4),nt=get(pack,pos+8),np=get(pack,pos+12);pos+=16;
            if(mat>spec.fileSize-36||nt>pack.size()-pos||np>pack.size()-pos-nt)return false;
            if(selected){constexpr uint32_t bm[]={0x9e0,0x988,0xa0c,0xa90,0x95c},ts[]={8192,2048,8192,8192,8192},ps[]={32,16,32,16,32};
                if(i>=5||mat!=bm[i]||fmt!=3||nt!=ts[i]||np!=ps[i])return false;}
            const uint32_t tx=rd(f+mat+20),pal=rd(f+mat+28)&0xffffu;if(((tx>>26)&7)!=fmt)return false;
            const std::vector<uint8_t> tex(pack.begin()+pos,pack.begin()+pos+nt);pos+=nt;
            const std::vector<uint8_t> pl(pack.begin()+pos,pack.begin()+pos+np);pos=(pos+np+3)&~size_t(3);
            if(!plan(false,(tx&0xffffu)*8,tex)||!plan(true,pal*(fmt==2?8u:16u),pl)){patches.clear();return false;}
        }
        if(!rush_super_result_shadow_qa(body.data(),body.size(),pose.data(),pose.size())){patches.clear();return false;}
        task=t;work=w;stage=za;character=selected;shadowPose=shadowPoseBase+spec.poseOffset;obj=ro;model=md;joint=j;originalAnm=oldRes;originalFrame=rd(j);originalFlags=rd(a+0x10cu);
        // Stock result has no material-record cache; keep that field NULL.
        // The native animation object has an identical sequential 36-node map.
        // Repoint only its resource and freeze the native Extra selected pose.
        wr(obj,shadowModel);wr(joint+8,shadowPose);wr(joint,45u<<12);wr(a+0x10c,originalFlags|1u);
        for(auto& x:patches)std::memcpy(nds_vram_bank_data(x.bank)+x.offset,x.after.data(),x.after.size());
        nds_vram_note_capture_write();std::fprintf(stderr,"[SUPER_RESULT_VISUAL] native owner=%08x model=%08x joint=%08x char=%u pose=45\n",work,model,joint,unsigned(character));return true;
    }
    void refresh(){
        if(!poseOwner())return;
        if(rd(obj)==model)wr(obj,shadowModel);
        if(rd(joint)!=(45u<<12))wr(joint,45u<<12);
        const auto flags=work+0x14+0x10c;if(!(rd(flags)&1u))wr(flags,rd(flags)|1u);
        bool changed=false;for(auto& x:patches){if(nds_vramcnt(x.bank)!=x.cnt)continue;auto* p=nds_vram_bank_data(x.bank)+x.offset;if(std::memcmp(p,x.after.data(),x.after.size())){std::memcpy(p,x.after.data(),x.after.size());changed=true;}}
        if(changed)nds_vram_note_capture_write();
    }
    void overlay(bool pal,uint8_t* dst)const{
        if(!poseOwner())return;for(const auto& x:patches){if(x.palette!=pal)continue;unsigned bank=0,off=0;if(!mapping(pal,x.address,uint32_t(x.after.size()),bank,off)||bank!=x.bank||off!=x.offset)continue;std::memcpy(dst+x.address,x.after.data(),x.after.size());}
    }
    void end(){
        if(!active())return;
        if(owner()&&rd(obj)==shadowModel)wr(obj,model);
        if(poseOwner()){wr(joint+8,originalAnm);wr(joint,originalFrame);wr(work+0x14+0x10c,originalFlags);}
        for(auto& x:patches){if(nds_vramcnt(x.bank)!=x.cnt)continue;auto* p=nds_vram_bank_data(x.bank)+x.offset;if(!std::memcmp(p,x.after.data(),x.after.size()))std::memcpy(p,x.before.data(),x.before.size());}
        nds_vram_note_capture_write();patches.clear();task=work=model=obj=joint=originalAnm=originalFrame=originalFlags=stage=shadowPose=0;character=0;
        std::fprintf(stderr,"[SUPER_RESULT_VISUAL] released\n");
    }
};
}
