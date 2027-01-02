#pragma once
#include <pdh.h>
#include <pdhmsg.h>
#include <ctime>
#include <cstring>
#include <cmath>
#include "user_power.h"
#pragma comment(lib,"pdh.lib")

namespace Cpu {
using UserPower::NA;
using UserPower::CpuLimits;
struct Sample {
    unsigned package=NA,usage=NA,mhz=NA,temp=NA,pl1=NA,pl2=NA,thermal=NA,power=NA,edp=NA,throttle=NA;
    bool hw=false,aida=false,rapl=false;
    unsigned sum(unsigned gpu)const{return package==NA || gpu==NA || gpu>1500000 ? NA : package+gpu;}
};
inline Sample live;
inline ULONGLONG lastTick=0;
inline unsigned peak=0;
inline bool supported=false;
inline std::wstring name;
inline PDH_HQUERY query{};
inline PDH_HCOUNTER pkg{},usage{},clockMHz{};
inline void begin(){
    name=UserPower::ProcessorName();supported=UserPower::CpuModelSupported();
    if(PdhOpenQueryW(nullptr,0,&query)!=ERROR_SUCCESS)return;
    PdhAddEnglishCounterW(query,L"\\Energy Meter(RAPL_Package0_PKG)\\Power",0,&pkg);
    PdhAddEnglishCounterW(query,L"\\Processor Information(_Total)\\% Processor Time",0,&usage);
    PdhAddEnglishCounterW(query,L"\\Processor Information(_Total)\\Processor Frequency",0,&clockMHz);
    PdhCollectQueryData(query);
}
inline void close(){
    if(query)PdhCloseQuery(query);
    query=nullptr;pkg=usage=clockMHz=nullptr;
}
inline unsigned counter(PDH_HCOUNTER c,unsigned maxValue){
    PDH_FMT_COUNTERVALUE v{};
    if(!c || PdhGetFormattedCounterValue(c,PDH_FMT_DOUBLE|PDH_FMT_NOCAP100,nullptr,&v)!=ERROR_SUCCESS ||
       (v.CStatus!=PDH_CSTATUS_VALID_DATA && v.CStatus!=PDH_CSTATUS_NEW_DATA) ||
       !std::isfinite(v.doubleValue) || v.doubleValue<0 || v.doubleValue>maxValue)return NA;
    return unsigned(v.doubleValue+0.5);
}
// Optional, read-only SM2. Treat all external bytes as untrusted. None authorize writes.
template<typename T> inline T load(const BYTE* p){T v;memcpy(&v,p,sizeof(v));return v;}
inline bool parseHw(const BYTE* bytes,size_t len,long long now,Sample& s){
    if(len<44 || load<DWORD>(bytes)!=0x48576953 || load<DWORD>(bytes+4)!=1)return false;
    const auto stamp=load<long long>(bytes+12);
    if(stamp<now-10 || stamp>now+2)return false;
    const auto so=load<DWORD>(bytes+20),ss=load<DWORD>(bytes+24),sn=load<DWORD>(bytes+28);
    const auto ro=load<DWORD>(bytes+32),rs=load<DWORD>(bytes+36),rn=load<DWORD>(bytes+40);
    if(so<44 || so>len || ss<264 || sn>512 || sn>(len-so)/ss ||
       ro<so+size_t(sn)*ss || ro>len || rs<316 || rn>8192 || rn>(len-ro)/rs)return false;
    for(unsigned i=0;i<rn;++i){
        const auto p=bytes+ro+size_t(i)*rs;
        const auto index=load<DWORD>(p+4);
        if(index>=sn)continue;
        auto sensor=reinterpret_cast<const char*>(bytes+so+size_t(index)*ss+8);
        if(!memchr(sensor,0,128) || strncmp(sensor,"CPU [#0]",8))continue;
        char label[129]{};
        memcpy(label,p+12,128);
        const auto value=load<double>(p+284);
        if(!std::isfinite(value) || value<0 || value>1000)continue;
        const auto type=load<DWORD>(p);
        auto is=[&](const char* what){return !_stricmp(label,what);};
        const auto n=unsigned(value+0.5);
        if(type==1 && is("CPU Package") && n>0 && n<=125)s.temp=n;
        else if(type==5 && p[268]=='W' && !p[269] && value>0){
            if(is("CPU Package Power") && s.package==NA)s.package=unsigned(value*1000+.5);
            if(is("PL1 Power Limit (Dynamic)") || is("Power Limit 1 (Dynamic)"))s.pl1=n;
            if(is("PL2 Power Limit (Dynamic)") || is("Power Limit 2 (Dynamic)"))s.pl2=n;
        }else if(value==0 || value==1){
            if(is("Package/Ring Thermal Throttling") || is("Core Thermal Throttling"))s.thermal=s.thermal==1?1:n;
            if(is("Package/Ring Power Limit Exceeded") || is("Core Power Limit Exceeded"))s.power=s.power==1?1:n;
            if(is("IA: Electrical Design Point/Other (ICCmax,PL4,SVID,DDR RAPL)") ||
               is("IA: Electrical Design Point/Other (ICCmax,PL4,SVID,DDR RAPL,VR TDC)"))s.edp=n;
        }
    }
    return true;
}
inline void hwInfo(Sample& s){
    HANDLE file=OpenFileMappingW(FILE_MAP_READ,FALSE,L"Global\\HWiNFO_SENS_SM2");
    if(!file)return;
    auto bytes=static_cast<const BYTE*>(MapViewOfFile(file,FILE_MAP_READ,0,0,0));
    if(bytes){
        MEMORY_BASIC_INFORMATION m{};
        if(VirtualQuery(bytes,&m,sizeof(m)) && m.RegionSize<=16777216 && m.RegionSize>=44){
            const auto stamp=load<long long>(bytes+12);
            Sample candidate=s;
            if(parseHw(bytes,m.RegionSize,std::time(nullptr),candidate) && stamp==load<long long>(bytes+12)){
                s=candidate;s.hw=true;
            }
        }
        UnmapViewOfFile(bytes);
    }
    CloseHandle(file);
}
inline unsigned aidaValue(const wchar_t* key,unsigned high){
    wchar_t raw[64]{};DWORD size=sizeof(raw);
    if(RegGetValueW(HKEY_CURRENT_USER,L"Software\\FinalWire\\AIDA64\\SensorValues",key,
        RRF_RT_REG_SZ,nullptr,raw,&size)!=ERROR_SUCCESS)return NA;
    wchar_t* end=nullptr;double value=wcstod(raw,&end);
    if(end==raw || !std::isfinite(value) || value<0 || value>high || (*end && *end!=L' ' && *end!=L'%'))return NA;
    return unsigned(value+.5);
}
inline void sample(){
    Sample s;
    if(query && PdhCollectQueryData(query)==ERROR_SUCCESS){
        s.package=counter(pkg,500000);
        if(!s.package)s.package=NA;
        s.rapl=s.package!=NA;
        s.usage=counter(usage,100);
        s.mhz=counter(clockMHz,12000);
    }
    hwInfo(s);
    if(s.temp==NA){
        auto t=aidaValue(L"Value.TCPUPKG",125);
        if(t && t!=NA){s.temp=t;s.aida=true;}
    }
    s.throttle=aidaValue(L"Value.SCPUTHR",100);
    if(s.throttle!=NA)s.aida=true;
    live=s;lastTick=GetTickCount64();
    if(s.package!=NA)peak=(std::max)(s.package,peak);
}
}
