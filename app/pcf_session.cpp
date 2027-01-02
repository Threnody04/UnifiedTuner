#define NOMINMAX
#include <Windows.h>
#include <winevt.h>
#include <powrprof.h>
#pragma comment(lib,"PowrProf.lib")
#include <algorithm>
#include <cstdint>
#include <cwchar>
#include "pcf_session.h"
#include "pcf_guard.h"
#pragma comment(lib,"wevtapi.lib")

namespace Pcf {
namespace {
constexpr unsigned base=stockW*1000;
struct Shared {
    volatile LONG state,reason,cancel,rc;
    volatile LONG64 beat;
    DWORD owner,targetMw,platform;
    LimitsOption limits;
    volatile LONG64 pair,sampled;
    volatile LONG total;
    wchar_t gpu[192];
};
struct Handle {
    HANDLE h=nullptr;
    ~Handle(){if(h)CloseHandle(h);}
};
struct Device {
    HMODULE dll=nullptr;
    using Query=void*(__cdecl*)(unsigned);
    using Session=int(__cdecl*)();
    using Mode=int(__cdecl*)(int);
    using Single=int(__cdecl*)(void**,int*);
    using Command=int(__cdecl*)(void*);
    using Board=int(__cdecl*)(void*,void*);
    Query api=nullptr;
    Session unload=nullptr;
    Mode finish=nullptr;
    Command read=nullptr,boost=nullptr,write=nullptr;
    Board board=nullptr;
    void *device=nullptr;
    bool loaded=false,pcf=false;
    unsigned data[16384]{};
    template<class T>T fn(unsigned id) {return reinterpret_cast<T>(api(id));}
    void header(unsigned mask,unsigned version){
        ZeroMemory(data,sizeof(data)); data[0]=mask; data[1]=version;
    }
    bool init(bool writable){
        dll=LoadLibraryExW(L"nvapi64.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
        if(!dll)return false;
        auto raw=GetProcAddress(dll,"nvapi_QueryInterface");
        static_assert(sizeof(raw)==sizeof(api));
        memcpy(&api,&raw,sizeof(api));
        if(!api)return false;
        auto initApi=fn<Session>(0x0150e828);
        unload=fn<Session>(0xd22bdd7e);
        if(!initApi || !unload || initApi()!=0)return false;
        loaded=true;
        auto list=fn<Single>(0xe5ac921f);
        void* devices[64]{};int n=0;
        if(!list || list(devices,&n)!=0 || n!=1 || !devices[0])return false;
        device=devices[0];
        auto begin=fn<Mode>(0xad298d3f);
        finish=fn<Mode>(0xd7c61344);
        auto topology=fn<Command>(0xb4c5d8ba);
        read=fn<Command>(0x93456591);
        boost=fn<Command>(0xc80068a1);
        board=fn<Board>(0x31b7a4cd);
        if(!begin || !finish || !topology || !read || !boost || !board || begin(1))return false;
        pcf=true;
        header(0,0x1189c);
        if(topology(data) || data[0]!=1 || data[1]!=0x1189c)return false;
        for(unsigned i=0;i<32;++i)
            if((reinterpret_cast<BYTE*>(data)[28+i*196]==1)!=(i==0))return false;
        if(writable)write=fn<Command>(0xb78734ab);
        return !writable || write;
    }
    bool readLimits(Guard::Limits& values,unsigned target,const Guard::Monitor& monitor,unsigned platform=platformBase){
        header(1,0x10c88);
        if(read(data) || data[0]!=1 || data[1]!=0x10c88 || !monitor.validPlatform(platform,data[11]) ||
           data[12]!=150000 || data[13]!=145000)return false;
        values.total=data[11];
        values.pcf=data[14];
        if(monitor.hardFault(target,values.pcf))return false;
        header(0,0);
        if(boost(data) || (data[0]&255)!=1)return false;
        header(0x106e0,4);
        if(board(device,data) || data[0]!=0x106e0 || !(data[1]&data[2]&4) || data[65]!=3)return false;
        unsigned mask=0;
        for(unsigned i=66;i<72;i+=2){
            if(data[i]==247){values.f7=data[i+1];mask|=1;}
            if(data[i]==252 && data[i+1]==~0u)mask|=2;
            if(data[i]==254 && data[i+1]==~0u)mask|=4;
        }
        return mask==7;
    }
    bool matches(unsigned mw){
        Guard::Limits values;
        return readLimits(values,mw,Guard::Monitor{true}) && values.pcf==mw && values.f7==mw;
    }
    void preparePlatform(unsigned tpp,unsigned gpuMw,bool release){
        // Only request and relinquish fields selected by this session.
        header(1,0x10c88);data[2]=1;
        data[11]=release?~0u:tpp;
        if(gpuMw!=base)data[14]=release?~0u:gpuMw;
    }
    int requestPlatform(unsigned tpp,unsigned gpuMw,bool release){
        preparePlatform(tpp,gpuMw,release);
        return write(data);
    }
    int request(unsigned mw){
        // Write ONLY ACMaxGPULimit. The release sentinel relinquishes ownership.
        header(1,0x10c88);data[2]=1;data[14]=mw;
        return write(data);
    }
    ~Device(){if(pcf)finish(1);if(loaded)unload();if(dll)FreeLibrary(dll);}
};
using Guard::filter;
struct Watch {
    Handle signal{CreateEventW(nullptr,TRUE,FALSE,nullptr)};
    EVT_HANDLE sub=nullptr;
    bool init(){
        if(!signal.h)return false;
        const auto future=Guard::liveFilter();
        if(future.empty())return false;
        sub=EvtSubscribe(nullptr,signal.h,L"System",future.c_str(),nullptr,nullptr,nullptr,EvtSubscribeToFutureEvents);
        if(!sub)return false;
        auto query=EvtQuery(nullptr,L"System",filter,EvtQueryChannelPath|EvtQueryReverseDirection);
        if(!query)return false;
        EVT_HANDLE row=nullptr;DWORD count=0;
        bool clear=!EvtNext(query,1,&row,1000,0,&count) && GetLastError()==ERROR_NO_MORE_ITEMS;
        if(row)EvtClose(row);
        EvtClose(query);
        return clear;
    }
    ~Watch(){if(sub)EvtClose(sub);}
};
static Reason check(Shared* c, HANDLE parent,const Watch& watch,const Reading& r){
    if(c->cancel)return Manual;
    if(WaitForSingleObject(parent,0)!=WAIT_TIMEOUT ||
        GetTickCount64()-static_cast<ULONGLONG>(InterlockedCompareExchange64(&c->beat,0,0))>6500)return ParentLost;
    if(WaitForSingleObject(watch.signal.h,0)!=WAIT_TIMEOUT)return Hardware;
    if(!r.ac)return Supply;
    if(!r.events || !r.temperature || r.temperature==UserPower::NA ||
        !r.draw || r.draw==UserPower::NA || r.utilization>100)return SampleFault;
    if(r.reasons&0x60)return Thermal;
    if(r.reasons&0x80)return Supply;
    if(r.reasons&0x08)return HardwareSlowdown;
    return None;
}
static bool platformSupply(){
    SYSTEM_BATTERY_STATE b{};
    return CallNtPowerInformation(SystemBatteryState,nullptr,0,&b,sizeof(b))==0 &&
        b.BatteryPresent && b.AcOnLine && !b.Discharging;
}
static bool platformBios(){
    wchar_t bios[32]{};DWORD n=sizeof(bios);
    return RegGetValueW(HKEY_LOCAL_MACHINE,L"HARDWARE\\DESCRIPTION\\System\\BIOS",L"BIOSVersion",
        RRF_RT_REG_SZ,nullptr,bios,&n)==ERROR_SUCCESS && !wcscmp(bios,L"F.06");
}
static State run(Shared* c){
    Handle parent{OpenProcess(SYNCHRONIZE,FALSE,c->owner)};
    if(!parent.h)return Rejected;
    Handle lock{CreateMutexW(nullptr,TRUE,L"Global\\NvpwrControl4PcfSession")};
    if(!lock.h || GetLastError()==ERROR_ALREADY_EXISTS){c->reason=Conflict;return Rejected;}
    auto r=UserPower::Probe();
    const unsigned mw=c->targetMw;
    const auto extra=c->limits;
    const unsigned platform=c->platform;
    auto eligible=[&](const Reading& sample){
        if(!platform)return readyMw(sample,mw);
        return platformReady(sample,platform,mw) && platformBios() && platformSupply();
    };
    if(!extra.valid() || extra.temperatureReached(r.temperature) || !eligible(r) || r.identity!=c->gpu){c->reason=Policy;return Rejected;}
    Watch watch;
    if(!watch.init()){c->reason=Hardware;return Rejected;}
    Device gpu;
    if(!gpu.init(true)){c->reason=Driver;return Rejected;}
    // CPU load is a startup condition only. The test may then run a workload.
    FILETIME idle0{},kernel0{},user0{};
    if(platform && !GetSystemTimes(&idle0,&kernel0,&user0)){c->reason=SampleFault;return Rejected;}
    for(int i=0;i<4;++i){
        Sleep(250);
        UserPower::Sample(r);
        c->reason=check(c,parent.h,watch,r);
        if(c->reason)return Rejected;
        if(extra.temperatureReached(r.temperature) || !eligible(r) || !gpu.matches(base)){c->reason=Policy;return Rejected;}
    }
    if(platform){
        FILETIME idle1{},kernel1{},user1{};
        if(!GetSystemTimes(&idle1,&kernel1,&user1)){c->reason=SampleFault;return Rejected;}
        auto ticks=[](FILETIME ft){return (ULONGLONG(ft.dwHighDateTime)<<32)|ft.dwLowDateTime;};
        const auto dt=ticks(kernel1)+ticks(user1)-ticks(kernel0)-ticks(user0);
        const auto idle=ticks(idle1)-ticks(idle0);
        if(!dt || idle>dt || (dt-idle)*4>=dt){c->reason=Policy;return Rejected;}
    }
    auto current=UserPower::Probe();
    if(extra.temperatureReached(current.temperature) || current.identity!=r.identity || current.maxMw!=r.maxMw || current.minMw!=r.minMw || !eligible(current) || !gpu.matches(base)){
        c->reason=Policy;return Rejected;
    }
    c->reason=check(c,parent.h,watch,current);
    if(c->reason)return Rejected;
    c->rc=platform?gpu.requestPlatform(platform,mw,false):gpu.request(mw);
    if(c->rc){
        c->reason=Driver;
        UserPower::Sample(r);
        if(gpu.matches(base) && r.enforced==base)return Rejected;
        return Unverified; // A rejected setter does not establish ownership.
    }else{
        const auto began=GetTickCount64();
        ULONGLONG prev=began;
        Guard::Monitor monitor{};
        bool announced=false;
        for(;;){
            HANDLE wait[]={parent.h,watch.signal.h};
            const DWORD wake=WaitForMultipleObjects(2,wait,FALSE,400);
            c->reason=check(c,parent.h,watch,r);
            if(c->reason)break;
            if(wake!=WAIT_TIMEOUT){c->reason=Hardware;break;}
            if(!UserPower::sameLimits(r)){c->reason=Policy;break;}
            UserPower::Sample(r);
            c->reason=check(c,parent.h,watch,r);
            if(c->reason)break;
            if(platform && !platformSupply()){c->reason=Supply;break;}
            if(extra.minutes && GetTickCount64()-began>=60000ull*extra.minutes){c->reason=Deadline;break;}
            if(extra.temperatureReached(r.temperature)){c->reason=UserTemp;break;}
            if(r.draw>(std::max)(base,mw)+5000){c->reason=OverPower;break;}
            Guard::Limits values{r.enforced};
            if(monitor.hardFault(mw,r.enforced) || !gpu.readLimits(values,mw,monitor,platform?platform:platformBase)){c->reason=Policy;break;}
            // A TPP-only request never owns the GPU field. Verify stock exactly on startup.
            if(platform && mw==base && !monitor.active &&
               (values.enforced!=base || values.pcf!=base || values.f7!=base)){c->reason=Policy;break;}
            const auto decision=monitor.step(mw,values);
            if(decision==Guard::Decision::Release){c->reason=Policy;break;}
            auto now=GetTickCount64();
            if(now-prev>1500){c->reason=Stale;break;}
            prev=now;
            // Invalidate the timestamp while publishing the TPP and GPU sample together.
            InterlockedExchange64(&c->sampled,0);
            InterlockedExchange(&c->total,values.total);
            InterlockedExchange64(&c->pair,(LONG64(values.pcf)<<32)|values.f7);
            InterlockedExchange64(&c->sampled,static_cast<LONG64>(now));
            if(!announced && decision==Guard::Decision::Active){
                announced=true;
                InterlockedExchange(&c->state,Active);
            }
        }
    }
    InterlockedExchange(&c->state,Returning);
    int result=platform?gpu.requestPlatform(platform,mw,true):gpu.request(~0u);
    if(result)c->rc=result;
    int consecutive=0;
    for(int i=0;i<12;++i){
        Sleep(300);
        UserPower::Sample(r);
        consecutive=(r.enforced==base && gpu.matches(base))?consecutive+1:0;
        if(consecutive>=3 && !result)return Restored;
    }
    return Unverified;
}
HANDLE process=nullptr;
Shared* shared=nullptr;
View last;
}
bool inspect(const Reading& r){
    if(!supported(r) || r.enforced!=base)return false;
    Device gpu;
    return gpu.init(false) && gpu.matches(base);
}
int child(const wchar_t* command){
    unsigned long long handle=0;
    if(swscanf_s(command,L"--pcf-session %llu",&handle)!=1 || !handle)return 2;
    Handle map{reinterpret_cast<HANDLE>(handle)};
    auto c=static_cast<Shared*>(MapViewOfFile(map.h,FILE_MAP_WRITE,0,0,sizeof(Shared)));
    if(!c)return 3;
    if(c->state!=Checking || !c->owner || c->gpu[191]){UnmapViewOfFile(c);return 4;}
    State result=run(c);
    InterlockedExchange(&c->state,result);
    UnmapViewOfFile(c);
    UserPower::Shutdown();
    return 0;
}
bool startMw(const Reading& r,unsigned mw,unsigned platform){
    if(shared || r.identity.size()>=192)return false;
    if(platform?!platformReady(r,platform,mw):!readyMw(r,mw))return false;
    SECURITY_ATTRIBUTES sa{sizeof(sa),nullptr,TRUE};
    Handle map{CreateFileMappingW(INVALID_HANDLE_VALUE,&sa,PAGE_READWRITE,0,sizeof(Shared),nullptr)};
    if(!map.h)return false;
    auto c=static_cast<Shared*>(MapViewOfFile(map.h,FILE_MAP_WRITE,0,0,sizeof(Shared)));
    if(!c)return false;
    c->state=Checking;c->owner=GetCurrentProcessId();c->targetMw=mw;c->limits=options;c->platform=platform;
    wcscpy_s(c->gpu,r.identity.c_str());
    InterlockedExchange64(&c->beat,static_cast<LONG64>(GetTickCount64()));
    wchar_t exe[32768]{};
    DWORD len=GetModuleFileNameW(nullptr,exe,32768);
    STARTUPINFOEXW si{};si.StartupInfo.cb=sizeof(si);
    SIZE_T size=0;
    InitializeProcThreadAttributeList(nullptr,1,0,&size);
    si.lpAttributeList=static_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(HeapAlloc(GetProcessHeap(),0,size));
    bool ok=false;PROCESS_INFORMATION pi{};
    if(len && len<32768 && si.lpAttributeList && InitializeProcThreadAttributeList(si.lpAttributeList,1,0,&size)){
        std::wstring command=L"\""+std::wstring(exe)+L"\" --pcf-session "+std::to_wstring(reinterpret_cast<UINT_PTR>(map.h));
        if(UpdateProcThreadAttribute(si.lpAttributeList,0,PROC_THREAD_ATTRIBUTE_HANDLE_LIST,&map.h,sizeof(HANDLE),nullptr,nullptr))
            ok=CreateProcessW(exe,command.data(),nullptr,nullptr,TRUE,EXTENDED_STARTUPINFO_PRESENT,nullptr,nullptr,&si.StartupInfo,&pi)!=FALSE;
        DeleteProcThreadAttributeList(si.lpAttributeList);
    }
    if(si.lpAttributeList)HeapFree(GetProcessHeap(),0,si.lpAttributeList);
    if(!ok){UnmapViewOfFile(c);return false;}
    CloseHandle(pi.hThread);
    shared=c;process=pi.hProcess;last={Checking,None,mw/1000,0,mw};last.platformTarget=platform;
    return true;
}
View poll(){
    if(!shared)return last;
    InterlockedExchange64(&shared->beat,static_cast<LONG64>(GetTickCount64()));
    bool done=WaitForSingleObject(process,0)==WAIT_OBJECT_0;
    State state=static_cast<State>(InterlockedCompareExchange(&shared->state,0,0));
    last={state,static_cast<Reason>(shared->reason),shared->targetMw/1000,shared->rc,shared->targetMw};
    last.platformTarget=shared->platform;
    const auto pair=static_cast<ULONGLONG>(InterlockedCompareExchange64(&shared->pair,0,0));
    if(state==Active && pair){
        last.pcf=unsigned(pair>>32); last.f7=unsigned(pair&0xffffffffu);
        last.total=unsigned(shared->total);
    }
    if(done){
        if(state<Restored){last.state=Unverified;last.reason=WorkerLost;}
        UnmapViewOfFile(shared);shared=nullptr;
        CloseHandle(process);process=nullptr;
    }else if(state>=Restored)last.state=Returning;
    return last;
}
static bool readPublished(Shared* session,unsigned target,View& view){
    const unsigned platform=session->platform;
    const auto stamp=InterlockedCompareExchange64(&session->sampled,0,0);
    const auto pair=static_cast<ULONGLONG>(InterlockedCompareExchange64(&session->pair,0,0));
    const unsigned total=unsigned(InterlockedCompareExchange(&session->total,0,0));
    if(!stamp || stamp!=InterlockedCompareExchange64(&session->sampled,0,0) ||
       total!=(platform?platform:platformBase) || GetTickCount64()-static_cast<ULONGLONG>(stamp)>1500 ||
       session->cancel || session->reason!=None || session->state!=Active)return false;
    view={Active,None,target/1000,0,target,unsigned(pair>>32),unsigned(pair),total,platform};
    return true;
}
bool activeSnapshot(const Reading& r,unsigned target,View& view){
    if(!shared || !process || WaitForSingleObject(process,0)!=WAIT_TIMEOUT ||
        shared->targetMw!=target || r.identity!=shared->gpu ||
        shared->limits.temperatureReached(r.temperature))return false;
    if(shared->platform && (!validPlatformTarget(shared->platform) || !r.platformBios() || !platformSupply()))return false;
    return readPublished(shared,target,view);
}
void stop(){if(shared)InterlockedExchange(&shared->cancel,1);}
void close(){stop();if(process){WaitForSingleObject(process,5500);poll();}}
}
