#pragma once
// "--bench ROUTE FRAMES NAME": plays one fixed route in a visible window, with
// sound and the normal 60 Hz pacing, and writes what the PC really delivered.
// Uses no save file.
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace bench {
using Clock=std::chrono::steady_clock;
inline bool on=false,boss=false,special=false,running=false;
inline int zone=0; inline unsigned frames=1200,age=0,boot=0;
inline std::string name="bench";
struct Row { float work,interval,emu,gpu,compose,present; uint8_t drawn; };
inline std::vector<Row> rows;
inline Clock::time_point top,last;
inline uint64_t pcm=1469598103934665603ull;
inline unsigned long long cpuStart=0;
inline uint64_t hash(const void* p,size_t n,uint64_t h=1469598103934665603ull) {
    auto c=static_cast<const uint8_t*>(p); while(n--) { h^=*c++; h*=1099511628211ull; } return h;
}
inline unsigned long long cpuTime() {
    FILETIME a,b,k,u; GetProcessTimes(GetCurrentProcess(),&a,&b,&k,&u);
    auto v=[](FILETIME f){return (unsigned long long)f.dwHighDateTime<<32|f.dwLowDateTime;}; return v(k)+v(u);
}
inline bool parse(int argc,char** argv) {
    if(argc<2 || std::strcmp(argv[1],"--bench")) return false;
    const std::string r=argc>2?argv[2]:"z11";
    if(r.size()==3 && r[0]=='z') zone=(r[1]-'1')|((r[2]-'1')<<8);
    else if(r.size()==5 && r.compare(0,4,"boss")==0) { zone=r[4]-'1'; boss=true; }
    else if(r.size()==8 && r.compare(0,7,"special")==0) { zone=r[7]-'1'; special=true; }
    else return false;
    if(argc>3) frames=std::clamp(std::atoi(argv[3]),60,20000);
    if(argc>4) name=argv[4];
    rows.reserve(frames); return on=true;
}
// Fixed inputs: run right, boost in bursts, jump, crouch. Same for every build.
inline unsigned keys() {
    if(special) { const unsigned x=40+(age*3)%176,y=100+(age/7)%60; return (x<<12)|(y<<20)|(age%97<90?1u<<28:0); }
    unsigned k=(boss && age%240>=150)?32u:16u;
    if(age%180>=40 && age%180<95) k|=1024u;
    if(age%75<12) k|=1u;
    return k;
}
struct AudioCounters { unsigned samples=0,empty=0,dropped=0,extended=0,reconstructed=0; double queueMs=0; };
inline void finish(const AudioCounters& a,unsigned rate,bool compute,bool lowSpec,uint64_t ram,int w,int h) {
    const double sec=std::chrono::duration<double>(last-top).count();
    if(auto f=std::fopen((name+".csv").c_str(),"w")) {
        std::fputs("work_ms,interval_ms,emu_ms,gpu_wait_ms,audio_compose_ms,present_ms,drawn\n",f);
        for(auto& r:rows) std::fprintf(f,"%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%d\n",r.work,r.interval,r.emu,r.gpu,r.compose,r.present,r.drawn);
        std::fclose(f);
    }
    auto q=[](std::vector<float> v,double p){ if(v.empty())return 0.f; std::sort(v.begin(),v.end()); return v[std::min(v.size()-1,size_t(v.size()*p))]; };
    // "work" includes the wait for the display. "active" leaves that out: it is
    // the time this PC really needs per frame, comparable in every window mode.
    std::vector<float> wk,iv,ac; double sums[5]{}; double active=0; unsigned activeOver=0; unsigned over=0,late=0,drawn=0; double total=0;
    for(auto& r:rows) { wk.push_back(r.work); iv.push_back(r.interval); ac.push_back(r.work-r.present); active+=ac.back(); activeOver+=ac.back()>16.67f; over+=r.work>16.67f; late+=r.interval>25; drawn+=r.drawn; total+=r.interval;
        sums[0]+=r.work;sums[1]+=r.emu;sums[2]+=r.gpu;sums[3]+=r.compose;sums[4]+=r.present; }
    const double n=std::max<size_t>(1,rows.size()); (void)sec;
    SYSTEM_INFO si{}; GetSystemInfo(&si); SYSTEM_POWER_STATUS ps{}; GetSystemPowerStatus(&ps);
    if(auto f=std::fopen((name+".txt").c_str(),"w")) {
        const double cpu=double(cpuTime()-cpuStart)/1e4;
        std::fprintf(f,"frames=%zu\ngame_fps=%.2f\nspeed_percent=%.1f\npictures_per_second=%.2f\nwork_mean_ms=%.3f\nwork_p95_ms=%.3f\nwork_p99_ms=%.3f\nwork_max_ms=%.3f\nwork_over_16_67=%u\n"
            "interval_p95_ms=%.3f\ninterval_p99_ms=%.3f\ninterval_over_25=%u\nemu_mean_ms=%.3f\ngpu_wait_mean_ms=%.3f\naudio_compose_mean_ms=%.3f\npresent_mean_ms=%.3f\n",
            rows.size(),1000*n/total,100000*n/total/60,1000*drawn/total,sums[0]/n,q(wk,.95),q(wk,.99),q(wk,1),over,q(iv,.95),q(iv,.99),late,sums[1]/n,sums[2]/n,sums[3]/n,sums[4]/n);
        std::fprintf(f,"active_mean_ms=%.3f\nactive_p95_ms=%.3f\nactive_p99_ms=%.3f\nactive_over_16_67=%u\n",active/n,q(ac,.95),q(ac,.99),activeOver);
        std::fprintf(f,"cpu_percent_of_pc=%.1f\ncpu_cores_busy=%.2f\nlogical_cpus=%u\non_mains_power=%d\nbattery_percent=%d\n",100*cpu/total/si.dwNumberOfProcessors,cpu/total,unsigned(si.dwNumberOfProcessors),int(ps.ACLineStatus),int(ps.BatteryLifePercent));
        std::fprintf(f,"audio_queue_ms=%.2f\naudio_empty=%u\naudio_dropped=%u\naudio_stretched_pushes=%u\naudio_reconstructed_frames=%u\naudio_reconstructed_percent=%.2f\n",a.queueMs,a.empty,a.dropped,a.extended,a.reconstructed,100.*a.reconstructed*1000/rate/total);
        std::fprintf(f,"renderer=%s\nlow_spec=%d\nwindow=%dx%d\npcm=%016llx\nram=%016llx\n",compute?"hardware":"software",int(lowSpec),w,h,(unsigned long long)pcm,(unsigned long long)ram);
        std::fclose(f);
    }
}
}
