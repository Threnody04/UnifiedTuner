#pragma once
#include <tlhelp32.h>
#include <fstream>
// Only built into the current boot's short Time Spy probe. Each process pins
// its own open renderer handle. A new process cannot extend the write window.
namespace ShortLoad {
static HANDLE renderer=nullptr;
static ULONGLONG applied=0;
// Buffered observations on the worker. Do not write files until after release.
struct Observation {
    ULONGLONG ms=0, elapsed=0;
    unsigned enforced=0,draw=0,temp=0,tpp=0,pcf=0,f7=0,mask=0;
    int pcfrc=-1,boostrc=-1,boardrc=-1;
    bool layout=false,boost=false,boardLayout=false;
};
static Observation samples[32]{};
static unsigned count=0;
template<class GPU>
static bool verify(GPU& gpu,const UserPower::Reading& r,unsigned mw,unsigned& pcf,unsigned& f7){
    if(count>=32)return false;
    auto& s=samples[count++];
    auto now=GetTickCount64();
    s.ms=now-applied;s.enforced=r.enforced;s.draw=r.draw;s.temp=r.temperature;
    auto& d=gpu.data;
    gpu.header(1,0x10c88);
    s.pcfrc=gpu.read(d);
    s.layout=s.pcfrc==0 && d[0]==1 && d[1]==0x10c88 && d[12]==150000 && d[13]==145000;
    if(s.layout){s.tpp=d[11];s.pcf=d[14];}
    if(!s.layout || s.tpp!=315000 || s.pcf!=mw){s.elapsed=GetTickCount64()-now;return false;}
    gpu.header(0,0);
    s.boostrc=gpu.boost(d);s.boost=!s.boostrc && (d[0]&255)==1;
    if(!s.boost){s.elapsed=GetTickCount64()-now;return false;}
    gpu.header(0x106e0,4);
    s.boardrc=gpu.board(gpu.device,d);
    s.boardLayout=s.boardrc==0 && d[0]==0x106e0 && (d[1]&d[2]&4) && d[65]==3;
    if(s.boardLayout)for(unsigned i=66;i<72;i+=2){
        if(d[i]==247){s.f7=d[i+1];s.mask|=1;}
        if(d[i]==252 && d[i+1]==~0u)s.mask|=2;
        if(d[i]==254 && d[i+1]==~0u)s.mask|=4;
    }
    pcf=s.pcf; f7=s.f7;
    s.elapsed=GetTickCount64()-now;
    return s.layout && s.tpp==315000 && s.pcf==mw && s.boost && s.boardLayout &&
           s.mask==7 && s.f7==mw && s.enforced==mw;
}
static void saveTrace(int finalState,int reason,int rc){
    std::ofstream f("worker.csv");
    f<<"ms,enforcedMw,drawMw,tempC,pcfRc,pcfLayout,tppMw,pcfMw,boostRc,boost,boardRc,boardLayout,sourceMask,f7Mw,readMs,finalState,reason,rc\n";
    for(unsigned i=0;i<count;++i){
        auto& s=samples[i];
        f<<s.ms<<","<<s.enforced<<","<<s.draw<<","<<s.temp<<","<<s.pcfrc<<","<<s.layout<<","<<s.tpp
         <<","<<s.pcf<<","<<s.boostrc<<","<<s.boost<<","<<s.boardrc<<","<<s.boardLayout<<","<<s.mask
         <<","<<s.f7<<","<<s.elapsed<<","<<finalState<<","<<reason<<","<<rc<<"\n";
    }
}

static bool running(){
    if(renderer)return WaitForSingleObject(renderer,0)==WAIT_TIMEOUT;
    auto snap=CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0);
    if(snap==INVALID_HANDLE_VALUE)return false;
    PROCESSENTRY32W p{};p.dwSize=sizeof(p);DWORD pid=0;
    if(Process32FirstW(snap,&p))do{
        if(_wcsicmp(p.szExeFile,L"3DMarkTimeSpy.exe"))continue;
        if(pid){pid=0;break;}
        pid=p.th32ProcessID;
    }while(Process32NextW(snap,&p));
    CloseHandle(snap);
    if(!pid)return false;
    HANDLE h=OpenProcess(SYNCHRONIZE|PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid);
    if(!h)return false;
    wchar_t name[1024]{};DWORD n=1024;
    if(!QueryFullProcessImageNameW(h,0,name,&n) ||
        _wcsicmp(name,LR"(C:\Program Files (x86)\Steam\steamapps\common\3DMark\dlc\time-spy-test\bin\x64\3DMarkTimeSpy.exe)") ||
        WaitForSingleObject(h,0)!=WAIT_TIMEOUT){CloseHandle(h);return false;}
    renderer=h;
    return true;
}
static bool notCancelled(){
    DWORD flags=GetFileAttributesW(L"stop.flag");
    return flags==INVALID_FILE_ATTRIBUTES && GetLastError()==ERROR_FILE_NOT_FOUND;
}
static bool healthy(const UserPower::Reading& r){
    return notCancelled() && r.temperature>0 && r.temperature<80 && r.draw>0 && r.draw<=255000 &&
        r.utilization<=100 && r.events && !(r.reasons&0xe8ULL) && r.ac;
}
static bool baseline(const UserPower::Reading& r){
    return healthy(r) && running() && r.maxMw==250000 && r.minMw==5000 && r.temperature>0 &&
        r.temperature<=72 && r.utilization>=90 && r.utilization<=100 && r.draw>=145000 &&
        r.draw<=178000 && r.ac && r.events && !(r.reasons&0xe8ULL) && r.enforced==175000;
}
static bool within(const UserPower::Reading& r){
    return healthy(r) && running() && (!applied || GetTickCount64()-applied<10500) && r.temperature>0 &&
        r.temperature<80 && r.draw>0 && r.draw<=255000 && r.utilization>=85 && r.utilization<=100;
}
}
