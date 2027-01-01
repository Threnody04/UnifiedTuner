#include "user_power.h"
#include <iostream>
#include <algorithm>
using namespace UserPower;
#define CHECK(x) do { if(!(x)) {std::cerr<<"Failed line "<<__LINE__<<std::endl; return 1;} } while(0)
int main(int argc,char**) {
    for(unsigned i=0;i<4;i++) {
        for(unsigned gps : { 0, 70, 87, 91 }) {
            HpProfile p{{1,1,0,static_cast<unsigned char>(gps)}};
            CHECK(p.select(i) && p.level()==i);
            CHECK(p.bytes[2]==0 && p.bytes[3]==gps);
            CHECK(!p.select(4) && p.level()==i);
        }
    }
    HpProfile restore{{1,2,1,84}};
    CHECK(restore.select(0) && restore.select(3));
    CHECK(restore.bytes[2]==1 && restore.bytes[3]==84);
    HpProfile unknown{{0,2,1,87}};
    CHECK(unknown.level()==NA && !unknown.select(1));
    Reading r;
    CHECK(Choices(r).empty());
    r.ac=true; r.minMw=5000; r.maxMw=175000; r.setter=true; r.identity=L"gpu-test";
    CHECK(Choices(r).empty());
    r.request=150000;
    Target goal{Path::NVML,250000}, cap{Path::NVML,175000}, hp{Path::HP,3};
    CHECK(!r.eligible(goal) && r.eligible(cap));
    CHECK(Choices(r).front()==cap);
    r.maxMw=300000;
    CHECK(Choices(r).front()==goal);
    CHECK(!r.eligible({Path::NVML,251000}));
    r.hp=1;
    CHECK(Choices(r)[3]==hp && !r.eligible({Path::HP,4}));
    Session session;
    CHECK(session.allowed(r,hp));
    session.record(r,hp);
    CHECK(!session.allowed(r,cap) && !session.allowed(r,session.original));
    r.hp=3;
    CHECK(session.allowed(r,session.original));
    r.identity=L"other";
    CHECK(!session.allowed(r,session.original));
    r.identity=L"gpu-test";
    session.record(r,session.original);
    CHECK(!session.pending());
    session.record(r,Target{Path::HP,1});
    session.reconcile(r);
    CHECK(!session.pending());
    r.ac=false;
    CHECK(!session.allowed(r,goal) && !session.allowed(r,hp));
    r.ac=true; r.hp=1; r.maxMw=175000;
    Reading hardware=r;
    int writes=0,reads=0;
    std::wstring reason;
    auto probe=[&] { ++reads; return hardware; };
    auto setter=[&](Target t,Target) {
        ++writes;
        if(t.path==Path::HP) hardware.hp=t.value;
        else hardware.request=t.value;
        return WriteOutcome{true,0};
    };
    auto wait=[] {};
    HpProfile raw{{0,1,1,87}};
    CHECK(raw.level()==NA && !PrepareHpChange(raw,NA,3,true));
    HpProfile current{{1,0,0,84}};
    CHECK(!PrepareHpChange(current,1,3,false) && current.level()==1);
    CHECK(PrepareHpChange(current,1,3,true) && current.level()==3);
    CHECK(current.bytes[2]==0 && current.bytes[3]==84);
    // Another application selects the desired profile between Probe and the final HP read.
    auto raced=[&](Target t,Target before) {
        hardware.hp=current.level();
        if(!PrepareHpChange(current,before.value,t.value,true)) return WriteOutcome{false,-1};
        ++writes;
        return WriteOutcome{true,0};
    };
    CHECK(!RunChange(session,r,hp,reason,probe,raced,wait));
    CHECK(writes==0 && reads==1 && !session.pending());
    hardware=r;
    CHECK(!RunChange(session,r,hp,reason,probe,[](Target,Target){return WriteOutcome{false,-2};},wait));
    CHECK(reads==2 && !session.pending());
    CHECK(!RunChange(session,r,goal,reason,probe,setter,wait) && writes==0);
    hardware.hp=2;
    CHECK(!RunChange(session,r,hp,reason,probe,setter,wait) && writes==0);
    hardware=r;
    CHECK(RunChange(session,r,hp,reason,probe,setter,wait) && writes==1);
    CHECK(session.pending() && session.original.value==1 && hardware.hp==3);
    CHECK(!RunChange(session,hardware,cap,reason,probe,setter,wait) && writes==1);
    CHECK(RunChange(session,hardware,session.original,reason,probe,setter,wait));
    CHECK(!session.pending() && hardware.hp==1);
    reads=writes=0;
    auto reject=[&](Target,Target) { ++writes; return WriteOutcome{true,3}; };
    CHECK(!RunChange(session,r,cap,reason,probe,reject,wait));
    CHECK(reads==4 && writes==1 && !session.pending());
    CHECK(RunChange(session,r,cap,reason,probe,setter,wait));
    CHECK(session.pending() && session.original.value==150000 && hardware.request==175000);
    Reading display=hardware;
    CHECK(!RunChange(session,display,session.original,reason,probe,
        [&](Target,Target) { hardware.request=NA; return WriteOutcome{true,0}; },wait));
    CHECK(session.pending() && !session.allowed(hardware,cap));
    hardware=r;
    session.reconcile(hardware);
    CHECK(!session.pending());
    std::cout<<"User power checks passed."<<std::endl;
    if(argc>1) {
        Reading live=Probe();
        std::wcout<<live.gpu<<L" "<<live.driver<<L" "<<live.hpStatus<<L" "<<live.nvStatus
            <<L" hp="<<live.hp<<L" request="<<live.request<<L" max="<<live.maxMw
            <<L" enforced="<<live.enforced<<L" draw="<<live.draw<<L" AC="<<live.ac
            <<L" events="<<live.events<<L" choices="<<Choices(live).size()<<std::endl;
        Shutdown();
    }
}
