#pragma once
#include "../stretch.hpp"
#include <thread>
#include <mutex>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <wrl/client.h>
#include "bench.hpp"

namespace desktop {
class Audio {
    Microsoft::WRL::ComPtr<IAudioClient> client;
    Microsoft::WRL::ComPtr<IAudioRenderClient> render;
    const unsigned rate;
    unsigned scale(unsigned n) const { return (n*rate+16412)/32824; }
    UINT32 capacity=0;
    bool running=false;
    unsigned observations=0,empty=0,dropped=0;
    uint64_t queued=0;
    double depth=0;
    std::chrono::steady_clock::time_point lastSubmit{};
    unsigned previousQueue=0;
    unsigned reserve=0,extended=0;
    bool silent=true;
    std::mutex lock;
    HANDLE wake=nullptr, stop=nullptr;
    std::thread worker;
    rush_audio::Continuity continuity;
    unsigned repaired=0;
    // Cover the measured 152 ms cold pipeline stall without permanently
    // adding that delay to the device queue.
    static constexpr int recoveryMs=160;
    // The render loop may block on shader creation, loading or Present.
    // WASAPI signals on each device period. Keep GetBuffer/ReleaseBuffer
    // paired on one thread and never race Stop, Reset or a real submission.
    void recover() {
        if(FAILED(CoInitializeEx(nullptr,COINIT_MULTITHREADED))) return;
        HANDLE events[]={stop,wake};
        while(WaitForMultipleObjects(2,events,FALSE,INFINITE)==WAIT_OBJECT_0+1) {
            std::unique_lock<std::mutex> guard(lock);
            UINT32 padding=0;
            if(!running || FAILED(client->GetCurrentPadding(&padding))) continue;
            const unsigned quantum=(rate+99)/100;
            if(padding>quantum) continue;
            // Give the mixer a chance to deliver real PCM before the next
            // 10 ms device period. Never hold the producer lock while waiting.
            if(padding>quantum/2) {
                guard.unlock();
                if(WaitForMultipleObjects(2,events,FALSE,4)==WAIT_OBJECT_0) break;
                guard.lock();
                if(!running || FAILED(client->GetCurrentPadding(&padding)) || padding>quantum) continue;
            }
            // Cross the next endpoint deadline with 4 ms to spare. A full
            // quantum on every near miss delays the next real mixer batch.
            const unsigned fill=std::min(quantum,quantum+rate/250-padding);
            if(capacity-padding<fill) continue;
            // Count missed deadlines even if fresh PCM arrives before push().
            if(!padding) ++empty;
            BYTE* dst=nullptr;
            if(FAILED(render->GetBuffer(fill,&dst))) continue;
            int count=continuity.fill(reinterpret_cast<short*>(dst),fill,0);
            if(SUCCEEDED(render->ReleaseBuffer(count,0))) repaired+=count;
        }
        CoUninitialize();
    }
    bool open() {
        Microsoft::WRL::ComPtr<IMMDeviceEnumerator> devices;
        Microsoft::WRL::ComPtr<IMMDevice> endpoint;
        if(FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator),nullptr,CLSCTX_ALL,IID_PPV_ARGS(&devices))) ||
           FAILED(devices->GetDefaultAudioEndpoint(eRender,eConsole,&endpoint)) ||
           FAILED(endpoint->Activate(__uuidof(IAudioClient),CLSCTX_ALL,nullptr,
                                    reinterpret_cast<void**>(client.GetAddressOf())))) return false;
        WAVEFORMATEX fmt{WAVE_FORMAT_PCM,2,rate,4*rate,4,16,0};
        HRESULT hr=client->Initialize(AUDCLNT_SHAREMODE_SHARED,AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM |
            AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY | AUDCLNT_STREAMFLAGS_EVENTCALLBACK,800000,0,&fmt,nullptr);
        if(FAILED(hr) || FAILED(client->GetBufferSize(&capacity)) ||
           FAILED(client->GetService(IID_PPV_ARGS(&render)))) return false;
        wake=CreateEventW(nullptr,FALSE,FALSE,nullptr);
        stop=CreateEventW(nullptr,TRUE,FALSE,nullptr);
        if(!wake || !stop || FAILED(client->SetEventHandle(wake))) return false;
        continuity.reset(rate,recoveryMs);
        worker=std::thread(&Audio::recover,this);
        fprintf(stderr,"audio=WASAPI capacity=%u rate=%u\n",capacity,rate);
        return true;
    }
