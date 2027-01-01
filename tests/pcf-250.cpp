// Dedicated non-shipping trial. The normal GUI build never includes this file.
#include "pcf_session.cpp"
#include <fstream>
#include <iostream>
namespace {
bool idle(const UserPower::Reading& r){
    return r.ac && r.events && !(r.reasons & 0xe8ULL) && r.temperature>0 && r.temperature<=65 &&
        r.utilization<=15 && r.draw>0 && r.draw<65000;
}
}
int wmain(int argc,wchar_t** argv){
    if(argc==3 && !wcscmp(argv[1],L"--pcf-session"))
        return Pcf::child((std::wstring(argv[1])+L" "+argv[2]).c_str());
    if(argc!=2 || wcscmp(argv[1],L"--idle-250"))return 2;
    std::ofstream out("trial.csv");
    if(!out)return 3;
    out<<"ms,state,reason,rc,enforcedMw,drawMw,tempC,util,flags"<<std::endl;
    auto r=UserPower::Probe();
    if(!Pcf::ready(r,250) || !idle(r) || !Pcf::inspect(r))return 4;
    Pcf::Watch watch;
    if(!watch.init())return 5;
    ULONGLONG start=GetTickCount64();
    if(!Pcf::start(r,250))return 6;
    int active=0;
    bool stopSent=false,failed=false,restored=false;
    for(int i=0;i<100;++i){
        Sleep(200);
        UserPower::Sample(r);
        auto v=Pcf::poll();
        auto ms=GetTickCount64()-start;
        out<<ms<<","<<v.state<<","<<v.reason<<","<<v.rc<<","<<r.enforced<<","<<r.draw
           <<","<<r.temperature<<","<<r.utilization<<","<<r.reasons<<std::endl;
        if(!out || !idle(r) || v.rc || WaitForSingleObject(watch.signal.h,0)!=WAIT_TIMEOUT ||
            !UserPower::sameLimits(r) || ms>14000)failed=true;
        if(v.state==Pcf::Active && !stopSent){
            if(r.enforced!=250000 || v.reason!=Pcf::None)failed=true;
            else ++active;
        }
        if((failed || active>=10) && !stopSent){Pcf::stop();stopSent=true;}
        if(v.state>=Pcf::Restored){
            restored=v.state==Pcf::Restored && v.reason==Pcf::Manual && !v.rc &&
                     r.enforced==175000 && Pcf::inspect(r);
            break;
        }
    }
    Pcf::close();
    UserPower::Shutdown();
    return (!failed && restored && active>=10 && stopSent)?0:7;
}
