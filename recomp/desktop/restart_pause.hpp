#pragma once
// Explicit Restart Act host ticket. No guest RAM writes; generated hooks use
// only temporary registers on the original PauseMenu -> teardown call path.
#include <cstdint>
#include <cstdio>
namespace encore_restart {
struct Ticket {
    uint32_t task=0,work=0,actor=0,stage=0,character=0,lives=0;
    bool special=false;
    explicit operator bool() const {return task&&work;}
};
inline bool mem(uint32_t v,uint32_t cap=0x023fffe0u){return v>=0x02000000u&&v<=cap&&!(v&3u);}
// Acts 1, 2 and the zone boss share the same native pause menu and stage
// init. The Extra Zone (8) keeps its own flow and is not offered.
inline bool normalStage(uint32_t stage){return (stage&255u)<7u&&(stage>>8)<3u;}
inline bool findPause(Ticket& t,bool special){
    t={}; uint32_t tasks[256][7];
    if(!bus_debug_copy(9,0x022b49a8u,reinterpret_cast<uint8_t*>(tasks),sizeof(tasks)))return false;
    for(unsigned i=0;i<256;++i){
        const auto& p=tasks[i];
        if(p[2]!=0x020556a4u||p[3]!=0x02055878u||(p[5]&1u)||!mem(p[4],0x023ff884u))continue;
        const uint32_t rows=sonic_arm9_word(p[4]);
        const uint32_t flags=sonic_arm9_word(p[4]+4u)&0xffffu;
        if((rows&65535u)>1u||(rows>>16)!=1u||(flags&3u)!=2u||bool(flags&0x20u)!=special)continue;
        if(t){t={};return false;}
        t.task=0x022b49a8u+28u*i;t.work=p[4];
    }
    if(!t)return false;
    t.special=special;
    t.stage=sonic_arm9_word(0x022c457cu)&65535u;
    t.character=sonic_arm9_word(0x022c4560u)&255u;
    t.lives=sonic_arm9_word(0x022c45a4u)&255u;
    t.actor=sonic_arm9_word(0x0236ac60u);
    if(sonic_arm9_word(0x022c4570u)!=0||t.character>1u||t.lives>99u){t={};return false;}
    if(!special&&(!normalStage(t.stage)||!mem(t.actor,0x023ffc50u))){t={};return false;}
    return true;
}
class Act {
    enum Phase{Idle,Requested,Claimed,Fading,Done}; Phase phase=Idle;
    Ticket t{}; unsigned age=0;
    bool sameStage()const{
        return (sonic_arm9_word(0x022c457cu)&65535u)==t.stage&&normalStage(t.stage)&&
            sonic_arm9_word(0x022c4570u)==0&&
            (sonic_arm9_word(0x022c4560u)&255u)==t.character&&
            (sonic_arm9_word(0x022c45a4u)&255u)==t.lives&&
            sonic_arm9_word(0x0236ac60u)==t.actor;
    }
    void reset(){phase=Idle;t={};age=0;}
public:
    bool busy()const{return phase==Requested||phase==Claimed||phase==Fading;}
    bool arm(const Ticket& fresh){
        if(phase!=Idle||!fresh||fresh.special||!normalStage(fresh.stage))return false;
        t=fresh;phase=Requested;age=0;
        fprintf(stderr,"[restart-act] armed task=%08x work=%08x actor=%08x stage=%04x char=%u lives=%u clock=%u rings=%u\n",
            t.task,t.work,t.actor,t.stage,t.character,t.lives,sonic_arm9_word(0x022c4580u),sonic_arm9_word(t.actor+0x3aeu)&65535u);
        return true;
    }
    void tick(){
        if(phase==Done){reset();return;}
        if(!busy())return;
        if(phase==Requested||phase==Claimed){
            Ticket now;
            if(!findPause(now,false)||now.task!=t.task||now.work!=t.work||now.actor!=t.actor){
                fprintf(stderr,"[restart-act] original pause ended before fade; request cancelled\n");reset();return;
            }
        }
        if(++age>360||!sameStage()){
            fprintf(stderr,"[restart-act] stale ticket rejected phase=%u age=%u\n",unsigned(phase),age);reset();
        }
    }
    // Called after the original yield check of 020557A4, with native r5=work.
    unsigned accept(const unsigned* regs){
        if(phase!=Requested||!regs||regs[15]!=0x020557a4u||regs[5]!=t.work||
           sonic_arm9_word(0x022b4574u)!=t.task||!sameStage())return 0;
        Ticket now;
        if(!findPause(now,false)||now.task!=t.task||now.work!=t.work||now.actor!=t.actor)return 0;
        phase=Claimed;
        return 1u; // supply explicit confirmation to the original native ANDS
    }
    unsigned row(const unsigned* regs,unsigned original){
        if(phase!=Claimed||!regs||regs[15]!=0x020557acu||regs[5]!=t.work||
           sonic_arm9_word(0x022b4574u)!=t.task||!sameStage()||original>1u)return original;
        phase=Fading;
        fprintf(stderr,"[restart-act] preserved native fade, distinct host action accepted\n");
        return 1u; // only the original local row read, not pause work memory
    }
    unsigned callback(const unsigned* regs,unsigned original){
        if(phase!=Fading||!regs||regs[15]!=0x0205563cu||regs[5]!=t.work||
           original!=0x020554dcu||!sameStage())return original;
        phase=Done;
        fprintf(stderr,"[restart-act] native teardown -> stage init callback 02055178, stage=%04x char=%u lives=%u\n",
            t.stage,t.character,t.lives);
        return 0x02055178u;
    }
};
}
