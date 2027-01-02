#include "user_power.h"
#include "pcf_session.h"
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
    FieldValue field{};field.id=192;field.status=0;field.type=1;field.timestamp=1;field.value.ui=95000;
    CHECK(field.wattsMw(192)==95000 && field.wattsMw(190)==NA);
    field.scope=1;CHECK(field.wattsMw(192)==NA);
    field.scope=0;field.status=3;CHECK(field.wattsMw(192)==NA);
    field.status=0;field.type=3;field.value.ull=0x100001000ull;CHECK(field.wattsMw(192)==NA);
    field.type=0;CHECK(field.wattsMw(192)==NA);
    {
        CHECK(CpuLimits::defaults().valid());
        auto ok=[](unsigned a,unsigned b,unsigned c,unsigned d){return CpuLimits{a,b,c,d}.valid();};
        CHECK(ok(35,35,169,200) && ok(180,210,350,320));
        CHECK(!ok(34,35,169,200) && !ok(181,210,350,320) && !ok(160,211,291,283));
        CHECK(!ok(35,34,169,200) && !ok(35,160,168,200) && !ok(35,160,351,320));
        CHECK(!ok(35,160,169,199) && !ok(160,160,291,321) && !ok(160,160,291,~0u));
        CHECK(!ok(160,159,291,263) && !ok(180,210,209,263));
        std::cout<<"CPU PL1/PL2/PL4/IccMax model boundaries PASS\n";
    }
    Reading r;
    CHECK(Choices(r).empty());
    {
        Reading x;
        x.host={L"hp",L"8e9a",L"F.06"};
        x.gpu=L"NVIDIA GeForce RTX 5090 Laptop GPU";x.driver=L"621.47";
        x.adapters={{0,x.gpu,L"uuid-a"}};x.adapter=0;x.identity=L"621.47/uuid-a";
        x.pciDevice=0x2C5810DE;x.pciSubsystem=0x8E9A103C;
        x.minMw=5000;x.maxMw=250000;x.defaultMw=95000;x.request=95000;x.enforced=175000;
        x.temperature=51;x.ac=x.setter=x.events=true;x.draw=32000;x.utilization=4;
        CHECK(Pcf::platformReady(x,350000,250000) && x.nvmlCeilingMw()==200000);
        CHECK(Pcf::platformReady(x,375000,250000));
        CHECK(!Pcf::platformReady(x,376000,250000) && !Pcf::platformReady(x,374999,250000));
        Pcf::LimitsOption off{},custom{0,90};
        CHECK(!off.temperatureReached(80) && !off.temperatureReached(95));
        CHECK(!custom.temperatureReached(89) && custom.temperatureReached(90));
        x.pciSubsystem=0x8E9B103C;CHECK(!x.omenGpu() && !Pcf::supported(x));
        x.pciSubsystem=0x8E9A103C;
        x.host.bios=L"F.07";CHECK(!Pcf::platformReady(x,350000,250000));
        x.host.bios=L"F.06";x.driver=L"other";CHECK(!Pcf::supported(x) && x.nvmlAvailable());
        x.driver=L"621.47";x.hpStatus=L"HP 8E9A  WMI";x.host.board=L"other";
        CHECK(!Pcf::supported(x) && x.nvmlAvailable());
        x.host.manufacturer=L"Other";x.host.board=L"8E9A";CHECK(!Pcf::supported(x));
        x.host.manufacturer=L"HP";x.gpu=L"NVIDIA GeForce RTX 4060 Laptop GPU";
        CHECK(!Pcf::supported(x) && x.eligible({Path::NVML,105000}));
        x.gpu=x.adapters.front().name;
        x.adapters.push_back({1,x.gpu,L"uuid-b"});
        CHECK(!Pcf::supported(x) && x.needsPicker() && resolveAdapter(x.adapters,L"")==NA);
        CHECK(resolveAdapter(x.adapters,L"uuid-a")==0 && resolveAdapter(x.adapters,L"missing")==NA);
        std::swap(x.adapters[0],x.adapters[1]);CHECK(resolveAdapter(x.adapters,L"uuid-a")==1);
        x.adapters[0].uuid=L"uuid-a";CHECK(resolveAdapter(x.adapters,L"uuid-a")==NA);
        x.adapters.clear();CHECK(resolveAdapter(x.adapters,L"")==NA);
        CHECK(x.nvmlCeilingMw()==200000);
        x.host={L"Other",L"Desktop",L"1.0"};x.gpu=L"NVIDIA GeForce RTX 4070";
        x.adapters={{0,x.gpu,L"desktop"}};x.adapter=0;x.identity=L"test/desktop";
        for(unsigned w:{45u,60u,75u,95u,115u,140u,175u,200u,225u,250u}){
            x.maxMw=w*1000;x.defaultMw=w*1000;x.request=w*1000;
            auto presets=Pcf::recommendations(x,true);
            CHECK(x.nvmlAvailable() && presets.back()==x.defaultMw);
            for(unsigned i=0;i<4;i++)CHECK(x.eligible({Path::NVML,presets[i]}) && (!i || presets[i]>presets[i-1]));
        }
        x.request=NA;CHECK(!x.nvmlAvailable());
        std::cout<<"Host, firmware, driver, UUID reorder, duplicate, device loss and ten GPU ranges passed."<<std::endl;
    }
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
    for(unsigned mw:{95000u,115000u,140000u,150000u,175000u}){
        hardware=r;hardware.defaultMw=mw;hardware.request=160000;
        auto t=powerDefault(hardware,session,Path::NVML);
        CHECK(t.path==Path::NVML && t.value==mw);
        CHECK(RunChange(session,hardware,t,reason,probe,setter,wait,true));
        CHECK(!session.pending() && hardware.request==mw);
    }
    hardware=r;hardware.defaultMw=115000;
    CHECK(RunChange(session,hardware,cap,reason,probe,setter,wait));
    auto t=powerDefault(hardware,session,Path::NVML);
    CHECK(t.value==115000 && session.original.value==150000);
    auto shown=hardware;
    hardware.defaultMw=140000;
    CHECK(!RunChange(session,shown,t,reason,probe,setter,wait,true));
    hardware.defaultMw=NA;
    CHECK(powerDefault(hardware,session,Path::NVML)==session.original);
    hardware.identity=L"other";
    CHECK(powerDefault(hardware,session,Path::NVML).path==Path::None);
    hardware=r;session={};
    CHECK(powerDefault(hardware,session,Path::NVML).path==Path::None);
    CHECK(RunChange(session,hardware,hp,reason,probe,setter,wait));
    t=powerDefault(hardware,session,Path::NVML);
    CHECK(t.path==Path::HP && t.value==1);
    CHECK(RunChange(session,hardware,t,reason,probe,setter,wait,true));
    CHECK(!session.pending() && hardware.hp==1);
    hardware=r;session={};
    auto changed=hardware;changed.maxMw=200000;
    CHECK(!RunChange(session,changed,cap,reason,probe,setter,wait));
    std::cout<<"User power and per-device defaults passed."<<std::endl;
    if(argc>1) {
        Reading live=Probe();
        std::wcout<<live.gpu<<L" "<<live.driver<<L" "<<live.hpStatus<<L" "<<live.nvStatus
            <<L" vbios="<<live.vbios<<L" omen="<<live.omenGpu()<<L" hp="<<live.hp<<L" request="<<live.request<<L" max="<<live.maxMw
            <<L" enforced="<<live.enforced<<L" draw="<<live.draw<<L" AC="<<live.ac
            <<L" events="<<live.events<<L" choices="<<Choices(live).size()<<std::endl;
        Shutdown();
    }
}
