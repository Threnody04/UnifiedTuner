#pragma once
#include <string>

namespace Pcf::Guard {
struct Limits {
    unsigned enforced=0, pcf=0, f7=0, total=0;
};
enum class Decision { Checking, Active, Release };
struct Monitor {
    static constexpr unsigned tolerance=2000, maximumDip=20000;
    static constexpr unsigned badLimit=3, goodLimit=3, maxStartup=8;
    bool strict=false; // isolated validation tools require exact samples
    unsigned bad=0, good=0, startup=0;
    bool active=false;

    bool validPlatform(unsigned target,unsigned value) const {
        // Require exact startup and baseline. A lower in-band budget is a clamp.
        return value==target || (active && !strict && value>=315000 && value<target);
    }
    bool hardFault(unsigned target,unsigned value) const {
        if(value<145000 || value>target)return true;
        if(strict)return value!=target;
        if(active)return false;
        return (target>175000 && value<=175000) || target-value>maximumDip;
    }
    Decision step(unsigned target,const Limits& v) {
        if(hardFault(target,v.enforced) || hardFault(target,v.pcf) || hardFault(target,v.f7))
            return Decision::Release;
        // After confirmation a lower cap can persist under load. Never reassert it.
        if(active)return Decision::Active;
        const bool dip=target-v.enforced>tolerance || target-v.pcf>tolerance || target-v.f7>tolerance;
        // One streak across sources so rotating mismatches cannot mask each other.
        if(dip){
            good=0;
            if(++bad>=badLimit)return Decision::Release;
        }else{
            bad=0;
            if(++good>=goodLimit)active=true;
        }
        if(!active && ++startup>=maxStartup)return Decision::Release;
        return active ? Decision::Active : Decision::Checking;
    }
};

// Shared device classification for preflight and live monitoring. Only this
// WHEA 17 endpoint (15B7:5050, class field 0x8802, 0000:01:00.0) was verified
// as independent NVMe on HP 8E9A. Unknown endpoints and NVIDIA audio stay in scope.
inline constexpr wchar_t filter[]=LR"query(<QueryList><Query Id="0" Path="System">
<Select Path="System">*[System[(Level=1 or Level=2 or Level=3) and (Provider[@Name='Microsoft-Windows-WHEA-Logger'] or Provider[@Name='nvlddmkm'] or Provider[@Name='Display'] or Provider[@Name='Microsoft-Windows-DxgKrnl'] or Provider[@Name='disk'] or Provider[@Name='stornvme']) and TimeCreated[timediff(@SystemTime)&lt;=60000]]]</Select>
<Suppress Path="System">*[System[Provider[@Name='Microsoft-Windows-WHEA-Logger'] and EventID=17 and Level=3 and Version=1] and
EventData[Data[@Name='PortType']=0 and Data[@Name='VendorID']=5559 and Data[@Name='DeviceID']=20560 and
Data[@Name='ClassCode']=34818 and Data[@Name='Segment']=0 and Data[@Name='Bus']=1 and Data[@Name='Device']=0 and Data[@Name='Function']=0 and
Data[@Name='SecondaryBus']=0 and Data[@Name='SecondaryDevice']=0 and Data[@Name='SecondaryFunction']=0]]</Suppress>
</Query></QueryList>)query";
// Do not discard late-delivered events after the subscription has started.
inline std::wstring liveFilter(){
    std::wstring result(filter);
    constexpr wchar_t window[]=L" and TimeCreated[timediff(@SystemTime)&lt;=60000]";
    const auto pos=result.find(window);
    if(pos==std::wstring::npos)return {};
    result.erase(pos,sizeof(window)/sizeof(wchar_t)-1);
    return result;
}
}