public:
    bool available=false;
    explicit Audio(unsigned outputRate=32824):rate(outputRate) { depth=scale(1010); available=open(); }
    void pause() {
        std::lock_guard<std::mutex> guard(lock);
        continuity.reset(rate,recoveryMs);
        if(running) {
            client->Stop();
            client->Reset();
            running=false;
            silent=true;
            reserve=0;
            depth=scale(1010);
        }
    }
    bool push(short (&data)[4096],unsigned frames,bool slow) {
        if(!available) return false;
        if(!frames) return true;
        // Do not start the endpoint clock during silent firmware boot.
        if(silent && std::all_of(data,data+2*frames,[](short v){return v==0;})) return true;
        silent=false;
        std::lock_guard<std::mutex> guard(lock);
        UINT32 padding=0;
        if(FAILED(client->GetCurrentPadding(&padding))) return false;
        const auto now=std::chrono::steady_clock::now();
        if(running && !padding) {
            if(empty<4) fprintf(stderr,"audio exhausted after %u observations, gap_ms=%.2f previous_ms=%.2f\n",
                observations,std::chrono::duration<double,std::milli>(now-lastSubmit).count(),
                previousQueue*1000./rate);
            ++empty;
        }
        // A slow guest tick can consume a whole 10 ms device quantum.
        // Use the stereo overlap already tested on Android to temporarily
        // widen the reserve instead of raising latency for the entire level.
        // Post-submit watermarks at 32824 Hz. Leave the last 10 ms
        // endpoint quantum intact and decay the boost after a slow frame.
        if(slow) reserve=24;
        else if(reserve) --reserve;
        unsigned input=frames;
        depth+=(double(padding+frames)-depth)/16;
        const unsigned extra=scale(128),reserveFrames=scale(176),tailFrames=reserveFrames-extra;
        if(running && frames>extra && tailFrames<=128) {
            if(padding+frames<scale(reserve?885u:740u) && depth<scale(1100) &&
               frames+reserveFrames<=2048 && padding+frames+reserveFrames<=capacity) {
                short tail[128*2];
                std::copy_n(data+2*(frames-tailFrames),2*tailFrames,tail);
                int used=rush_audio::extend(data,frames+extra,frames,reserveFrames,scale(256));
                if(used>0) {
                    unsigned remain=frames-used;
                    if(remain<=tailFrames) {
                        std::copy_n(tail+2*(tailFrames-remain),2*remain,data+2*(frames+extra));
                        frames+=extra+remain;
                        input=frames;
                        ++extended;
                    }
                }
            } else if(depth>scale(1400)) frames-=scale(9);
            else if(depth>scale(reserve?1120:1030)) frames-=depth>scale(1120)?scale(3):1;
            else if(depth<scale(985)) ++frames;
        }
        if(frames+padding>capacity) { dropped+=frames; return true; }
        BYTE* dst=nullptr;
        if(FAILED(render->GetBuffer(frames,&dst))) return false;
        if(frames==input) memcpy(dst,data,frames*4);
        else {
            auto* output=reinterpret_cast<short*>(dst);
            for(unsigned i=0;i<frames;i++) {
                unsigned pos=i*(input-1), index=pos/(frames-1), frac=pos%(frames-1);
                for(int c=0;c<2;c++) {
                    int a=data[2*index+c], b=data[2*std::min(index+1,input-1)+c];
                    output[2*i+c]=short(a+(b-a)*int(frac)/int(frames-1));
                }
            }
        }
        continuity.fill(reinterpret_cast<short*>(dst),frames,frames);
        if(FAILED(render->ReleaseBuffer(frames,0))) return false;
        // Prime an extra guest burst for the first device callbacks.
        // Keep one burst free, even on endpoints with a smaller buffer.
        const auto prime=std::min(capacity-std::min(capacity/3,rate/55),rate*58/1000);
        if(!running && frames+padding>=prime) {
            if(FAILED(client->Start())) return false;
            running=true;
        }
        previousQueue=padding+frames;
        lastSubmit=now;
        if(running) { ++observations; queued+=padding+frames; }
        return true;
    }
    bench::AudioCounters counters() {
        std::lock_guard<std::mutex> guard(lock);
        return {observations,empty,dropped,extended,repaired,observations?double(queued)*1000/rate/observations:0.};
    }
    void report(const char* phase) {
        std::lock_guard<std::mutex> guard(lock);
        fprintf(stderr,"audio phase=%s samples=%u queue_ms=%.2f empty=%u dropped=%u extended=%u reconstructed=%u\n",
            phase,observations,observations?double(queued)*1000/rate/observations:0.,empty,dropped,extended,repaired);
        repaired=0;
        observations=empty=dropped=extended=0;
        queued=0;
    }
    ~Audio() {
        pause();
        if(worker.joinable()) { SetEvent(stop); worker.join(); }
        render.Reset();
        client.Reset();
        if(wake) CloseHandle(wake);
        if(stop) CloseHandle(stop);
    }
};
}
