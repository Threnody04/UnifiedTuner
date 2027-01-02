// Read-only. Link no GPU API, no control session and no setter.
#define NOMINMAX
#include <Windows.h>
#include <winevt.h>
#include <iostream>
#include "pcf_guard.h"
#pragma comment(lib,"wevtapi.lib")
using namespace Pcf::Guard;
#define CHECK(x) do{if(!(x)){std::cerr<<"FAILED line "<<__LINE__<<" "<<#x<<" error="<<GetLastError()<<"\n";return 1;}}while(0)
int main(){
    using D=Decision;
    constexpr Limits exact{250000,250000,250000}, edge{248000,248000,248000};
    for(int i=0;i<3;++i){
        auto sample=[&](unsigned value){
            Limits s=exact;
            if(i==0)s.enforced=value;
            if(i==1)s.pcf=value;
            if(i==2)s.f7=value;
            return s;
        };
        Monitor m;
        CHECK(m.step(250000,edge)==D::Checking);
        CHECK(m.step(250000,exact)==D::Checking);
        CHECK(m.step(250000,edge)==D::Active);
        for(auto value:{247999u,231548u,230000u}){
            CHECK(m.step(250000,sample(value))==D::Active);
            CHECK(m.step(250000,sample(value))==D::Active);
            CHECK(m.step(250000,edge)==D::Active);
        }
        CHECK(m.step(250000,sample(231548))==D::Active);
        CHECK(m.step(250000,sample(230674))==D::Active);
        for(unsigned n=0;n<600;++n){
            for(unsigned w:{230674u,175000u,145000u,250000u})
                CHECK(m.step(250000,sample(w))==D::Active);
        }
        for(unsigned w:{0u,~0u,144999u,250001u}){
            Monitor invalid=m;
            CHECK(invalid.step(250000,sample(w))==D::Release);
        }
        Monitor strict{true};
        for(int n=0;n<3;n++)strict.step(250000,exact);
        CHECK(strict.active && strict.step(250000,sample(249999))==D::Release);
        CHECK(!strict.validPlatform(375000,349000));
        for(auto value:{0u,~0u,175000u,229999u,250001u,300000u})
            CHECK(Monitor{}.step(250000,sample(value))==D::Release);
        CHECK(Monitor{true}.step(250000,sample(249999))==D::Release);
    }
    Monitor platform;
    CHECK(!platform.validPlatform(375000,374999));
    CHECK(platform.validPlatform(375000,375000));
    for(int n=0;n<3;n++)platform.step(175000,{175000,175000,175000});
    CHECK(platform.active);
    for(unsigned t=315000;t<=375000;t+=1000){
        CHECK(platform.validPlatform(375000,t));
        CHECK(!platform.validPlatform(t,t+1));
        CHECK(!platform.validPlatform(t,314999));
        CHECK(!platform.validPlatform(t,~0u));
    }
    CHECK(platform.step(175000,{145000,175000,160000})==D::Active);
    Monitor mixed,unstable;
    CHECK(mixed.step(250000,{240000,250000,250000})==D::Checking);
    CHECK(mixed.step(250000,{250000,240000,250000})==D::Checking);
    CHECK(mixed.step(250000,{250000,250000,240000})==D::Release);
    for(int i=0;i<8;++i)
        CHECK(unstable.step(250000,i%2?exact:Limits{240000,250000,250000})==(i==7?D::Release:D::Checking));
    for(unsigned w=145;w<=250;++w){
        if(w==175)continue;
        unsigned t=w*1000;
        Monitor m;
        CHECK(m.step(t,{t,t,t})==D::Checking);
        CHECK(m.step(t,{t,t,t})==D::Checking);
        CHECK(m.step(t,{t,t,t})==D::Active);
        CHECK(m.step(t,{175000,t,t})==(t>175000?D::Active:D::Release));
    }
    std::cout<<"Sustained GPU/TPP clamps, overshoot, strict mode, startup checks and 105 targets PASS\n";
    HANDLE signal=CreateEventW(nullptr,TRUE,FALSE,nullptr);
    CHECK(signal);
    const auto future=liveFilter();
    CHECK(!future.empty() && future.find(L"timediff")==std::wstring::npos);
    auto sub=EvtSubscribe(nullptr,signal,L"System",future.c_str(),nullptr,nullptr,nullptr,EvtSubscribeToFutureEvents);
    CHECK(sub);
    auto q=EvtQuery(nullptr,L"System",filter,EvtQueryChannelPath|EvtQueryReverseDirection);
    CHECK(q);
    EVT_HANDLE row=nullptr;DWORD n=0;
    if(EvtNext(q,1,&row,1000,0,&n))EvtClose(row);
    else CHECK(GetLastError()==ERROR_NO_MORE_ITEMS);
    EvtClose(q);EvtClose(sub);CloseHandle(signal);
    std::cout<<"Production WHEA query and event subscription PASS\n";
}
