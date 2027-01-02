#pragma once
#include <string>
#include <vector>

namespace UserPower {
constexpr unsigned NA = ~0u;
// NVIDIA nvmlFieldValue_t on Windows x64. Scope zero means GPU, never module.
struct FieldValue {
    unsigned id=0,scope=0;
    long long timestamp=0,latency=0;
    unsigned type=0;
    int status=-1;
    union { unsigned ui; unsigned long ul; unsigned long long ull=0; } value;
    unsigned wattsMw(unsigned expected) const {
        if(id!=expected || scope!=0 || status!=0 || timestamp<=0)return NA;
        const auto raw=type==1?value.ui:type==2?value.ul:type==3?value.ull:0ull;
        return raw && raw<NA?unsigned(raw):NA;
    }
};
static_assert(sizeof(FieldValue)==40);
// OMEN Dojo_ARLHXR_N22RX11, profile 20260701. Recheck UI ranges before every submission.
struct CpuLimits {
    unsigned sustained=0,burst=0,peak=0,amps=0;
    inline static constexpr unsigned low[4]={35,35,169,200},high[4]={180,210,350,320};
    static constexpr CpuLimits defaults(){return {160,160,291,263};}
    unsigned& at(int i){return i==0?sustained:i==1?burst:i==2?peak:amps;}
    unsigned at(int i)const{return i==0?sustained:i==1?burst:i==2?peak:amps;}
    bool valid(bool allowMissingPeak=false)const{
        for(int i=0;i<4;i++){
            if(i==2 && allowMissingPeak && !peak)continue;
            if(at(i)<low[i] || at(i)>high[i])return false;
        }
        return sustained<=burst && (burst<=peak || (allowMissingPeak && !peak));
    }
    bool operator==(const CpuLimits& b)const{
        return sustained==b.sustained && burst==b.burst && peak==b.peak && amps==b.amps;
    }
    bool operator!=(const CpuLimits& b)const{return !(*this==b);}
};
std::wstring ProcessorName();
bool CpuModelSupported();

// HP 8E9A F.06 GC21/GC22: preserve live DSTA and GPSV, only change CTGP / DTGP.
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
struct Host {
    std::wstring manufacturer,board,bios;
    bool hp()const{
        return !_wcsicmp(manufacturer.c_str(),L"HP") || !_wcsicmp(manufacturer.c_str(),L"Hewlett-Packard");
    }
    bool omen()const{return hp() && !_wcsicmp(board.c_str(),L"8E9A");}
    bool same(const Host& other)const{
        return manufacturer==other.manufacturer && board==other.board && bios==other.bios;
    }
};
struct Adapter {
    unsigned index=NA;
    std::wstring name,uuid;
};
// An ordinal is a UI label only. Do not switch to the first card if a previously
// selected UUID disappears, is duplicated or cannot be read.
inline unsigned resolveAdapter(const std::vector<Adapter>& devices,const std::wstring& selected){
    if(selected.empty())return devices.size()==1?0u:NA;
    unsigned found=NA;
    for(unsigned i=0;i<devices.size();++i)if(devices[i].uuid==selected){
        if(found!=NA)return NA;
        found=i;
    }
    return found;
}
struct Reading {
    Host host;
    unsigned pciDevice=NA,pciSubsystem=NA;
    std::wstring vbios;
    std::vector<Adapter> adapters;
    unsigned adapter=NA;
    bool single()const{return adapters.size()==1 && adapter==0;}
    bool needsPicker()const{return adapters.size()>1 || (!adapters.empty() && adapter==NA);}
    bool omenGpu()const{
        return single() && host.omen() && pciDevice==0x2C5810DE && pciSubsystem==0x8E9A103C && (gpu==L"NVIDIA GeForce RTX 5090 Laptop GPU" || gpu==L"GeForce RTX 5090 Laptop GPU");
    }
    bool platformBios()const{return omenGpu() && !_wcsicmp(host.bios.c_str(),L"F.06");}
    bool sameDevice(const Reading& b)const{
        return !identity.empty() && identity==b.identity && gpu==b.gpu && host.same(b.host) &&
            driver==b.driver && pciDevice==b.pciDevice && pciSubsystem==b.pciSubsystem && vbios==b.vbios &&
            adapters.size()==b.adapters.size();
    }
    unsigned minMw=NA, maxMw=NA, request=NA, enforced=NA, draw=NA;
    unsigned defaultMw=NA, graphicsMHz=NA, memoryMHz=NA, fanPct=NA;
    unsigned hp=NA, temperature=NA, utilization=NA;
    unsigned long long reasons=0;
    bool events=false, setter=false, ac=false;
    std::wstring driver, gpu, hpStatus, nvStatus, identity;

