#pragma once
#include "user_power.h"
namespace Pcf {
using UserPower::Reading;
constexpr unsigned floorW=150, topW=250, stockW=175;
constexpr unsigned manualTestAboveW=200;
constexpr unsigned presets[]={175,200,225,250};
inline bool supported(const Reading& r) {
    return !r.identity.empty() && r.driver==L"621.47" &&
        r.gpu.find(L"RTX 5090 Laptop")!=std::wstring::npos &&
        r.hpStatus.find(L"HP 8E9A ")==0;
}
inline bool inRangeMw(const Reading& r,unsigned mw) {
    return supported(r) && mw>=floorW*1000 && mw<=topW*1000 && mw%100==0 &&
        r.maxMw!=UserPower::NA && r.maxMw>=stockW*1000 && r.minMw<=mw && mw<=r.maxMw;
}
inline bool inRange(const Reading& r,unsigned w){return w<=topW && inRangeMw(r,w*1000);}
inline bool readyMw(const Reading& r,unsigned mw) {
    return inRangeMw(r,mw) && mw!=stockW*1000 && r.ac && r.enforced==stockW*1000 &&
        r.events && !(r.reasons&0xe8ull) && r.temperature!=UserPower::NA && r.temperature>0 &&
        r.utilization<=100 && r.draw>0 && r.draw<=180000;
}
inline bool ready(const Reading& r,unsigned w){return w<=topW && readyMw(r,w*1000);}
enum State : long { Idle, Checking, Active, Returning, Restored, Rejected, Unverified };
enum Reason : long { None, Manual, ParentLost, Policy, Hardware, Thermal, Supply, SampleFault,
                     Driver, Conflict, OverPower, Stale, WorkerLost, Deadline, UserTemp };
struct View { State state=Idle; Reason reason=None; unsigned watts=0; long rc=0;
    unsigned targetMw=0;
    unsigned target()const{return targetMw?targetMw:watts*1000;}
    unsigned pcf=UserPower::NA, f7=UserPower::NA, total=UserPower::NA;
};
struct LimitsOption {
    unsigned minutes=0, celsius=0;
    bool valid() const { return minutes<=240 && (!celsius || (celsius>=50 && celsius<=95)); }
};
inline LimitsOption options{};
bool startMw(const Reading&,unsigned);
inline bool start(const Reading& r,unsigned watts){return watts<=topW && startMw(r,watts*1000);}
View poll();
// Fresh read-only check for tuning. Never consumes transitions or feeds the watchdog.
bool activeSnapshot(const Reading& r,unsigned target,View& view);
void stop();
void close();
int child(const wchar_t*);
bool inspect(const Reading&); // No setter or write access needed
}
