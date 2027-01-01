#pragma once
#include <string>
#include <vector>

namespace UserPower {
constexpr unsigned NA = ~0u;
// HP 8E9A F.06 GC21/GC22: only CTGP and DTGP belong to the selected profile.
// DSTA and GPSV are separate firmware controls. Preserve their live bytes.
struct HpProfile {
    unsigned char bytes[4]{};
    unsigned level() const {
        if(bytes[0]>1 || bytes[1]>2 || (!bytes[0] && bytes[1])) return NA;
        return bytes[0]+bytes[1];
    }
    bool select(unsigned target) {
        if(target>3 || level()==NA) return false;
        bytes[0]=target?1:0;
        bytes[1]=static_cast<unsigned char>(target?target-1:0);
        return true;
    }
};
struct WriteOutcome {
    bool attempted;
    int code;
};
inline bool PrepareHpChange(HpProfile& live,unsigned expected,unsigned desired,bool ac) {
    return ac && expected<=3 && live.level()==expected && live.select(desired);
}
enum class Path { None, HP, NVML };
struct Target {
    Path path = Path::None;
    unsigned value = NA; // HP profile index or NVML milliwatts
    bool operator==(Target x) const { return path == x.path && value == x.value; }
};
struct Reading {
    unsigned minMw=NA, maxMw=NA, request=NA, enforced=NA, draw=NA;
    unsigned defaultMw=NA, graphicsMHz=NA, memoryMHz=NA, fanPct=NA;
    unsigned hp=NA, temperature=NA, utilization=NA;
    unsigned long long reasons=0;
    bool events=false, setter=false, ac=false;
    std::wstring driver, gpu, hpStatus, nvStatus, identity;

    // Direct NVML writes do not use the PCF worker or its recovery checks.
    unsigned nvmlCeilingMw() const {
        return hpStatus.find(L"HP 8E9A ")==0 && gpu.find(L"RTX 5090 Laptop")!=std::wstring::npos
            ? 200000u : 250000u;
    }
    bool requestKnown() const {
        return setter && minMw>0 && minMw<=request && request<=maxMw && maxMw!=NA;
    }
    bool eligible(Target t) const {
        if (!ac) return false;
        if (t.path==Path::HP) return hp<=3 && t.value<=3;
        return t.path==Path::NVML && requestKnown() && t.value>=minMw && t.value<=maxMw && t.value<=nvmlCeilingMw();
    }
    Target current(Path p) const { return {p,p==Path::HP?hp:request}; }
};
inline std::vector<Target> Choices(const Reading& r) {
    std::vector<Target> list;
    if(r.identity.empty()) return list;
    if (r.hp<=3) for(unsigned i=0;i<=3;i++) list.push_back({Path::HP,i});
    if (r.requestKnown() && r.request<=r.nvmlCeilingMw())
        for(unsigned w=r.nvmlCeilingMw()/1000;w>0;--w)
            if(w*1000>=r.minMw && w*1000<=r.maxMw) list.push_back({Path::NVML,w*1000});
    return list;
}
struct Session {
    Target original, last;
    std::wstring identity;
    bool pending() const { return original.path!=Path::None; }
    void reconcile(const Reading& r) {
        if(pending() && identity==r.identity && r.current(original.path)==original) *this={};
    }
    bool allowed(const Reading& r,Target t) const {
        if(!r.eligible(t) || r.identity.empty()) return false;
        if(!pending()) return r.eligible(r.current(t.path));
        return identity==r.identity && original.path==t.path && r.eligible(original) && r.current(t.path)==last;
    }
    void record(const Reading& r,Target after) {
        if(!pending()) { original=r.current(after.path); identity=r.identity; }
        last=after;
        if(original==last) *this={};
    }
};
template<class ProbeFn, class WriteFn, class WaitFn>
bool RunChange(Session& session,const Reading& displayed,Target t,std::wstring& message,
               ProbeFn probe, WriteFn write, WaitFn wait) {
    Reading r=probe();
    if(!session.allowed(r,t) || r.identity!=displayed.identity || !(r.current(t.path)==displayed.current(t.path))) {
        message=L"Power source, active policy or limits changed. Refresh."; return false;
    }
    Target before=r.current(t.path);
    if(before==t) { message=L"Already selected."; return true; }
    const WriteOutcome outcome=write(t,before);
    if(!outcome.attempted) {
        message=L"No request sent. Refresh power and policy. Return code "+std::to_wstring(outcome.code);
        return false;
    }
    // Even a transport error can follow a successful firmware update. Never send a blind retry.
    Target seen;
    for(int i=0;i<3;i++) {
        wait();
        Reading after=probe();
        seen=after.identity==r.identity ? after.current(t.path) : Target{};
        if(seen==t) break;
    }
    if(seen==t) {
        session.record(r,seen);
        message=L"Policy readback matched.";
        return true;
    }
    // Keep a recovery target on ambiguous readback, including failed undo.
    if(!(seen==before) && !(session.pending() && t==session.original)) session.record(r,t);
    message=L"Unconfirmed policy. Refresh before retrying. Return code "+std::to_wstring(outcome.code);
    return false;
}
Reading Probe();
void Sample(Reading&);
void SampleClocks(Reading&);
bool sameLimits(const Reading&);
void Shutdown();
bool Change(Session&,const Reading&,Target,std::wstring&);
}
