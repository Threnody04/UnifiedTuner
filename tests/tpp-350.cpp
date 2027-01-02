// Isolated 8E9A F.06 acceptance test. Never linked into the tuning application.
// No command accepts a variable power target. Only the explicit idle trial can send a request.
#include "pcf_session.cpp"
#include <fstream>
#include <iostream>
namespace {
constexpr unsigned original=315000, trial=350000, stock=175000;
using Pcf::Device;
using Pcf::Handle;
using UserPower::Reading;
struct Sample {
    unsigned tpp{},def{},minimum{},max{},f7{};
    bool boost{};
    bool read(Device& d){
        d.header(1,0x10c88);
        const auto v=d.data;
        if(d.read(v) || v[0]!=1 || v[1]!=0x10c88)return false;
        tpp=v[11];def=v[12];minimum=v[13];max=v[14];
        d.header(0,0);
        if(d.boost(v) || (v[0]&255)>1)return false;
        boost=(v[0]&255)==1;
        d.header(0x106e0,4);
        if(d.board(d.device,v) || v[0]!=0x106e0 || !(v[1]&v[2]&4) || v[65]!=3)return false;
        int mask=0;
        for(unsigned i=66;i<72;i+=2){
            if(v[i]==247){mask|=1;f7=v[i+1];}
            if(v[i]==252 && v[i+1]==~0u)mask|=2;
            if(v[i]==254 && v[i+1]==~0u)mask|=4;
        }
        return mask==7;
    }
    bool policy(unsigned expected,const Reading& r)const{
        return tpp==expected && def==150000 && minimum==145000 && max==stock && f7==stock && boost &&
            r.enforced==stock && r.minMw==5000 && r.maxMw==stock && r.defaultMw==95000;
    }
};
struct Cpu {
    ULONGLONG lastIdle{},lastTotal{};
    static ULONGLONG ticks(FILETIME t){return (ULONGLONG(t.dwHighDateTime)<<32)|t.dwLowDateTime;}
    unsigned load(){
        FILETIME i{},k{},u{};
        if(!GetSystemTimes(&i,&k,&u))return 101;
        auto total=ticks(k)+ticks(u),idle=ticks(i);
        auto dt=total-lastTotal,di=idle-lastIdle;
        lastTotal=total;lastIdle=idle;
        return dt && di<=dt?unsigned((dt-di)*100/dt):101;
    }
};
bool idle(const Reading& r,unsigned cpu){
    return r.ac && r.events && !(r.reasons&0xe8ull) && r.temperature>0 && r.temperature<=65 &&
        r.draw>0 && r.draw<65000 && r.utilization<=15 && cpu<25;
}
bool machine(const Reading& r){
    wchar_t bios[32]{};DWORD n=sizeof(bios);
    return Pcf::supported(r) &&
        RegGetValueW(HKEY_LOCAL_MACHINE,L"HARDWARE\\DESCRIPTION\\System\\BIOS",L"BIOSVersion",
            RRF_RT_REG_SZ,nullptr,bios,&n)==ERROR_SUCCESS && !wcscmp(bios,L"F.06");
}
// Version 1, controller zero. Zero companions leave the GPU budgets untouched.
void prepare(Device& d,bool release){
    d.header(1,0x10c88);
    d.data[2]=1;
    d.data[11]=release?~0u:trial;
}
bool fixture(){
    // Exercise the actual worker snapshot reader without starting a session.
    Pcf::Shared published{};
    published.state=Pcf::Active;
    published.pair=(LONG64(stock)<<32)|stock;
    published.platform=Pcf::platformMax;
    published.total=published.platform;
    published.sampled=GetTickCount64();
    Pcf::View view{};
    if(!Pcf::readPublished(&published,stock,view) || view.total!=375000 ||
       view.platformTarget!=375000 || view.pcf!=stock || view.f7!=stock)return false;
    published.total=trial;
    if(Pcf::readPublished(&published,stock,view))return false;
    published.total=published.platform;
    published.sampled=GetTickCount64()-1501;
    if(Pcf::readPublished(&published,stock,view))return false;
    published.sampled=0;
    if(Pcf::readPublished(&published,stock,view))return false;
    Device d;
    // Packet checks only. Keep the separate live trial pinned to 350 W.
    for(unsigned budget:{trial,Pcf::platformMax})
    for(unsigned cap:{145000u,stock,199900u,225000u,250000u})for(bool release:{false,true}){
        d.preparePlatform(budget,cap,release);
        for(unsigned i=0;i<16384;++i){
            const unsigned want=i==0 || i==2?1:i==1?0x10c88:i==11?(release?~0u:budget):
                i==14 && cap!=stock?(release?~0u:cap):0;
            if(d.data[i]!=want)return false;
        }
    }
    for(bool release:{false,true}){
        d.data[14]=250000;prepare(d,release);
        for(unsigned i=0;i<16384;++i){
            const unsigned wanted=i==0 || i==2?1:i==1?0x10c88:i==11?(release?~0u:trial):0;
            if(d.data[i]!=wanted)return false;
        }
    }
    Reading r;r.ac=r.events=true;r.minMw=5000;r.maxMw=stock;r.defaultMw=95000;r.enforced=stock;
    r.draw=30000;r.temperature=50;r.utilization=4;
    Sample s{original,150000,145000,stock,stock,true};
    if(!idle(r,5) || idle(r,25) || !s.policy(original,r) || s.policy(trial,r))return false;
    r.maxMw=250000;if(s.policy(original,r))return false;
    r.maxMw=stock;
    s.tpp=trial;if(!s.policy(trial,r))return false;
    s.f7++;if(s.policy(trial,r))return false;
    r.utilization=16;return !idle(r,5);
}

#ifdef ENABLE_TPP_TRIAL
// The separate monitor is started before the request. It never raises a limit.
// A dead or unresponsive trial process cannot be relied upon to run a destructor.
#ifdef TPP_LOAD_COMPARISON
constexpr unsigned monitorTimeout=14000;
#else
constexpr unsigned monitorTimeout=3500;
#endif
struct Signal {
    DWORD parent;
    volatile LONG ready,armed,done,rejected;
    wchar_t identity[192];
};
int watch(Signal* c,bool rehearsal){
    if(!c || !c->parent || c->identity[191] || c->armed || c->done || c->ready)return 20;
    Handle parent{OpenProcess(SYNCHRONIZE,FALSE,c->parent)};
    auto r=UserPower::Probe();
    Device d;Sample s;
    if(!parent.h || !machine(r) || r.identity!=c->identity || !d.init(!rehearsal) || !s.read(d))return 21;
    if(!rehearsal && (!s.policy(original,r) || !d.matches(stock)))return 21;
    InterlockedExchange(&c->ready,1);
    auto start=GetTickCount64();
    while(!c->armed && !c->done){
        if(WaitForSingleObject(parent.h,20)!=WAIT_TIMEOUT || GetTickCount64()-start>10000)return 22;
    }
    if(c->done)return 0;
    start=GetTickCount64();
    while(!c->done && WaitForSingleObject(parent.h,25)==WAIT_TIMEOUT &&
          GetTickCount64()-start<(rehearsal?3500u:monitorTimeout)){}
    if(c->done || c->rejected)return 0;
    if(rehearsal)return 27; // timer reached. No setter is bound in the rehearsal.
    UserPower::Sample(r);
    if(!s.read(d) || s.tpp!=trial || !UserPower::sameLimits(r))return 23;
    prepare(d,true);
    if(d.write(d.data))return 24;
    int good=0;
    for(int i=0;i<10 && good<3;++i){
        Sleep(250);UserPower::Sample(r);
        good=s.read(d) && s.policy(original,r)?good+1:0;
    }
    return good>=3?25:26; // 25 = emergency release verified, not a passing trial.
}
struct Backup {
    Handle map,process;
    Signal* c=nullptr;
    bool start(const Reading& r,bool rehearsal=false){
        SECURITY_ATTRIBUTES sa{sizeof(sa),nullptr,TRUE};
        map.h=CreateFileMappingW(INVALID_HANDLE_VALUE,&sa,PAGE_READWRITE,0,sizeof(Signal),nullptr);
        if(!map.h || r.identity.size()>=192)return false;
        c=static_cast<Signal*>(MapViewOfFile(map.h,FILE_MAP_WRITE,0,0,sizeof(Signal)));
        if(!c)return false;
        c->parent=GetCurrentProcessId();
        wcscpy_s(c->identity,r.identity.c_str());
        wchar_t exe[32768]{};
        DWORD n=GetModuleFileNameW(nullptr,exe,32768);
        if(!n || n>=32768)return false;
        auto cmd=L"\""+std::wstring(exe)+(rehearsal?L"\" --test-monitor ":L"\" --monitor ")+std::to_wstring(reinterpret_cast<UINT_PTR>(map.h));
        PROCESS_INFORMATION pi{};STARTUPINFOW si{};si.cb=sizeof(si);
        if(!CreateProcessW(exe,cmd.data(),nullptr,nullptr,TRUE,CREATE_NO_WINDOW,nullptr,nullptr,&si,&pi))return false;
        CloseHandle(pi.hThread);process.h=pi.hProcess;
        for(int i=0;i<160;++i){
            if(WaitForSingleObject(process.h,50)!=WAIT_TIMEOUT)return false;
            if(c->ready)return true;
        }
        return false;
    }
    bool alive()const{return process.h && WaitForSingleObject(process.h,0)==WAIT_TIMEOUT;}
    DWORD join(bool done){
        if(done)InterlockedExchange(&c->done,1);
        DWORD code=999;
        if(WaitForSingleObject(process.h,8000)==WAIT_OBJECT_0)GetExitCodeProcess(process.h,&code);
        return code;
    }
    ~Backup(){
        if(c && !c->armed)InterlockedExchange(&c->done,1);
        if(c)UnmapViewOfFile(c);
    }
};
#endif
int run(bool apply){
    auto r=UserPower::Probe();
    if(!machine(r))return 3;
    Handle ui{CreateMutexW(nullptr,TRUE,L"Local\\NvpwrControl4MainWindow")};
    const bool guiFree=ui.h && GetLastError()!=ERROR_ALREADY_EXISTS;
    Handle lock{CreateMutexW(nullptr,TRUE,L"Global\\NvpwrControl4PcfSession")};
    const bool free=lock.h && GetLastError()!=ERROR_ALREADY_EXISTS && guiFree;
    if(apply && !free)return 4;
    Device d;
    if(!d.init(apply))return 5;
    Pcf::Watch events;
    const bool clear=events.init();
    Cpu cpu;cpu.load();
    std::ofstream out(apply?"trial.csv":"check.csv");
    if(!out)return 6;
    out<<"phase,ms,tppMw,defaultMw,minMw,pcfMaxMw,f7Mw,enforcedMw,maxMw,boost,ac,gpuPct,cpuPct,tempC,drawMw,reasons,free,eventsClear,policy,idle"<<std::endl;
    auto t=GetTickCount64();
    auto sample=[&](const char* phase,unsigned expected,bool requireIdle){
        UserPower::Sample(r);
        Sample s;const bool read=s.read(d);
        const unsigned load=cpu.load();
        const bool health=clear && WaitForSingleObject(events.signal.h,0)==WAIT_TIMEOUT;
        const bool ok=read && s.policy(expected,r) && UserPower::sameLimits(r);
        const bool light=idle(r,load);
        out<<phase<<','<<GetTickCount64()-t<<','<<s.tpp<<','<<s.def<<','<<s.minimum<<','<<s.max<<','<<s.f7
           <<','<<r.enforced<<','<<r.maxMw<<','<<s.boost<<','<<r.ac<<','<<r.utilization<<','<<load<<','
           <<r.temperature<<','<<r.draw<<','<<r.reasons<<','<<free<<','<<health<<','<<ok<<','<<light<<std::endl;
        return out && ok && (!requireIdle || (free && health && light));
    };
    bool ready=true;
    for(int i=0;i<5;++i){Sleep(300);if(!sample("before",original,true))ready=false;}
    if(!ready)return 7;
    if(!apply)return 0;
#ifdef ENABLE_TPP_TRIAL
    Backup backup;
    if(!backup.start(r))return 8;
    Sleep(250);
    if(!sample("final",original,true) || !backup.alive() || !d.matches(stock))return 9;
    Handle mark{CreateFileW(L"attempt.lock",GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr)};
    if(mark.h==INVALID_HANDLE_VALUE)return 10;
    t=GetTickCount64();
    InterlockedExchange(&backup.c->armed,1);
    prepare(d,false);
    const int rc=d.write(d.data);
    if(rc)InterlockedExchange(&backup.c->rejected,1);
    int matches=0,release=-1;
    if(!rc){
        for(int i=0;i<6;++i){
            Sleep(220);
            if(!backup.alive() || GetTickCount64()-t>2000 || !sample("during",trial,true))break;
            ++matches;
        }
        prepare(d,true);
        release=d.write(d.data);
    }
    int good=0;
    for(int i=0;i<8 && good<3;++i){
        Sleep(200);good=sample("after",original,false)?good+1:0;
    }
    const auto monitor=backup.join(good>=3 && (rc || !release));
    std::ofstream result("result.txt");
    result<<"request="<<rc<<" matched="<<matches<<" release="<<release<<" baseline="<<good<<" monitor="<<monitor<<std::endl;
    return !rc && matches==6 && !release && good==3 && !monitor?0:11;
#else
    return 12;
#endif
}
}
int wmain(int argc,wchar_t** argv){
    if(!fixture())return 1;
    if(argc==2 && !wcscmp(argv[1],L"--self-test"))return 0;
    int code=2;
    if(argc==2 && !wcscmp(argv[1],L"--check"))code=run(false);
#ifdef ENABLE_TPP_TRIAL
    else if(argc==2 && !wcscmp(argv[1],L"--idle-350"))code=run(true);
    else if(argc==2 && !wcscmp(argv[1],L"--rehearse")){
        Backup backup;
        auto r=UserPower::Probe();
        if(!machine(r) || !backup.start(r,true))return 28;
        InterlockedExchange(&backup.c->armed,1);
        code=backup.join(false)==27?0:29;
    }
    else if(argc==3 && (!wcscmp(argv[1],L"--monitor") || !wcscmp(argv[1],L"--test-monitor"))){
        Handle map{reinterpret_cast<HANDLE>(_wcstoui64(argv[2],nullptr,10))};
        auto c=static_cast<Signal*>(MapViewOfFile(map.h,FILE_MAP_WRITE,0,0,sizeof(Signal)));
        code=watch(c,!wcscmp(argv[1],L"--test-monitor"));
        if(c)UnmapViewOfFile(c);
    }
#endif
    UserPower::Shutdown();
    return code;
}
