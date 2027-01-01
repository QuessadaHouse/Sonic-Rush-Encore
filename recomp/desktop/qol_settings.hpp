#pragma once
#include <array>
#include <cstdint>
#include <string_view>

namespace desktop {
// Capabilities must be set only by independently validated runtime hooks.
struct QoLFeatures {
    bool stomp=false,homingRush=false,homingEnhanced=false,superHover=false,restartAct=false,restartSpecial=false;
    constexpr bool homing()const{return homingRush||homingEnhanced;}
};
inline constexpr QoLFeatures verifiedQoLFeatures{true,true,false,false,true,false}; // Native Stomp, RUSH, and normal Act restart verified.
struct QoLPreferences {
    bool superForms=false,retrySpecial=true,stomp=false,airBoost=false;
    uint8_t homing=0; // 0 Original, 1 Rush, 2 Enhanced
    bool twoDigitLives=false,superHover=false,restartAct=false,restartSpecial=false;
};
constexpr bool operator==(const QoLPreferences&a,const QoLPreferences&b) noexcept {
    return a.superForms==b.superForms&&a.retrySpecial==b.retrySpecial&&a.stomp==b.stomp&&
           a.airBoost==b.airBoost&&a.homing==b.homing&&a.twoDigitLives==b.twoDigitLives&&
           a.superHover==b.superHover&&a.restartAct==b.restartAct&&a.restartSpecial==b.restartSpecial;
}
constexpr QoLPreferences gateQoL(QoLPreferences p,QoLFeatures f=verifiedQoLFeatures) noexcept {
    if(!f.stomp)p.stomp=false;
    if(p.homing>2||(p.homing==1&&!f.homingRush)||(p.homing==2&&!f.homingEnhanced))p.homing=0;
    if(!f.superHover)p.superHover=false;
    if(!f.restartAct)p.restartAct=false;
    if(!f.restartSpecial)p.restartSpecial=false;
    return p;
}
constexpr bool qolSpace(char c) noexcept{return c==' '||c=='\t'||c=='\r'||c=='\n';}
constexpr bool parseQoL(std::string_view s,QoLPreferences& result,QoLFeatures f=verifiedQoLFeatures) noexcept {
    size_t p=0;auto space=[&](){while(p<s.size()&&qolSpace(s[p]))++p;};space();
    if(p+2>s.size()||s[p]!='v'||s[p+1]<'1'||s[p+1]>'3')return false;
    unsigned version=unsigned(s[p+1]-'0'),count=version==1?5u:version==2?6u:9u;p+=2;
    unsigned v[9]{};
    for(unsigned i=0;i<count;++i){
        if(p>=s.size()||!qolSpace(s[p]))return false;space();
        if(p>=s.size()||s[p]<'0'||s[p]>(version==3&&i==4?'2':'1'))return false;
        v[i]=unsigned(s[p++]-'0');
    }
    space();if(p!=s.size()||(version<3&&(v[2]||v[4])))return false;
    result=gateQoL({bool(v[0]),bool(v[1]),bool(v[2]),bool(v[3]),uint8_t(v[4]),bool(v[5]),bool(v[6]),bool(v[7]),bool(v[8])},f);
    return true;
}
class QoLDraft {
public:
    enum Row { SuperForms, RetrySpecial, AirBoost, TwoDigitLives, Stomp, Homing, SuperHover, RestartAct, RestartSpecial, Apply, Count };
    static constexpr int maxVisible=7;
    QoLPreferences active{},draft{};
    bool superAvailable=false;
    QoLFeatures available=verifiedQoLFeatures;
    int row=RetrySpecial,scroll=0;
    std::array<int,Count> items{};
    int itemCount=0;
    constexpr void rebuild() noexcept {
        itemCount=0;
        auto add=[&](int x){items[itemCount++]=x;};
        if(superAvailable)add(SuperForms);
        add(RetrySpecial);add(AirBoost);add(TwoDigitLives);
        if(available.stomp)add(Stomp);if(available.homing())add(Homing);
        if(superAvailable&&available.superHover)add(SuperHover);
        if(available.restartAct)add(RestartAct);if(available.restartSpecial)add(RestartSpecial);
        add(Apply);
    }
    constexpr int first()const noexcept{return itemCount?items[0]:RetrySpecial;}
    constexpr int rows()const noexcept{return itemCount>maxVisible?maxVisible:itemCount;}
    constexpr int at(int i)const noexcept{return items[scroll+i];}
    constexpr void begin(bool canSuper,QoLFeatures f=verifiedQoLFeatures)noexcept{
        superAvailable=canSuper;available=f;active=gateQoL(active,f);draft=active;rebuild();row=first();scroll=0;
    }
    constexpr void cancel()noexcept{draft=active;row=first();scroll=0;}
    constexpr void move(int delta)noexcept{
        if(!itemCount)return;
        int n=0;while(n+1<itemCount&&items[n]!=row)++n;
        n=(n+delta+itemCount)%itemCount;row=items[n];
        if(n<scroll)scroll=n;
        if(n>=scroll+maxVisible)scroll=n-maxVisible+1;
    }
    constexpr bool toggle(int direction=1)noexcept{
        if(row==SuperForms&&superAvailable){draft.superForms=!draft.superForms;return true;}
        if(row==RetrySpecial){draft.retrySpecial=!draft.retrySpecial;return true;}
        if(row==AirBoost){draft.airBoost=!draft.airBoost;return true;}
        if(row==TwoDigitLives){draft.twoDigitLives=!draft.twoDigitLives;return true;}
        if(row==Stomp&&available.stomp){draft.stomp=!draft.stomp;return true;}
        if(row==Homing&&available.homing()){
            int n=draft.homing;
            for(int i=0;i<3;++i){n=(n+(direction<0?2:1))%3;if(n==0||(n==1&&available.homingRush)||(n==2&&available.homingEnhanced)){draft.homing=uint8_t(n);return true;}}
        }
        if(row==SuperHover&&superAvailable&&available.superHover){draft.superHover=!draft.superHover;return true;}
        if(row==RestartAct&&available.restartAct){draft.restartAct=!draft.restartAct;return true;}
        if(row==RestartSpecial&&available.restartSpecial){draft.restartSpecial=!draft.restartSpecial;return true;}
        return false;
    }
    constexpr void accept()noexcept{active=gateQoL(draft,available);}
};
}
