#include "pcf_session.cpp"
#include <fstream>
int wmain(int argc,wchar_t** argv){
    if(argc==3 && !wcscmp(argv[1],L"--pcf-session"))
        return Pcf::child((std::wstring(argv[1])+L" "+argv[2]).c_str());
    if(argc!=2 || wcscmp(argv[1],L"--timespy-250"))return 2;
    std::ofstream out("trial.csv");
    if(!out)return 3;
    auto r=UserPower::Probe();
    Pcf::Watch watch;
    if(!Pcf::supported(r) || !r.ac || r.temperature>65 || r.utilization>15 || r.draw>=65000 ||
        !Pcf::inspect(r) || ShortLoad::running() || !watch.init())return 4;
    out<<"ms,state,reason,rc,enforcedMw,drawMw,tempC,util,flags"<<std::endl;
    auto start=GetTickCount64();
    auto log=[&](Pcf::View v){
        out<<GetTickCount64()-start<<","<<v.state<<","<<v.reason<<","<<v.rc<<","<<r.enforced<<","
           <<r.draw<<","<<r.temperature<<","<<r.utilization<<","<<r.reasons<<std::endl;
    };
    int stable=0;
    while(GetTickCount64()-start<300000){
        Sleep(250);UserPower::Sample(r);
        log({});
        if(!out || !ShortLoad::healthy(r) || r.temperature==0 || r.temperature>=80 || r.enforced!=175000 ||
            !r.draw || r.draw>180000 || !r.events || (r.reasons&0xe8ULL) || !UserPower::sameLimits(r) ||
            WaitForSingleObject(watch.signal.h,0)!=WAIT_TIMEOUT ||
            GetFileAttributesW(L"stop.flag")!=INVALID_FILE_ATTRIBUTES)return 5;
        bool eligible=ShortLoad::baseline(r);
        if(ShortLoad::renderer && !ShortLoad::running())return 6;
        stable=eligible?stable+1:0;
        if(stable>=12)break;
    }
    if(stable<12 || !Pcf::inspect(r) || !Pcf::start(r,250))return 7;
    int active=0;
    bool stopSent=false,failed=false,restored=false;
    auto requested=GetTickCount64();
    for(int i=0;i<90;++i){
        Sleep(200);UserPower::Sample(r);
        auto v=Pcf::poll();log(v);
        if(!out || !ShortLoad::healthy(r) || v.rc ||
           !UserPower::sameLimits(r) || WaitForSingleObject(watch.signal.h,0)!=WAIT_TIMEOUT ||
           GetFileAttributesW(L"stop.flag")!=INVALID_FILE_ATTRIBUTES)failed=true;
        if(!stopSent && (!ShortLoad::within(r) || GetTickCount64()-requested>11500))failed=true;
        if(v.state==Pcf::Active && !stopSent){
            if(r.enforced!=250000 || v.reason!=Pcf::None)failed=true;
            else ++active;
        }
        if(!stopSent && (failed || active>=30)){Pcf::stop();stopSent=true;}
        if(v.state>=Pcf::Restored){
            restored=v.state==Pcf::Restored && v.reason==Pcf::Manual && !v.rc &&
                     r.enforced==175000 && Pcf::inspect(r);
            break;
        }
    }
    Pcf::close();UserPower::Shutdown();
    return (!failed && restored && active>=30 && stopSent)?0:8;
}
