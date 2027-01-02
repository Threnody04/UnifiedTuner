#pragma once
#include "user_power.h"
#include <array>
#include <algorithm>
namespace Pcf {
using UserPower::Reading;
constexpr unsigned floorW=5, topW=250, stockW=175;
constexpr unsigned manualTestAboveW=200;
constexpr unsigned pcfMinMw=145000, platformBase=315000, platformMax=375000;
constexpr unsigned lastTrialMw=350000; // idle readback only, not a sustained rating
inline bool validPlatformTarget(unsigned total){
    return total>platformBase && total<=platformMax && total%1000==0;
}
// Interpolate over the device's default and usable headroom. Never round outside constraints.
inline std::array<unsigned,4> recommendations(const Reading& r,bool nvml){
    const unsigned low=nvml?r.minMw:(std::max)(r.minMw,pcfMinMw);
    const unsigned high=(std::min)(r.maxMw,nvml?r.nvmlCeilingMw():topW*1000);
    if(!low || low>high || r.maxMw==UserPower::NA)return {};
    const unsigned bottom=((std::max)(low,floorW*1000)+99)/100;
    const unsigned top=high/100;
    if(bottom>top)return {};
    const unsigned nominal=nvml?r.defaultMw:stockW*1000;
    const unsigned ref=nominal>=bottom*100 && nominal<=high?nominal/100:top;
    const unsigned first=top>ref && !nvml && top-ref>=3?ref:(std::max)(bottom,ref*55/100);
    const unsigned end=nvml?(std::min)(top,(std::max)(ref*125/100,bottom+3)):top;
    std::array<unsigned,4> result{};
    if(top-bottom<3){
        for(unsigned i=0;i<=top-bottom;i++)result[i]=(bottom+i)*100;
        return result;
    }
    const unsigned start=(std::min)(first,end-3);
    unsigned prev=bottom-1;
    for(unsigned i=0;i<4;i++){
        unsigned v=start+(end-start)*i/3;
        if(i && i<3 && end-start>=150)v=(v+25)/50*50;
        if(i && i<3 && end-start<150 && end-start>=30)v=(v+5)/10*10;
        if(nvml && i==2 && ref<end && ref>prev)v=ref;
        v=(std::clamp)(v,prev+1,end-(3-i));
        result[i]=v*100;prev=v;
    }
    return result;
}
inline bool supported(const Reading& r) {
    return !r.identity.empty() && r.driver==L"621.47" && r.omenGpu();
}
inline bool inRangeMw(const Reading& r,unsigned mw) {
    return supported(r) && mw>=pcfMinMw && mw<=topW*1000 && mw%100==0 &&
        r.maxMw!=UserPower::NA && r.maxMw>=stockW*1000 && r.minMw<=mw && mw<=r.maxMw;
}
inline bool inRange(const Reading& r,unsigned w){return w<=topW && inRangeMw(r,w*1000);}
inline bool readyMw(const Reading& r,unsigned mw) {
    return inRangeMw(r,mw) && mw!=stockW*1000 && r.ac && r.enforced==stockW*1000 &&
        r.events && !(r.reasons&0xe8ull) && r.temperature!=UserPower::NA && r.temperature>0 &&
        r.utilization<=100 && r.draw>0 && r.draw<=180000;
}
inline bool ready(const Reading& r,unsigned w){return w<=topW && readyMw(r,w*1000);}
inline bool platformReady(const Reading& r,unsigned total,unsigned gpuMw) {
    return r.platformBios() && inRangeMw(r,gpuMw) && validPlatformTarget(total) &&
        r.enforced==stockW*1000 && r.minMw==5000 && r.defaultMw==95000 &&
        r.ac && r.events && !(r.reasons&0xe8ull) && r.temperature>0 && r.temperature<=65 &&
        r.utilization<=15 && r.draw>0 && r.draw<65000;
}
enum State : long { Idle, Checking, Active, Returning, Restored, Rejected, Unverified };
enum Reason : long { None, Manual, ParentLost, Policy, Hardware, Thermal, Supply, SampleFault,
                     Driver, Conflict, OverPower, Stale, WorkerLost, Deadline, UserTemp, HardwareSlowdown };
struct View { State state=Idle; Reason reason=None; unsigned watts=0; long rc=0;
    unsigned targetMw=0;
    unsigned target()const{return targetMw?targetMw:watts*1000;}
    unsigned pcf=UserPower::NA, f7=UserPower::NA, total=UserPower::NA, platformTarget=0;
};
struct LimitsOption {
    unsigned minutes=0, celsius=0;
    bool temperatureReached(unsigned value) const { return celsius && value>=celsius; }
    bool valid() const { return minutes<=240 && (!celsius || (celsius>=50 && celsius<=95)); }
};
inline LimitsOption options{};
bool startMw(const Reading&,unsigned,unsigned platform=0);
inline bool start(const Reading& r,unsigned watts){return watts<=topW && startMw(r,watts*1000);}
View poll();
// Fresh read-only check for tuning. Never consumes transitions or feeds the watchdog.
bool activeSnapshot(const Reading& r,unsigned target,View& view);
void stop();
void close();
int child(const wchar_t*);
bool inspect(const Reading&); // No setter or write access needed
}