    // Direct NVML writes do not use the PCF worker or its recovery checks.
    unsigned nvmlCeilingMw() const {
        return host.omen() && gpu.find(L"RTX 5090 Laptop")!=std::wstring::npos
            ? 200000u : 250000u;
    }
    bool hasNvmlRange() const {
        return !identity.empty() && minMw>0 && minMw<=maxMw && maxMw!=NA &&
            minMw<=nvmlCeilingMw() && maxMw>=5000;
    }
    bool requestKnown() const {
        return setter && minMw>0 && minMw<=request && request<=maxMw && maxMw!=NA;
    }
    bool nvmlAvailable()const{
        return hasNvmlRange() && requestKnown() && request<=nvmlCeilingMw() && request>=5000 && request%100==0;
    }
    bool eligible(Target t) const {
        if (!ac) return false;
        if (t.path==Path::HP) return hp<=3 && t.value<=3;
        return t.path==Path::NVML && nvmlAvailable() && t.value>=5000 && t.value%100==0 && t.value>=minMw && t.value<=maxMw && t.value<=nvmlCeilingMw();
    }
    Target current(Path p) const { return {p,p==Path::HP?hp:request}; }
};
inline std::vector<Target> Choices(const Reading& r) {
    std::vector<Target> list;
    if(r.identity.empty()) return list;
    if (r.hp<=3) for(unsigned i=0;i<=3;i++) list.push_back({Path::HP,i});
    if (r.nvmlAvailable())
        for(unsigned w=r.nvmlCeilingMw()/1000;w>=5;--w)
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
// Resolve the active backend first. An HP profile number is not a wattage.
// A PCF session is released by its owner and never goes through this setter.
inline Target powerDefault(const Reading& r,const Session& session,Path selected){
    const Path path=session.pending()?session.original.path:selected;
    if(path==Path::None || r.identity.empty())return {};
    if(path==Path::NVML && r.defaultMw!=NA && r.defaultMw && r.defaultMw%100==0){
        const Target factory{path,r.defaultMw};
        if(session.allowed(r,factory))return factory;
    }
    if(session.pending() && session.allowed(r,session.original))return session.original;
    return {};
}
template<class ProbeFn, class WriteFn, class WaitFn>
bool RunChange(Session& session,const Reading& displayed,Target t,std::wstring& message,
               ProbeFn probe, WriteFn write, WaitFn wait,bool restoring=false) {
    Reading r=probe();
    if((restoring && (!(powerDefault(r,session,t.path)==t) || !(powerDefault(displayed,session,t.path)==t))) ||
        (t.path==Path::NVML && (r.minMw!=displayed.minMw || r.maxMw!=displayed.maxMw || r.defaultMw!=displayed.defaultMw)) ||
        !session.allowed(r,t) || !r.sameDevice(displayed) || !(r.current(t.path)==displayed.current(t.path))) {
        message=L"Power source, active policy or limits changed. Refresh."; return false;
    }
    Target before=r.current(t.path);
    if(before==t) { if(restoring)session={};message=L"Already selected."; return true; }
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
        seen=after.sameDevice(r) ? after.current(t.path) : Target{};
        if(seen==t) break;
    }
    if(seen==t) {
        if(restoring)session={};else session.record(r,seen);
        message=L"Policy readback matched.";
        return true;
    }
    // Keep a recovery target on ambiguous readback, including failed undo.
    if(!(seen==before) && !(session.pending() && t==session.original)) session.record(r,t);
    message=L"Unconfirmed policy. Refresh before retrying. Return code "+std::to_wstring(outcome.code);
    return false;
}
Reading Probe();
bool ChooseAdapter(const Reading&,unsigned);
void Sample(Reading&);
void SampleClocks(Reading&);
bool sameLimits(const Reading&);
void Shutdown();
bool Change(Session&,const Reading&,Target,std::wstring&,bool restoring=false);
}
