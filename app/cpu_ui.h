#pragma once
#include "cpu.h"
#include "omen_panel.h"
#include "intel_cpu.h"
namespace CpuUi {
using std::wstring;
using std::to_wstring;
using Cpu::NA;
using Cpu::CpuLimits;
static HWND discard{},reset{},backend{};
static bool direct=false;
static CpuLimits sdkInitial{};
static wstring notice;
static unsigned mismatch=0;
static ULONGLONG checkTick=0;
static void watch(const Cpu::Sample& s);
static bool editing=false,sync=false,submitted=false;
using OmenPanel::Status;
static OmenPanel::Snapshot base;
static CpuLimits initial{};
static DWORD initialPid=0;
static CpuLimits last{};
static wstring feedback;
static const wchar_t* t(const wchar_t* zh,const wchar_t* en){return UiIsChinese()?zh:en;}
static wstring number(unsigned n,const wchar_t* unit){return n==NA?wstring(L"—"):to_wstring(n)+unit;}
static wstring watts(unsigned n){return n==NA?wstring(L"—"):UiWatts(n);}
static wstring flags(unsigned n){return n==NA?L"—":n?t(L"是",L"Yes"):t(L"否",L"No");}
static const wchar_t* names[]={L"PL1",L"PL2",L"PL4",L"IccMax"};
static wstring pairText(CpuLimits v){
    wstring s;
    for(int i=0;i<4;i++)if(v.at(i)!=base.cpu.at(i)){
        if(!s.empty())s+=L"   ";
        s+=wstring(names[i])+L" "+to_wstring(v.at(i))+(i==3?L" A":L" W");
    }
    return s;
}
static CpuLimits draft(){
    CpuLimits v;
    for(int i=0;i<4;i++){
        LONG n=0;
        if(i==2 && direct && GetWindowTextLengthW(edit[i])==0)continue;
        if(ReadEditLong(edit[i],n) && n>0)v.at(i)=unsigned(n);
        else v.at(i)=NA;
    }
    return v;
}
static const wchar_t* connection(Status st){
    switch(st){
    case Status::Mode:return t(L"请在 OMEN 选择大师模式，再打开电源设置并刷新。",L"Select Unleashed > Power Settings in OMEN and refresh.");
    case Status::Pending:return t(L"OMEN 有待应用设置。请先处理，再刷新。",L"Resolve pending OMEN edits and refresh.");
    case Status::Layout:return t(L"请在 OMEN 打开大师 → 电源设置 → 手动调节，再刷新。控件或量程变化时禁止写入。",L"Open Unleashed > Power Settings > Manual in OMEN, then refresh. Ranges must match.");
    case Status::Partial:return t(L"OMEN 可能留有部分草稿，未点击应用。请在 OMEN 核对。",L"Partial OMEN draft possible. Apply was not clicked. Check OMEN.");
    case Status::Unconfirmed:return t(L"无法确认 OMEN 提交结果，请检查 OMEN 和传感器。",L"Submission unconfirmed. Check OMEN and sensors.");
    case Status::Conflict:return t(L"OMEN 界面或参数已变。请丢弃草稿后刷新。",L"OMEN changed. Discard edits and refresh.");
    default:return t(L"请打开已适配的 OMEN 1101.2612.3.0，进入大师 → 电源设置 → 手动调节，再刷新。",L"Open OMEN 1101.2612.3.0 > Unleashed > Power Settings > Manual, then refresh.");
    }
}
static bool transitional(){
    auto state=PowerView::guard.state;
    return state==Pcf::Checking || state==Pcf::Returning || state==Pcf::Unverified || PowerView::closing;
}
static const wchar_t* block(CpuLimits v){
    if(!Cpu::supported || g_legacyMode)return t(L"此机型仅支持 CPU 监控。",L"CPU monitoring only on this model.");
    if(!base.clean())return direct?t(L"请重新读取 SDK。",L"Read the SDK again."):connection(base.status);
    if(!v.valid(direct))return t(L"请按标注范围输入整数，PL1 ≤ PL2 ≤ PL4。",L"Use whole values within range. PL1 ≤ PL2 ≤ PL4.");
    if(v==base.cpu)return t(L"未更改 CPU 参数。",L"No CPU changes.");
    if(transitional())return t(L"等待功耗核验。",L"Wait for power verification.");
    SYSTEM_POWER_STATUS line{};
    if(!GetSystemPowerStatus(&line) || line.ACLineStatus!=1)return t(L"请接通交流电源。",L"Connect AC power.");
    const auto& s=Cpu::live;
    if(GetTickCount64()-Cpu::lastTick>3200 || s.usage>30)
        return t(L"等待 CPU 利用率降至 30% 以内。",L"Wait for CPU usage ≤30%.");
    if(s.thermal==1 || (s.throttle!=NA && s.throttle>0) || (s.temp!=NA && s.temp>=85))
        return t(L"请等待 CPU 降温并结束限频。",L"Wait for the CPU to cool and throttling to end.");
    return nullptr;
}
static void render(){
    if(!reset)return;
    UiDraft(2,editing || Perf::book.dirty());
    if(g_page!=2)return;
    const auto& s=Cpu::live;
    auto put=[](int i,const wstring& str){UiSetText(text[i],str.c_str());};
    put(0,t(L"CPU 封装功耗",L"CPU package"));put(1,watts(s.package));
    put(2,wstring(t(L"本次峰值   ",L"Peak   "))+watts(Cpu::peak?Cpu::peak:NA));
    put(3,t(L"CPU 利用率",L"CPU usage"));put(4,number(s.usage,L"%"));
    put(5,wstring(t(L"系统频率   ",L"OS clock   "))+number(s.mhz,L" MHz"));
    put(6,t(L"CPU + GPU 估算",L"CPU + GPU estimate"));put(7,watts(s.sum(PowerView::live.draw)));
    put(8,L"GPU   "+watts(PowerView::live.draw));
    Perf::render();
    put(10,Cpu::name.empty()?L"CPU":Cpu::name);
    const int caption[]={9,11,12,24};
    for(int i=0;i<4;++i){
        wstring label=names[i];
        if(base.clean() && base.cpu.at(i))label+=L"  "+to_wstring(base.cpu.at(i))+(i==3?L" A":L" W");
        put(caption[i],label+L"   ·   "+to_wstring(CpuLimits::low[i])+L"–"+to_wstring(CpuLimits::high[i])+
            (base.clean() && base.cpu.at(i)?L"":i==3?L" A":L" W"));
    }
    const bool enable=Cpu::supported && base.clean() && !g_legacyMode && !transitional();
    for(int i=0;i<4;++i){EnableWindow(edit[i],enable);EnableWindow(slider[i],enable);}
    EnableWindow(discard,editing || Cpu::supported);
    EnableWindow(reset,enable && (direct?sdkInitial.valid(true) && sdkInitial!=draft():initial.valid() && initialPid==base.pid && initial!=draft()));
    EnableWindow(backend,Cpu::supported && !editing && !transitional());
    UiSetText(backend,direct?t(L"切回 OMEN",L"Use OMEN"):t(L"SDK 直连",L"Direct SDK"));
    UiSetText(discard,editing?t(L"丢弃草稿",L"Discard edits"):direct?t(L"重新读取",L"Read again"):t(L"重新连接",L"Reconnect"));
    UiSetText(reset,t(L"载入初始值",L"Stage initial values"));
    const auto reason=editing?block(draft()):nullptr;
    put(13,!Cpu::supported?t(L"仅监控。四项调节适配 HP 8E9A F.06 和 290HX Plus。",L"Monitoring only. Requires HP 8E9A F.06 / 290HX Plus."):
        direct?(!base.clean()?feedback:reason?reason:editing?
            t(L"仅提交改过的项。PL4 为实验项，留空跳过。",L"Edited values only. Leave experimental PL4 blank to skip."):
            !feedback.empty()?feedback:t(L"XTU 直连 · PL4 无完整读回，留空跳过。后台可能覆盖，程序不抢写。",L"XTU linked. Blank PL4 skips HP. No auto-reapply.")):
        !base.clean()?connection(base.status):reason?reason:editing?t(L"仅修改草稿。应用全部将保存至 OMEN，退出后保留。",L"Draft only. Apply all saves to OMEN even after exit."):
        !feedback.empty()?feedback:t(L"标题显示 OMEN 原值和范围，输入框为草稿。应用后退出仍保留。",L"Labels show OMEN values and ranges. Edits persist after Apply all."));
    put(14,t(L"实时传感器",L"Live sensors"));
    put(15,wstring(t(L"封装温度     ",L"Package temp     "))+number(s.temp,L" °C"));
    put(16,L"PL1   "+number(s.pl1,L" W")+L"       PL2   "+number(s.pl2,L" W"));
    put(17,wstring(t(L"热限频    ",L"Thermal    "))+flags(s.thermal)+t(L"      节流    ",L"      Throttle    ")+number(s.throttle,L"%"));
    put(18,wstring(t(L"功耗限制    ",L"Power limit    "))+flags(s.power)+L"      EDP    "+flags(s.edp));
    put(19,direct?(base.clean()?t(L"Intel XTU   /   单次写入",L"Intel XTU   /   One shot"):t(L"SDK 未连接",L"SDK unavailable")):base.clean()?t(L"OMEN 手动调节已连接",L"OMEN manual controls linked"):t(L"OMEN 手动调节未连接",L"OMEN controls not linked"));
    put(20,wstring(s.rapl?L"RAPL":L"Windows")+(s.hw?L"   /   HWiNFO":L"")+(s.aida?L"   /   AIDA64":L""));
    put(21,direct?(notice.empty()?t(L"OMEN 后台可能周期性覆盖 PL1。",L"OMEN may override PL1 periodically."):notice):t(L"— 表示无读数。可接入 HWiNFO 或 AIDA64。",L"— unavailable. Enable HWiNFO or AIDA64 output."));
    const auto& o=OmenCpu::current;
    put(22,o.stamp.empty()?t(L"未读到 OMEN 配置",L"No OMEN profile data"):
        wstring(t(L"OMEN 保存值   ",L"OMEN saved   "))+o.stamp);
    put(23,L"PL3  —      PL4  "+number(o.pl4?o.pl4:NA,L" W")+L"      IccMax  "+number(o.icc?o.icc:NA,L" A"));
}
static void fill(CpuLimits v,bool stage=false){
    sync=true;
    for(int i=0;i<4;i++){
        bool has=v.valid(direct) && v.at(i);
        SetWindowTextW(edit[i],has?to_wstring(v.at(i)).c_str():L"");
        SendMessageW(slider[i],TBM_SETPOS,TRUE,has?v.at(i):CpuLimits::low[i]);
        if(i==2)SendMessageW(edit[i],EM_SETCUEBANNER,TRUE,(LPARAM)(direct?L"—":L""));
    }
    sync=false;editing=stage && v!=base.cpu;render();
}
static void refresh(bool explicitRead=false){
    if(!reset || editing)return;
    if(direct){
        if(!explicitRead){render();return;}
        feedback=t(L"正在读取 XTU…",L"Reading XTU…");render();
        const DWORD rc=IntelCpu::run(L"--read");
        base={};base.sdk=true;
        if(IntelCpu::decode(rc,base.cpu)){
            base.status=Status::Ready;
            if(!sdkInitial.valid(true))sdkInitial=base.cpu;
            if(submitted && (base.cpu.sustained!=last.sustained || base.cpu.burst!=last.burst || base.cpu.amps!=last.amps)){
                submitted=false;
                notice=t(L"SDK 值已改变。保留外部修改，不重写。",L"SDK values changed. No auto-reapply.");
            }
            feedback.clear();
        }else feedback=IntelCpu::error(rc);
        fill(base.cpu);return;
    }
    base=Cpu::supported?OmenPanel::run():OmenPanel::Snapshot{};
    if(base.clean()){
        if(base.pid!=initialPid){initial=base.cpu;initialPid=base.pid;}
        if(submitted && base.cpu!=last)submitted=false;
    }
    feedback.clear();fill(base.clean()?base.cpu:CpuLimits{});
}
static void switchBackend(){
    if(editing || !Cpu::supported || g_legacyMode || transitional())return;
    direct=!direct;submitted=false;mismatch=0;notice.clear();feedback.clear();
    base={};refresh(true);
}
static void discardEdits(){
    if(direct && editing && base.clean()){fill(base.cpu);return;}
    editing=false;refresh(true);
}
static void watch(const Cpu::Sample& s){
    if(!direct || !submitted || checkTick==Cpu::lastTick)return;
    checkTick=Cpu::lastTick;
    bool different=(s.pl1!=NA && s.pl1!=last.sustained) || (s.pl2!=NA && s.pl2!=last.burst);
    mismatch=different?mismatch+1:0;
    if(mismatch>=3){
        notice=t(L"动态 PL 与请求连续不符，请重新读取。未重写。",L"Dynamic PL differs. Read again. No retry.");
        submitted=false;mismatch=0;
    }
}
static void changed(int i){
    if(sync || !reset || !base.clean())return;
    LONG v{};
    if(ReadEditLong(edit[i],v) && v>=LONG(CpuLimits::low[i]) && v<=LONG(CpuLimits::high[i]))
        SendMessageW(slider[i],TBM_SETPOS,TRUE,v);
    editing=draft()!=base.cpu;render();
}
static void layout(bool visible,int margin,int inner,int height){
    auto display=[](HWND c,bool on){
        if(c && bool(GetWindowLongPtrW(c,GWL_STYLE)&WS_VISIBLE)!=on)ShowWindow(c,on?SW_SHOWNA:SW_HIDE);
    };
    const bool pl=visible && !Perf::advanced;
    for(int i=0;i<25;i++)display(text[i],(i<9 || (i>=14 && i<=23))?visible:pl);
    for(auto c:edit)display(c,pl);
    for(auto c:slider)display(c,pl);
    display(discard,pl);display(reset,pl);display(backend,visible);
    if(!visible || !reset){Perf::layout(false,0,0,0,0);return;}
    for(int i=0;i<25;++i)UiFont(text[i],i<9 && i%3==1?g_uiMetricFont:i==14?g_uiStateFont:g_uiCaptionFont);
    for(auto h:edit)UiFont(h);
    UiFont(discard);UiFont(reset);
    for(int i=0;i<3;++i){
        const int x=margin+i*(inner+14)/3,w=margin+(i+1)*(inner+14)/3-x-14;
        UiAddCard(x,128,w,102);
        UiPlace(text[3*i],x+18,139,w-36,20);UiPlace(text[3*i+1],x+17,158,w-34,40);
        UiPlace(text[3*i+2],x+18,201,w-36,21);
    }
    const int y=244,h=height-y-44,w=(inner-14)*53/100,x=margin+20,span=w-40;
    UiAddCard(margin,y,w,h);
    Perf::layout(true,x,y,span,h);
    if(pl){
        UiPlace(text[10],x,y+53,span,23);
        const int captions[]={9,11,12,24};
        for(int i=0;i<4;++i){
            int top=y+84+81*(i/2),left=x+(i%2)*(span/2+10),width=span/2-10;
            UiPlace(text[captions[i]],left,top,width,24);
            UiPlace(slider[i],left,top+29,width-67,31);
            UiAddCard(left+width-60,top+26,60,34,true,edit[i]);UiPlace(edit[i],left+width-55,top+32,50,22);
        }
        UiPlace(text[13],x,y+244,span,h-304);
        UiPlace(discard,x,y+h-56,span/2-5,38);UiPlace(reset,x+span/2+5,y+h-56,span/2-5,38);
    }
    const int rx=margin+w+14,rw=inner-w-14;
    UiAddCard(rx,y,rw,h);UiPlace(text[14],rx+20,y+16,rw-40,27);
    for(int i=0;i<6;i++)UiPlace(text[15+i],rx+20,y+48+i*26,rw-40,23);
    UiPlace(text[21],rx+20,y+205,rw-40,42);
    UiPlace(text[22],rx+20,y+250,rw-40,23);
    UiPlace(text[23],rx+20,y+278,rw-40,28);
    const int bw=(rw-50)/2;
    UiFont(backend);UiSelected(backend,direct);UiPlace(backend,rx+20,y+h-56,bw,38);
    UiFont(Perf::omen);UiPlace(Perf::omen,rx+30+bw,y+h-56,bw,38);
    render();
}
static bool send(CpuLimits v){
    if(block(v))return false;
    if(direct){
        if(!base.sdk || !base.clean())return false;
        const auto before=base.cpu;
        const bool intel=v.sustained!=before.sustained || v.burst!=before.burst || v.amps!=before.amps;
        notice.clear();feedback.clear();mismatch=0;
        if(intel){
            DWORD rc=IntelCpu::run(L"--apply "+IntelCpu::values(before)+L" "+IntelCpu::values(v));
            CpuLimits readback{};
            if(!IntelCpu::decode(rc,readback)){
                base.status=Status::Unconfirmed;submitted=false;
                feedback=IntelCpu::error(rc);LogLine(L"XTU rc="+to_wstring(rc));render();return false;
            }
            base.cpu=readback;
            last=readback;submitted=true;
            LogLine(L"XTU readback PL1 / PL2 / IccMax "+IntelCpu::values(readback));
        }
        if(v.peak){
            DWORD rc=base.cpu.burst>v.peak?17:IntelCpu::run(L"--pl4 "+to_wstring(v.peak));
            LogLine(L"HP PL4 request "+to_wstring(v.peak)+L" rc="+to_wstring(rc));
            if(rc!=23){
                feedback=(intel?wstring(t(L"XTU 已完成。",L"XTU applied. ")):wstring())+IntelCpu::error(rc);
                base.status=Status::Unconfirmed;render();return false;
            }
            last=base.cpu;last.peak=v.peak;submitted=true;
            feedback=t(L"HP 接受 PL4 请求，完整值无法核验。已清空 PL4 草稿。",L"HP accepted PL4. Full readback unavailable. PL4 cleared.");
        }else feedback=t(L"XTU 已读回。后续若有其他程序覆盖，不自动重写。",L"XTU readback verified. No auto-reapply.");
        fill(base.cpu);return true;
    }
    auto result=OmenPanel::run(&base,v);
    LogLine(L"CPU OMEN panel status="+to_wstring(int(result.status))+L" "+pairText(v));
    if(result.status!=Status::Submitted){
        base.status=result.status;
        feedback=connection(result.status);render();return false;
    }
    last=v;submitted=true;base.cpu=v;
    feedback=t(L"OMEN 已接受界面提交，实际限制请核对传感器。",L"OMEN UI accepted. Check the effective limits separately.");
    fill(v);return true;
}
}
