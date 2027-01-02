#pragma once
#include <windowsx.h>
#include <commdlg.h>
#include <fstream>
#include "rtss.h"
#pragma comment(lib,"Comdlg32.lib")

namespace Studio {
using std::wstring;
using std::to_wstring;
using UserPower::NA;
using PowerView::live;
using PowerView::guard;
using PowerView::busy;
static const wchar_t* txt(const wchar_t* zh,const wchar_t* en){return UiIsChinese()?zh:en;}
static HWND win{},owner{},hud{};
static HWND controls[100]{};

static unsigned page=0,slot=1;
static bool osd=false;
static void clearOsd(){
    if(!osd)return;
    Rtss::Rate ignored;
    for(int i=0;i<4 && !Rtss::update(nullptr,ignored);++i)Sleep(5);
    osd=false;
}
static bool dragging=false,linked=true;
static int dragStart=0,dragDelta=0;
static std::vector<int> dragBase;
static Curve::Table table,original,last,uncertain;
static wstring input(HWND field){wchar_t text[80]{};GetWindowTextW(field,text,80);return text;}
// Profiles use the same edit controls as the two tuning pages. No shadow drafts.
struct Profile {
    unsigned format,watts,minutes,celsius;
    long core,mem;
    wchar_t key[192];
    unsigned count;
    int uv[255],offset[255];
    // Keep the existing binary layout. Formats 4 and 5 store NVML instead of PCF.
    bool nvml()const{return format==4 || format==5;}
    bool curve()const{return format==2 || format==4;}
};
static constexpr auto profileKey=L"Software\\UnifiedTuner\\Profiles";
static Profile preview{};
static bool slotFound=false;
static void readSlot(){
    DWORD bytes=sizeof(preview);
    preview={};
    slotFound=RegGetValueW(HKEY_CURRENT_USER,profileKey,(L"Slot"+to_wstring(slot)).c_str(),
        RRF_RT_REG_BINARY,nullptr,&preview,&bytes)==ERROR_SUCCESS && bytes==sizeof(preview) &&
        preview.format>=1 && preview.format<=5 && !preview.key[191] && preview.count<=255;
}
static bool confirming=false;
struct Confirm {
    Confirm(){confirming=true;}
    ~Confirm(){confirming=false;}
};
static std::vector<int> draft;
static std::deque<std::vector<int>> undoStack,redoStack;
static void checkpoint(const std::vector<int>& before){
    if(before==draft)return;
    if(undoStack.size()>=48)undoStack.pop_front();
    undoStack.push_back(before);redoStack.clear();
}
static wstring identity,ownerId;
static size_t point=0;
static bool hasCurve(){return !original.points.empty();}
static void modeLabels();
static void caption(){
    const wchar_t* names[]={
        PowerView::tr(L"Power",L"功耗",L"Мощность"),PowerView::tr(L"Offsets",L"频率偏移",L"Частоты"),
        PowerView::tr(L"CPU",L"CPU 调节",L"CPU"),PowerView::tr(L"Monitor",L"实时监控",L"Мониторинг"),
        PowerView::tr(L"Profiles",L"方案管理",L"Профили"),PowerView::tr(L"Diagnostics",L"系统诊断",L"Диагностика")};
    for(int i=0;i<6;i++)SetWindowTextW(g_nav[i],names[i]);
    SetWindowTextW(g_guardTitle,txt(L"自动恢复默认",L"Auto restore defaults"));
    SetWindowTextW(g_guardLabel[0],txt(L"定时恢复     0–240 分钟",L"Timer     0–240 min"));
    SetWindowTextW(g_guardLabel[1],txt(L"温度回退     50–95 °C",L"Temperature     50–95 °C"));
    SetWindowTextW(g_guardHelp,txt(L"填 0 关闭对应条件。驱动热限频仍会触发回退。",L"Zero disables one condition. Driver, power and hardware checks stay active."));
    SetWindowTextW(g_sampleTitle,txt(L"负载状态",L"Load status"));
    SetWindowTextW(g_advanced,txt(L"高级偏移与比例",L"Advanced controls"));
    SetWindowTextW(g_discard,txt(L"丢弃草稿",L"Discard edits"));
    modeLabels();
    SetWindowTextW(g_trayHint,PowerView::tr(L"Amber dot = draft   /   PCF stays in tray   /   Ctrl + 1–5",L"黄点表示草稿   /   托盘保持 PCF   /   Ctrl + 1–5",L"Свернуть в трей   ·   Ctrl + 1–5"));
}
static void notice(HWND h){MessageBoxW(h,txt(L"请先在频率偏移页打开曲线编辑器，恢复原曲线并应用。",L"Restore this session's V/F curve first."),L"Unified Tuner",MB_ICONWARNING);}
static bool confirmExit(HWND h){
    return (!hasCurve() && !Curve::nativePending()) || MessageBoxW(h,txt(L"本次修改的曲线或超频设置尚未恢复。退出后将失去本次快照，仍然退出？",
        L"Exit with modified tuning and discard the recovery snapshot?"),L"Unified Tuner",MB_YESNO|MB_DEFBUTTON2|MB_ICONWARNING)==IDYES;
}
static void show(int id,const wstring& s){SetWindowTextW(controls[id],s.c_str());}
static void status(const wstring& s){show(9,s);}
static wstring num(unsigned n,const wchar_t* suffix=L""){return n==NA?L"—":to_wstring(n)+suffix;}
struct Frame {
    unsigned long long ms;
    unsigned watts,cap,request,pcf,f7,total,temp,busyPct,core,mem,fan,goal,fps,frameUs;
    Cpu::Sample cpu;
    unsigned asked1,asked2,asked4,askedIcc;
};
static std::deque<Frame> history;
static wstring historyId;
#include "monitor.h"

static bool identityOK(){
    return uncertain.points.empty() && !identity.empty() && identity==live.identity && (!hasCurve() || (identity==ownerId &&
        last.control==table.control && last.sameShape(table)));
}
// Slot I/O never owns the power session. It can update controls while the worker monitors the old target.
static const wchar_t* profileBlock(){
    if(g_legacyMode || PowerView::closing || g_popup || !identityOK() || identity.size()>=192 ||
       draft.size()>255 || draft.size()!=table.points.size())
        return txt(L"设备或曲线不匹配，请核对设备状态。",L"Verify the GPU and curve snapshot.");
    if(guard.state==Pcf::Checking || guard.state==Pcf::Returning)
        return txt(L"功耗切换中，请等待核验完成。",L"Wait for power verification.");
    if(guard.state==Pcf::Unverified)
        return txt(L"恢复未确认，请先核对功耗状态。",L"Check unverified power recovery.");
    if(g_restoreOffsets)return txt(L"请先完成或取消偏移恢复。",L"Complete or cancel the pending reset first.");
    return nullptr;
}
// Shared readiness for the UI and the final pre-write check. Power ownership stays with PCF.
static const wchar_t* tuningBlock(const UserPower::Reading& r,const Pcf::View& v,bool curve){
    if(PowerView::closing || v.state==Pcf::Checking || v.state==Pcf::Returning)
        return txt(L"功耗切换中，请等待读数稳定。",L"Wait for the power transition to finish.");
    if(v.state==Pcf::Unverified)return txt(L"恢复尚未确认，请在功耗页核验。",L"Check recovery on the Power page.");
    if(g_legacyMode && !curve)return nullptr;
    if(!r.single())return txt(L"多卡模式只支持 NVML 功耗和监控。",L"Multiple GPUs support NVML power and monitoring only.");
    if(r.identity.empty() || (g_curveMode && !identityOK()))
        return txt(L"设备或曲线快照已变化，请重读设备。",L"GPU or curve changed. Reload device values.");
    if(curve && (!g_curveMode || !table.editable || !Pcf::supported(r) || !identityOK() || Curve::conflicts()))
        return txt(L"曲线仅可预览，请检查设备适配和偏移。",L"Preview only. Check support and offset conflicts.");
    if(PowerView::session.pending() && !PowerView::session.allowed(r,PowerView::session.last))
        return txt(L"功耗策略已变化，请先核对功耗页。",L"Power policy changed. Check Power first.");
    if(v.state==Pcf::Active){
        const unsigned goal=v.target();
        auto stable=[&](unsigned mw){
            const Pcf::Guard::Monitor monitor{};
            return !monitor.hardFault(goal,mw) && goal-mw<=Pcf::Guard::Monitor::tolerance;
        };
        if((v.platformTarget && (!Pcf::validPlatformTarget(v.platformTarget) || !r.platformBios())) ||
           v.total!=(v.platformTarget?v.platformTarget:Pcf::platformBase))
            return txt(L"等待平台读回与 TPP 目标一致。",L"Waiting for the platform to match its TPP target.");
        if(!Pcf::inRangeMw(r,goal) || v.reason!=Pcf::None ||
            !stable(r.enforced) || !stable(v.pcf) || !stable(v.f7) ||
            Pcf::options.temperatureReached(r.temperature))
            return txt(L"等待执行上限、PCF 与 F7 读数稳定。",L"Waiting for consistent limit, PCF and F7 readings.");
    }
    if(curve || v.state==Pcf::Active || (Pcf::supported(r) && r.enforced!=175000)){
        if(!r.enforced || r.enforced==NA || r.maxMw==NA || r.enforced<r.minMw || r.enforced>r.maxMw)
            return txt(L"无法核对执行上限，请刷新功耗读数。",L"Cannot verify the active limit. Refresh Power.");
        if(!r.ac || !r.events || (r.reasons&0xe8ull) || !r.temperature || r.temperature>=85)
            return txt(L"请接电，确保 GPU 低于 85°C 且无异常限频。",L"Need AC, GPU below 85°C and no fault flags.");
        if(r.utilization>30)return txt(L"请暂停负载，等待 GPU 利用率降至 30% 以内。",L"Pause load until GPU usage is at most 30%.");
    }
    return nullptr;
}
struct TuningReview {
    const UserPower::Reading before=live;
    const Pcf::View power=guard;
    const bool mode=g_curveMode;
    wstring description() const {
        if(g_legacyMode)return {};
        const auto tpp=power.state==Pcf::Active && power.platformTarget?
            L"TPP "+UiWatts(power.platformTarget)+L"    /    ":wstring{};
        return tpp+txt(L"执行上限  ",L"Active limit  ")+UiWatts(before.enforced)+
            txt(L"   ·   本次不调整功耗\n\n",L"   ·   Power unchanged by this action\n\n");
    }
    bool matches(const UserPower::Reading& r,const Pcf::View& v,bool curve)const{
        if(mode!=g_curveMode || power.state!=v.state || power.target()!=v.target() || power.platformTarget!=v.platformTarget ||
           tuningBlock(r,v,curve))return false;
        return g_legacyMode || (before.sameDevice(r) && before.minMw==r.minMw && before.maxMw==r.maxMw &&
            (power.state==Pcf::Active || before.enforced==r.enforced));
    }
    bool recheck(bool curve,unsigned platform=0,unsigned gpu=0,Pcf::LimitsOption limits={}) const {
        const auto r=g_legacyMode?live:UserPower::Probe();
        if(platform && (!Pcf::platformReady(r,platform,gpu) || limits.temperatureReached(r.temperature)))return false;
        Pcf::View current=guard;
        if(current.state==Pcf::Active && !Pcf::activeSnapshot(r,power.target(),current))return false;
        return matches(r,current,curve);
    }
};
static const wchar_t* changedMessage(){
    return txt(L"设备、负载或功耗状态已变化，已取消写入。请重新核对。",L"Device, load or power changed. Write cancelled. Review again.");
}
static bool memoryCompatible(){
    if(!hasCurve())return !g_curveMode || (identityOK() && !Curve::conflicts());
    Curve::Table check;
    return !Curve::conflicts() && identityOK() && Curve::read(check) &&
        check.editable && check.control==last.control && check.sameShape(last);
}
static void changeSlot(unsigned s){
    slot=s;readSlot();
    for(unsigned i=1;i<=5;i++){
        show(40+i,to_wstring(i));UiSelected(controls[40+i],s==i);
    }
}
static bool settingPoint=false,typing=false,invalidPoint=false;
static void curveHelp(){
    if(page!=1)return;
    if(point>=draft.size()){show(6,txt(L"未检测到曲线数据。",L"Curve unavailable."));return;}
    const auto g=linked?table.group(point):Curve::Group{point,point+1};
    LONG n{};
    if(invalidPoint || !ReadEditLong(controls[24],n) || n<-1000 || n>1000){
        show(6,txt(L"偏移无效或超出选区范围，请输入整数 MHz。",L"Enter the target offset in whole MHz."));return;
    }
    const auto p=table.points[point];
    show(6,txt(L"已读偏移 ",L"Read ")+to_wstring(p.delta/1000)+txt(L" → 目标 ",L" → target ")+to_wstring(n)+
        L" MHz    "+to_wstring(p.khz/1000)+L" → "+to_wstring((p.khz-p.delta+n*1000)/1000)+L" MHz     "+
        txt(L"选区 ",L"Selection ")+to_wstring(g.end-g.first)+txt(L" 点    拉平 ",L" pts    Flatten ")+
        to_wstring(draft.size()-g.first)+txt(L" 点    全线 ",L" pts    All ")+to_wstring(draft.size())+txt(L" 点",L" pts"));
}
static void pointValue(const wstring& value){
    settingPoint=true;show(24,value);settingPoint=false;
}
static void pointReadout(){
    const auto& p=table.points[point];
    show(23,to_wstring(p.uv/1000)+L" mV    "+to_wstring((p.khz-p.delta+draft[point])/1000)+L" MHz");
}
static void updatePoint(){
    invalidPoint=false;typing=false;
    show(31,linked?txt(L"四点联动 ✓",L"Group ✓"):txt(L"单点模式",L"Single"));
    show(25,linked?txt(L"重置本组",L"Reset group"):txt(L"重置选点",L"Reset point"));
    EnableWindow(controls[31],g_curveMode && table.grouped());
    UiSelected(controls[31],linked);
    if(point>=draft.size()){show(23,L"—");pointValue(L"");return;}
    pointReadout();pointValue(to_wstring(draft[point]/1000));curveHelp();
}
static void loadCurve(){
    identity=live.identity;
    if(live.needsPicker())table={};else Curve::read(table);
    linked=table.grouped();
    if(hasCurve() && ownerId==identity && table.editable && table.sameShape(original)){
        if(table.control==original.control){original={};last={};uncertain={};ownerId.clear();}
        else if(table.control==uncertain.control || table.control==last.control){last=table;uncertain={};}
    }
    draft=table.offsets();undoStack.clear();redoStack.clear();
    point=draft.empty()?0:(std::min)(size_t(80),draft.size()-1);
    updatePoint();
}
static void hint(){
    if(page==1){
        if(invalidPoint)status(txt(L"请修正偏移值，或重置选区。无效输入无法应用。",L"Correct the offset or reset the selection before applying."));
        else if(!g_curveMode && !draft.empty())status(Curve::conflicts()?
            txt(L"先到频率偏移页恢复已应用的核心或高级偏移，再开启曲线模式。",L"Restore applied core or advanced offsets before enabling curve mode."):
            txt(L"当前只读。开启曲线模式可编辑电压点，同时锁定核心和高级偏移。",L"Read only. Enable curve mode to edit points and lock core and advanced offsets."));
        else if(draft.empty())status(txt(L"无法读取有效的 RTX 曲线。",L"No validated RTX curve available."));
        else if(!identityOK())status(txt(L"检测到外部曲线更改，已停止写入。",L"Curve changed externally. Writes stopped."));
        else{
            auto g=linked?table.group(point):Curve::Group{point,point+1};
            auto range=to_wstring(table.points[g.first].uv/1000)+L"–"+to_wstring(table.points[g.end-1].uv/1000)+L" mV";
            auto counts=range+L"   ·   "+to_wstring(g.end-g.first)+txt(L" 点    ·    ",L" pts    ·    ");
            status(counts+(!table.editable?txt(L"此设备仅可预览。",L"Preview only on this device."):
                draft!=table.offsets()?txt(L"草稿已更新，确认后写入。Ctrl + Z 撤销，Ctrl + Y 重做。",L"Draft changed. Ctrl + Z to undo, Ctrl + Y to redo."):
                txt(L"输入偏移或拖动绿线即更新草稿。Shift 微调，← → 选点。",L"Drag the green line, Shift for fine steps. Arrows select points.")));
        }
    }else if(page==0)status(txt(L"载入只更新草稿。检查调节模式后，点击右上角「应用全部」。",L"Loading only updates drafts. Check the mode, then use Apply all."));
    else if(Monitor::mode==5)status(txt(L"显示上次读取的配置    ·    不包含待应用草稿    ·    点击「刷新」更新",L"Last settings read, excluding drafts. Use Refresh to update."));
    else status(Monitor::mode==4?txt(L"—  暂无读数     ·     配置与请求仅供对照     ·     TPP 为平台预算     ·     帧率需启动 RTSS",L"— unavailable   /   Settings and requests are references   /   TPP is a budget   /   FPS requires RTSS"):
        txt(L"最近 120 个样本    ·    CSV 最多 3600 条    ·    缺失读数留空    ·    帧率需启动 RTSS",L"Last 120 samples   /   CSV up to 3600   /   Gaps indicate missing readings   /   FPS requires RTSS"));
}
static void modeLabels(){
    if(g_curveToggle){
        SetWindowTextW(g_curveToggle,g_curveMode?txt(L"曲线模式   ·   开",L"Curve mode   ON"):txt(L"曲线模式   ·   关",L"Curve mode   OFF"));
        UiSelected(g_curveToggle,g_curveMode);
    }
    SetWindowTextW(g_curveLink,txt(L"编辑 GPU 曲线",L"Edit GPU curve"));
    SetWindowTextW(g_advHelp,g_curveMode?txt(L"曲线模式已锁定核心和高级项。显存偏移可以单独应用。",L"Curve mode locks core and advanced settings. VRAM stays independent."):
        txt(L"显示设备支持的高级项。应用前可核对本页所有改动。",L"Review supported advanced settings together with offsets."));
}
static void switchMode(){
    if(g_legacyMode || confirming || dragging)return;
    if(g_restoreOffsets || (!g_curveMode && (draft.empty() || !identityOK() || Curve::conflicts())) || (g_curveMode && hasCurve())){
        MessageBoxW(owner,hasCurve()?txt(L"请在编辑器中恢复原曲线、保存并应用，然后再关闭曲线模式。",L"Save and apply the original curve before switching off."):
            Curve::conflicts() || g_restoreOffsets?txt(L"请先恢复已应用的偏移并点击「应用全部」。",L"Reset offsets and use Apply all first."):
            txt(L"请先刷新并核对设备的曲线支持。",L"Refresh and check curve support first."),L"Unified Tuner",MB_ICONINFORMATION);
        return;
    }
    // Park edited offsets only. Never restore an old hardware readback as a new draft.
    static wstring parked[6],gpu;
    static bool dirty[6]{};
    if(!g_curveMode){
        gpu=live.identity;
        const OffsetPlan plan;
        for(int i=0;i<6;i++)if(i!=1){
            dirty[i]=plan.dirty[i];
            if(dirty[i])parked[i]=input(g_tuneEdit[i]);
        }
    }
    const auto memory=input(g_tuneEdit[1]);
    g_curveMode=!g_curveMode;
    if(invalidPoint)updatePoint();
    UpdateTuningControls();
    if(OffsetEditable(1))SetWindowTextW(g_tuneEdit[1],memory.c_str());
    if(!g_curveMode && gpu==live.identity)for(int i=0;i<6;i++)
        if(i!=1 && dirty[i] && OffsetEditable(i))SetWindowTextW(g_tuneEdit[i],parked[i].c_str());
    modeLabels();UpdateTuningSummary();TuningFeedback();hint();
}
static bool storeProfile(const Profile& p){
    const auto name=L"Slot"+to_wstring(slot);
    if(RegSetKeyValueW(HKEY_CURRENT_USER,profileKey,name.c_str(),REG_BINARY,&p,sizeof(p))!=ERROR_SUCCESS)return false;
    readSlot();
    return slotFound && !memcmp(&preview,&p,sizeof(p));
}
static void saveOrLoad(bool save,bool (*store)(const Profile&)=storeProfile){
    Profile p{};
    if(profileBlock() || confirming || (save && invalidPoint))return;
    auto valid=[&](){
        auto in=[](NvapiTuneRange r,long v){return !r.Supported?v==0:v>=r.Min && v<=r.Max;};
        return p.watts>=Pcf::floorW*1000 && p.watts<=250000 && p.watts%100==0 && Pcf::LimitsOption{p.minutes,p.celsius}.valid() &&
            in(g_tuner.CoreMHz,p.core) && in(g_tuner.MemoryMHz,p.mem);
    };
    if(save){
        Pcf::LimitsOption limits{};
        if((!g_direct && !PowerView::readGuards(limits)) ||
           (g_tuner.CoreMHz.Supported && !ReadEditLong(g_tuneEdit[0],p.core)) ||
           (g_tuner.MemoryMHz.Supported && !ReadEditLong(g_tuneEdit[1],p.mem))){
            status(txt(L"请检查回退条件和偏移输入。",L"Check guard settings and offsets."));return;
        }
        p.watts=PowerView::targetMw(g_direct?g_nvEdit:g_wEdit);p.minutes=limits.minutes;p.celsius=limits.celsius;
        if(g_direct && (!live.hasNvmlRange() || !live.requestKnown() || p.watts<live.minMw ||
            p.watts>live.maxMw || p.watts>live.nvmlCeilingMw())){
            status(txt(L"NVML 请求不可用或超出当前范围。",L"NVML unavailable or outside range."));return;
        }
        if(!valid()){status(txt(L"设置越界。",L"Invalid settings."));return;}
        p.format=(g_curveMode?2u:3u)+(g_direct?2u:0u);wcscpy_s(p.key,identity.c_str());
        p.count=unsigned(draft.size());
        for(size_t i=0;i<draft.size();i++){p.uv[i]=table.points[i].uv;p.offset[i]=draft[i];}
        status(store(p)?txt(L"已保存当前草稿，运行设置未改变。",L"Draft saved. Live settings unchanged."):
            txt(L"保存或回读方案失败，请检查当前用户的写入权限。",L"Could not save or verify this slot."));
        return;
    }else{
        p=preview;
        if(slotFound && identity==p.key && p.count==draft.size() && valid()){
            auto nv=std::find(PowerView::options.begin(),PowerView::options.end(),PowerView::direct);
            if(p.nvml() && (PowerView::busy() || nv==PowerView::options.end() || !live.hasNvmlRange() ||
                !live.requestKnown() || p.minutes || p.celsius || p.watts<live.minMw || p.watts>live.maxMw ||
                p.watts>live.nvmlCeilingMw() || (PowerView::session.pending() &&
                PowerView::session.original.path!=UserPower::Path::NVML))){
                status(txt(L"NVML 方案与当前设备范围或会话不兼容。",L"NVML profile incompatible with current limits or session."));return;
            }
            auto next=draft;
            for(unsigned i=0;i<p.count;i++){
                if(table.points[i].uv!=p.uv[i]){status(L"V/F mismatch");return;}
                next[i]=p.offset[i];
            }
            if(!next.empty() && !table.accepts(next)){status(L"V/F range");return;}
            if(p.format!=1 && p.curve()!=g_curveMode){
                if(hasCurve() || Curve::conflicts() || g_restoreOffsets || next.empty()){
                    status(txt(L"请先恢复已应用的调节，核对模式后再载入。",L"Restore active tuning and check the mode first."));return;
                }
                switchMode();
                if(p.curve()!=g_curveMode)return;
            }
            draft.swap(next);checkpoint(next);updatePoint();
            if(p.nvml()){
                SendMessageW(g_combo,CB_SETCURSEL,WPARAM(nv-PowerView::options.begin()),0);
                SetWindowTextW(g_nvEdit,PowerView::digits(p.watts).c_str());
                PowerView::selection();
            }else if(Pcf::supported(live)){
                if(!PowerView::busy())SetWindowTextW(g_platformEdit,L"315");
                SetWindowTextW(g_wEdit,PowerView::digits(p.watts).c_str());
                SetEditLong(g_guardEdit[0],p.minutes);SetEditLong(g_guardEdit[1],p.celsius);
                if(!PowerView::options.empty() && PowerView::options.front()==PowerView::custom){
                    SendMessageW(g_combo,CB_SETCURSEL,0,0);PowerView::selection();
                }
            }
            if(OffsetEditable(0))SetEditLong(g_tuneEdit[0],p.core);
            if(g_tuner.MemoryMHz.Supported)SetEditLong(g_tuneEdit[1],p.mem);
            TuningFeedback();UpdateApplyAll();
            if(p.nvml())status(txt(L"NVML 草稿已载入，未写入显卡。",L"NVML draft loaded. No hardware changes."));
            else if(PowerView::deferredPcf())status(txt(L"已载入草稿，当前功耗不变。要切换功耗，请恢复默认后重新载入方案。",L"Draft loaded. To change power, restore defaults and reload the slot."));
            else if(PowerView::session.pending())status(txt(L"已载入草稿，当前功耗方式不变。PCF 设置仅供下次选择。",L"Draft loaded. Current power method unchanged. PCF values are staged."));
            else status(g_curveMode?txt(L"已载入曲线及其他草稿，跳过锁定的核心偏移。",L"Draft loaded. Locked core offset skipped."):
                txt(L"仅载入草稿。应用曲线需先开启曲线模式。",L"Draft loaded. Enable curve mode to apply the curve."));return;
        }
    }
    status(txt(L"配置为空、设备不匹配或数据无效。",L"Empty slot, incompatible GPU or invalid profile."));
}
static bool writeCurve(wstring& err){
    if(!g_curveMode || g_popup || !confirming || invalidPoint || !identityOK())return false;
    const auto next=draft;
    Curve::Table now;
    if(!Curve::apply(table,next,err,now)){
        if(!now.points.empty()){
            if(!hasCurve()){original=table;ownerId=identity;}
            uncertain=std::move(now);
        }
        return false;
    }
    if(!hasCurve()){original=table;ownerId=identity;}
    table=last=std::move(now);draft=table.offsets();undoStack.clear();redoStack.clear();
    if(draft==original.offsets()){original={};last={};ownerId.clear();}
    updatePoint();return true;
}
static void csv(bool vf=false){
    wchar_t path[MAX_PATH]=L"UnifiedTuner.csv";
    if(vf)wcscpy_s(path,L"UnifiedTuner-VF.csv");
    OPENFILENAMEW dialog{sizeof(OPENFILENAMEW)};
    dialog.hwndOwner=win;dialog.lpstrFile=path;dialog.nMaxFile=MAX_PATH;
    dialog.lpstrFilter=L"CSV\0*.csv\0";dialog.lpstrDefExt=L"csv";
    dialog.Flags=OFN_PATHMUSTEXIST|OFN_OVERWRITEPROMPT|OFN_NOCHANGEDIR;
    if(!GetSaveFileNameW(&dialog))return;
    std::ofstream f(path);
    if(vf){
        f<<"index,group,start,end,voltage_uV,live_kHz,offset_kHz,draft_offset_kHz,preview_kHz\n";
        size_t id=0;
        for(size_t i=0;i<draft.size();++i){
            auto p=table.points[i];auto g=table.grouped()?table.group(i):Curve::Group{i,i+1};
            if(g.first==i)++id;
            f<<i<<','<<id<<','<<g.first<<','<<g.end-1<<','<<p.uv<<','<<p.khz<<','<<p.delta<<','<<draft[i]<<','<<p.khz-p.delta+draft[i]<<'\n';
        }
        f.close();status(f?txt(L"曲线已导出。",L"Curve exported."):L"CSV error");return;
    }
    f<<"elapsed_ms,draw_mW,enforced_mW,request_mW,pcf_mW,f7_mW,platform_mW,temp_C,use_pct,core_MHz,memory_MHz,fan_pct,goal_mW,fps,frametime_us,cpu_package_mW,cpu_use_pct,cpu_os_MHz,cpu_temp_C,pl1_W,pl2_W,cpu_thermal,cpu_power_limit,cpu_edp,cpu_throttle_pct,cpu_gpu_est_mW,pl1_request_W,pl2_request_W,pl4_request_W,iccmax_request_A\n";
    for(const auto& s:history){
        f<<s.ms-history.front().ms;
        for(auto n:{s.watts,s.cap,s.request,s.pcf,s.f7,s.total,s.temp,s.busyPct,s.core,s.mem,s.fan,s.goal,s.fps,s.frameUs,s.cpu.package,s.cpu.usage,s.cpu.mhz,s.cpu.temp,s.cpu.pl1,s.cpu.pl2,s.cpu.thermal,s.cpu.power,s.cpu.edp,s.cpu.throttle,s.cpu.sum(s.watts),s.asked1,s.asked2,s.asked4,s.askedIcc}){
            f<<',';if(n!=NA)f<<n;
        }
        f<<"\n";
    }
    f.close();status(f?txt(L"已导出 CSV。",L"CSV exported."):L"CSV error");
}
static void record(){
    if(g_legacyMode && !win)return;
    if(g_legacyMode){clearOsd();show(55,L"RTSS   OFF");if(hud){DestroyWindow(hud);hud=nullptr;}ShowWindow(win,SW_HIDE);return;}
    auto r=live;
    if(IsIconic(GetParent(g_nav[0])) && !busy())UserPower::Sample(r);
    UserPower::SampleClocks(r);
    if(historyId!=r.identity){history.clear();historyId=r.identity;}
    Rtss::Rate rate;
    if(osd){
        char line[256]{};
        if(r.draw!=NA && r.temperature!=NA && r.graphicsMHz!=NA && r.memoryMHz!=NA && r.utilization<=100)
            sprintf_s(line,"Unified Tuner   GPU %u MHz   VRAM %u MHz   %u C   %u%%   %.1f W",
                      r.graphicsMHz,r.memoryMHz,r.temperature,r.utilization,r.draw/1000.);
        else strcpy_s(line,"Unified Tuner   N/A");
        bool ok=Rtss::update(line,rate);
        show(55,ok?L"RTSS   ON":L"RTSS   …");
    }
    const auto now=GetTickCount64();
    if(!history.empty() && now-history.back().ms<500)history.pop_back();
    history.push_back({now,r.draw,r.enforced,r.request,guard.pcf,guard.f7,guard.total,
        r.temperature,r.utilization,r.graphicsMHz,r.memoryMHz,r.fanPct,guard.state==Pcf::Active?guard.target():NA,rate.fps,rate.us,Cpu::live,
        CpuUi::submitted?CpuUi::last.sustained:NA,CpuUi::submitted?CpuUi::last.burst:NA,
        CpuUi::submitted && CpuUi::last.peak?CpuUi::last.peak:NA,CpuUi::submitted?CpuUi::last.amps:NA});
    if(history.size()>3600)history.pop_front();
    if(!win)return;
    auto line=L"CPU  "+CpuUi::watts(Cpu::live.package)+L"    GPU  "+num(r.graphicsMHz,L" MHz")+L"      VRAM  "+num(r.memoryMHz,L" MHz")+L"      "+
        num(r.utilization,L"%")+L"      "+num(r.temperature,L" °C")+L"      "+UiWatts(r.draw)+L"      FAN  "+num(r.fanPct,L"%");
    if(hud)SetWindowTextW(hud,line.c_str());
    const wchar_t* titles[]={txt(L"核心频率",L"GPU clock"),txt(L"显存频率",L"VRAM"),txt(L"利用率",L"Usage"),
        txt(L"温度",L"Temp"),txt(L"实际功耗",L"GPU draw"),txt(L"执行上限",L"Active limit")};
    wstring values[]={num(r.graphicsMHz,L" MHz"),num(r.memoryMHz,L" MHz"),num(r.utilization,L"%"),
        num(r.temperature,L" °C"),UiWatts(r.draw),UiWatts(r.enforced)};
    for(int i=0;i<6;i++){
        show(60+i,titles[i]);show(66+i,values[i]);
    }

    if(page==0 && guard.state==Pcf::Active && guard.platformTarget)
        show(6,PowerView::status()+L"   /   GPU "+PowerView::digits(guard.target())+txt(L" W  ·  整机试验不写入方案",L" W  ·  TPP not saved in profiles"));
    else if(page==0 && guard.state==Pcf::Active)
        show(6,txt(L"生效中    /    ",L"Active    /    ")+PowerView::digits(guard.target())+L" W     ·     "+
            PowerView::activeGuards()+txt(L"     ·     载入只更新草稿",L"     ·     Load edits drafts only"));
    else if(page==0)show(6,txt(L"本机方案    /    PCF 或 NVML、核心与显存偏移、GPU 曲线。整机试验不保存。",L"Local profiles   /   PCF or NVML, core, VRAM and V/F. TPP excluded."));
    else if(page==1)curveHelp();
    else InvalidateRect(win,nullptr,FALSE);
}
static void toggleHud(){
    if(hud){DestroyWindow(hud);hud=nullptr;show(54,txt(L"开启桌面悬浮窗",L"Show desktop overlay"));return;}
    RECT area{};SystemParametersInfoW(SPI_GETWORKAREA,0,&area,0);
    hud=CreateWindowExW(WS_EX_NOACTIVATE|WS_EX_TOPMOST|WS_EX_TOOLWINDOW|WS_EX_TRANSPARENT|WS_EX_LAYERED,
        L"STATIC",L"",WS_POPUP|SS_CENTER|SS_CENTERIMAGE,area.right-UiScale(755),area.top+UiScale(12),
        UiScale(739),UiScale(30),nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    if(hud){SetLayeredWindowAttributes(hud,0,226,LWA_ALPHA);UiFont(hud,g_uiCaptionFont);ShowWindow(hud,SW_SHOWNOACTIVATE);show(54,txt(L"关闭桌面悬浮窗",L"Hide desktop overlay"));record();}
}
static void draw(HDC dc){
    RECT rc{};GetClientRect(win,&rc);
    FillRect(dc,&rc,g_uiCard);
    const int saved=SaveDC(dc);
    SetBkMode(dc,TRANSPARENT);
    if(page==2){Monitor::paint(dc);RestoreDC(dc,saved);return;}
    SetWindowOrgEx(dc,0,UiScale(55),nullptr);
    auto font=SelectObject(dc,g_uiCaptionFont);
    auto line=[&](int x,int y,int a,int b,COLORREF color,int width=1){
        HPEN pen=CreatePen(PS_SOLID,UiScale(width),color);
        auto old=SelectObject(dc,pen);MoveToEx(dc,UiScale(x),UiScale(y),nullptr);
        LineTo(dc,UiScale(a),UiScale(b));SelectObject(dc,old);DeleteObject(pen);
    };
    auto text=[&](int x,int y,const wstring& s,COLORREF color){
        SetTextColor(dc,color);TextOutW(dc,UiScale(x),UiScale(y),s.c_str(),int(s.size()));
    };

    for(int i=1;i<=5;i++)line(10+127*i,62,10+127*i,100,kUiBorderSoft);
    line(20,135,780,135,kUiBorderSoft);
    line(20,479,780,479,kUiBorderSoft);
    if(page==0){
        const bool match=slotFound && identity==preview.key && draft.size()==preview.count;
        const auto label=txt(L"方案 ",L"Slot ")+to_wstring(slot)+(slotFound && preview.curve()?txt(L"  ·  曲线",L"  ·  Curve"):
            slotFound && (preview.format==3 || preview.format==5)?txt(L"  ·  偏移",L"  ·  Offsets"):L"");
        text(22,155,txt(L"保存内容",L"Settings"),kUiTextMuted);
        text(252,155,txt(L"当前草稿",L"Current draft"),kUiAccent);
        text(528,155,label+(match?L"":slotFound?txt(L"   ·   不匹配",L"   ·   Mismatch"):txt(L"   ·   空",L"   ·   Empty")),kUiText);
        auto row=[&](int i,const wchar_t* title,const wstring& now,const wstring& saved){
            int y=201+i*44;
            line(22,y-11,778,y-11,kUiBorderSoft);
            text(22,y,title,kUiTextDim);text(252,y,now,kUiText);text(528,y,match?saved:L"—",kUiTextDim);
        };
        auto guardText=[](unsigned m,unsigned t){
            return (m?to_wstring(m)+L" min":txt(L"关闭",L"Off"))+wstring(L"   /   ")+(t?to_wstring(t)+L" °C":txt(L"关闭",L"Off"));
        };
        auto target=PowerView::targetMw(g_direct?g_nvEdit:g_wEdit);
        Pcf::LimitsOption limits{};
        const bool pcf=Pcf::supported(live);
        auto labelPower=[&](bool nv,unsigned mw)->wstring{
            if(!mw || (!nv && !pcf))return L"—";
            return (nv?L"NVML  ":L"PCF  ")+UiWatts(mw);
        };
        row(0,txt(L"GPU 上限",L"GPU limit"),labelPower(g_direct,target),labelPower(preview.nvml(),preview.watts));
        row(1,txt(L"定时 / 温度回退",L"Time / temperature"),!g_direct && pcf && PowerView::readGuards(limits)?guardText(limits.minutes,limits.celsius):L"—",!preview.nvml() && pcf?guardText(preview.minutes,preview.celsius):L"—");
        for(int i=0;i<2;i++){
            LONG value{};const bool enabled=IsWindowEnabled(g_tuneEdit[i]);
            row(2+i,i?txt(L"显存偏移",L"VRAM offset"):txt(L"核心偏移",L"Core offset"),
                enabled && ReadEditLong(g_tuneEdit[i],value)?to_wstring(value)+L" MHz":L"—",
                enabled?to_wstring(i?preview.mem:preview.core)+L" MHz":L"—");
        }
        unsigned diff=0;
        if(match)for(size_t i=0;i<draft.size();++i)if(preview.offset[i]!=draft[i])++diff;
        row(4,txt(L"GPU 曲线",L"GPU curve"),to_wstring(draft.size())+txt(L" 个电压点",L" points"),
            diff?to_wstring(diff)+txt(L" 个点不同",L" different points"):txt(L"与草稿相同",L"Same as draft"));
        line(22,411,778,411,kUiBorderSoft);
    }else{
        constexpr int ceiling=5000;
        for(int i=0;i<=5;i++){
            const int y=355-i*40;
            line(69,y,765,y,kUiBorderSoft);text(21,y-9,to_wstring(ceiling*i/5),kUiTextMuted);
        }
        if(page==1 && !draft.empty()){
            const int begin=table.points.front().uv,end=table.points.back().uv;
            auto x=[&](size_t i){return 69+MulDiv(table.points[i].uv-begin,696,end-begin);};
            auto y=[&](size_t i,bool edit){
                auto p=table.points[i];return 355-MulDiv(p.khz+(edit?draft[i]-p.delta:0),200,5000000);
            };
            const auto g=linked?table.group(point):Curve::Group{point,point+1};
            if(table.grouped())for(size_t a=0;a<draft.size();){
                if(a)line(x(a)-4,155,x(a)-4,355,RGB(29,42,57));
                a=table.group(a).end;
            }
            RECT band{UiScale(x(g.first)-3),UiScale(155),UiScale(x(g.end-1)+4),UiScale(355)};
            HBRUSH shade=CreateSolidBrush(RGB(53,65,56));FillRect(dc,&band,shade);DeleteObject(shade);
            for(int j=0;j<=4;j++)text(65+j*170,360,to_wstring((begin+j*(end-begin)/4)/1000),kUiTextMuted);
            text(20,360,L"mV",kUiTextMuted);
            for(size_t j=0;j<draft.size();++j)
                line(x(j)-1,y(j,true),x(j)+2,y(j,true),j>=g.first && j<g.end?kUiWarning:kUiAccent,3);
            for(bool edit:{false,true})
                for(size_t i=1;i<draft.size();i++)line(x(i-1),y(i-1,edit),x(i),y(i,edit),edit?kUiAccent:kUiTextMuted,edit?2:1);
            line(x(point),150,x(point),355,kUiWarning);
            for(size_t j=g.first;j<g.end;j++){
                line(x(j)-2,y(j,true),x(j)+3,y(j,true),kUiWarning,4);
                if(g.end-g.first<=4){
                    int start=x(point)>410?84:426;
                    const auto p=table.points[j];
                    const int left=start+int(j-g.first)*84;
                    RECT tile{UiScale(left),UiScale(166),UiScale(left+80),UiScale(210)};
                    FillRect(dc,&tile,g_uiCard);
                    text(left+5,168,to_wstring(p.uv/1000)+L" mV",j==point?kUiWarning:kUiTextDim);
                    text(left+5,188,to_wstring((p.khz-p.delta+draft[j])/1000)+L" MHz",j==point?kUiWarning:kUiText);
                }
            }
            auto xx=x(point),yy=y(point,true);
            line(xx-4,yy,xx+5,yy,kUiWarning,6);
        }
    }
    if(page==0)text(21,498,txt(L"方案",L"Slot"),kUiTextDim);
    if(page==1)text(22,497,txt(L"保存只更新草稿，返回主窗口后点击「应用全部」",L"Save draft, then use Apply all in the main window."),kUiAccent);
    SelectObject(dc,font);
    RestoreDC(dc,saved);
}
static void selectPage(unsigned n){
    page=n;
    for(int id=60;id<=71;++id)ShowWindow(controls[id],page==2?SW_HIDE:SW_SHOWNA);
    ShowWindow(controls[6],page==2?SW_HIDE:SW_SHOWNA);
    if(page==2)Monitor::select(Monitor::mode);
    if(page==0)readSlot();
    for(int i=10;i<60;i++){
        if(!controls[i])continue;
        const unsigned group=i>=50?2:i>=40 || i<20?0:1;
        ShowWindow(controls[i],group==page?SW_SHOW:SW_HIDE);
    }
    hint();InvalidateRect(win,nullptr,FALSE);
}
static void actions(){
    const auto block=profileBlock();
    const bool safe=!block;
    const bool edited=draft!=table.offsets();
    const bool editing=g_curveMode && !draft.empty();
    EnableWindow(controls[35],hasCurve() && identityOK());
    EnableWindow(controls[28],!invalidPoint);
    EnableWindow(controls[29],TRUE);
    EnableWindow(controls[46],safe && !invalidPoint);
    EnableWindow(controls[47],safe && slotFound && identity==preview.key && draft.size()==preview.count);
    static bool profilesLocked=false;
    if(page==0 && profilesLocked && safe)hint();
    profilesLocked=!safe;
    if(page==0 && invalidPoint)status(txt(L"请先在 GPU 曲线页修正无效输入，再保存方案。",L"Correct the invalid curve offset before saving."));
    if(page==0 && block)status(block);
    EnableWindow(controls[20],point>0);EnableWindow(controls[21],point+1<draft.size());
    for(int id:{24,25,26,27})EnableWindow(controls[id],editing && (id<26 || !invalidPoint));
    EnableWindow(controls[31],editing && table.grouped());
    EnableWindow(controls[32],!draft.empty());
    EnableWindow(controls[30],editing && (edited || invalidPoint));
    EnableWindow(controls[33],editing && !undoStack.empty());EnableWindow(controls[34],editing && !redoStack.empty());
    if(g_page>=3 && g_page<=4)EnableWindow(g_refresh,!busy());
}
static void create(){
    auto add=[](int id,int x,int y,int w,const wchar_t* s,int type=0,int h=31){
        const wchar_t* cls=type==1?L"EDIT":type==2?L"STATIC":type==3?TRACKBAR_CLASSW:L"BUTTON";
        DWORD style=WS_VISIBLE|WS_CHILD|WS_TABSTOP;
        if(type==1)style|=ES_CENTER|ES_AUTOHSCROLL;
        if(type==2)style=(style&~WS_TABSTOP)|SS_CENTERIMAGE|SS_ENDELLIPSIS;
        if(type==3)style|=TBS_NOTICKS;
        HWND c=CreateWindowExW(0,cls,s,style,0,0,0,0,win,(HMENU)(INT_PTR)id,GetModuleHandleW(nullptr),nullptr);
        controls[id]=c;UiPlace(c,x,y-55,w,h);UiFont(c,type==2?g_uiCaptionFont:g_uiFont);
        if(!type)UiAttachButton(c);
        if(type==1)SendMessageW(c,EM_SETLIMITTEXT,8,0);
        if(type==3)SetWindowTheme(c,L"DarkMode_Explorer",nullptr);
    };
    for(int i=0;i<6;i++){
        add(60+i,22+i*127,59,125,L"",2,19);
        add(66+i,22+i*127,79,125,L"",2,24);
        UiFont(controls[66+i],g_uiStateFont);
    }
    add(6,22,108,756,L"",2,21);
    add(9,22,540,756,L"",2,25);
    add(10,22,429,236,txt(L"编辑功耗",L"Edit power"));
    add(11,280,429,236,txt(L"编辑频率偏移",L"Edit offsets"));
    add(12,538,429,240,txt(L"查看实时监控",L"Open monitor"));
    add(20,21,393,46,L"‹");add(21,74,393,46,L"›");
    add(23,130,393,210,L"",2);add(24,345,398,80,L"",1,23);add(22,432,393,82,txt(L"偏移 MHz",L"Offset MHz"),2);
    add(25,515,393,126,txt(L"修改选点",L"Set point"));add(26,651,393,127,txt(L"全线同偏移",L"All offsets"));
    add(35,21,436,154,txt(L"恢复原曲线",L"Original curve"));
    add(31,185,436,128,txt(L"四点联动",L"Group"));
    add(27,323,436,125,txt(L"向右拉平",L"Flatten right"));
    add(33,458,436,83,txt(L"撤销",L"Undo"));add(34,551,436,83,txt(L"重做",L"Redo"));
    add(32,644,436,134,L"V/F CSV");
    add(30,406,492,116,txt(L"重置草稿",L"Reset draft"));
    add(29,532,492,116,txt(L"取消",L"Cancel"));
    add(28,658,492,120,txt(L"保存",L"Save"));
    modeLabels();
    for(int i=1;i<=5;i++)add(40+i,83+(i-1)*43,492,37,L"");
    add(46,395,492,180,txt(L"保存到所选方案",L"Save to slot"));add(47,590,492,188,txt(L"载入为草稿",L"Load as draft"));
    for(int i=0;i<4;++i)add(Monitor::firstButton+i,12+i*124,65,116,Monitor::title(i));
    add(Monitor::detailsButton,516,65,132,Monitor::title(4));
    add(Monitor::snapshotButton,656,65,132,Monitor::title(5));
    add(52,12,507,172,txt(L"导出 CSV",L"Export CSV"));add(53,194,507,160,txt(L"清空历史",L"Clear history"));
    add(55,364,507,120,L"RTSS   OFF");
    add(54,494,507,294,txt(L"开启桌面悬浮窗",L"Show desktop overlay"));
    changeSlot(slot);
}


struct EditorBackup {
    std::vector<int> values;
    std::deque<std::vector<int>> undo,redo;
    size_t selected{};
    bool grouped{};
} backup;
static void closeEditor(bool save){
    if(!g_popup || (save && invalidPoint))return;
    if(dragging)ReleaseCapture();
    if(!save){
        draft=std::move(backup.values);undoStack=std::move(backup.undo);redoStack=std::move(backup.redo);
        point=backup.selected;linked=backup.grouped;
    }
    backup={};updatePoint();
    HWND host=g_popup;
    ShowWindow(win,SW_HIDE);
    SetParent(win,owner);
    g_popup=nullptr;
    EnableWindow(owner,TRUE);DestroyWindow(host);
    UiLayout(owner);TuningFeedback();UpdateApplyAll();
    SetActiveWindow(owner);SetFocus(g_curveLink);
    InvalidateRect(owner,nullptr,TRUE);
}
static void discardCurve(){
    if(!win || g_popup)return;
    const auto before=draft;draft=table.offsets();checkpoint(before);updatePoint();
}
static LRESULT CALLBACK editorProc(HWND h,UINT msg,WPARAM wp,LPARAM lp){
    if(msg==WM_CLOSE){closeEditor(false);return 0;}
    if(msg==WM_COMMAND && LOWORD(wp)==IDCANCEL){closeEditor(false);return 0;}
    if(msg==WM_ERASEBKGND)return TRUE;
    return DefWindowProcW(h,msg,wp,lp);
}
static void openEditor(HWND h){
    if(g_popup || !g_curveMode || !win || confirming || g_legacyMode || h!=owner)return;
    WNDCLASSW wc{};wc.lpfnWndProc=editorProc;wc.hInstance=GetModuleHandleW(nullptr);
    wc.lpszClassName=L"UnifiedTunerCurve";wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);
    RegisterClassW(&wc);
    constexpr DWORD style=WS_POPUP|WS_CAPTION|WS_SYSMENU|WS_CLIPCHILDREN;
    RECT area{0,0,UiScale(800),UiScale(516)},parent{};
    AdjustWindowRectExForDpi(&area,style,FALSE,WS_EX_DLGMODALFRAME,GetDpiForWindow(h));
    GetWindowRect(h,&parent);
    const int w=area.right-area.left,height=area.bottom-area.top;
    g_popup=CreateWindowExW(WS_EX_DLGMODALFRAME,wc.lpszClassName,
        txt(L"GPU 曲线   /   编辑草稿",L"GPU curve   /   Edit draft"),style,
        (parent.left+parent.right-w)/2,(parent.top+parent.bottom-height)/2,w,height,h,nullptr,wc.hInstance,nullptr);
    if(!g_popup)return;
    if(!SetParent(win,g_popup)){DestroyWindow(g_popup);g_popup=nullptr;return;}
    backup={draft,undoStack,redoStack,point,linked};
    UiPlace(win,0,0,800,516);
    selectPage(1);updatePoint();record();actions();
    UiApplyWindowChrome(g_popup);EnableWindow(h,FALSE);
    ShowWindow(win,SW_SHOWNA);ShowWindow(g_popup,SW_SHOW);SetFocus(controls[24]);
}
static void command(int id){
    LONG n=0;
    if(id>=20 && id<40 && !g_popup)return;
    if(g_popup && (id<20 || id>=40))return;
    if(id==28 || id==29){closeEditor(id==28);return;}
    if(id>=10 && id<=12){Navigate(owner,id==12?3:id-10);return;}
    if(id>=41 && id<=45){changeSlot(id-40);hint();}
    if(id==46 || id==47){
        if(auto block=profileBlock()){status(block);return;}
        if(id==46){
            const auto name=L"Slot"+to_wstring(slot);
            DWORD bytes=0;
            if(RegGetValueW(HKEY_CURRENT_USER,L"Software\\UnifiedTuner\\Profiles",name.c_str(),RRF_RT_REG_BINARY,nullptr,nullptr,&bytes)==ERROR_SUCCESS &&
                MessageBoxW(win,(txt(L"覆盖已保存的草稿槽 ",L"Replace saved slot ")+to_wstring(slot)+L"?").c_str(),
                L"Unified Tuner",MB_OKCANCEL|MB_DEFBUTTON2|MB_ICONQUESTION)!=IDOK)return;
        }
        if(id==47 && MessageBoxW(win,txt(L"载入所选方案的模式和草稿？旧方案沿用当前模式。点击「应用全部」前不会写入设备。",
            L"Load this mode and its drafts? Older slots keep the current mode. Only Apply all writes to the device."),
            L"Unified Tuner",MB_OKCANCEL|MB_DEFBUTTON2|MB_ICONQUESTION)!=IDOK)return;
        saveOrLoad(id==46);
    }
    if(id==35 && hasCurve() && identityOK()){
        auto before=draft;draft=original.offsets();checkpoint(before);updatePoint();hint();
    }
    if(!draft.empty()){
        if(!g_curveMode && id>=25 && id<=34 && id!=32)return;
        if(id==31 && table.grouped()){linked=!linked;updatePoint();curveHelp();hint();}
        if(id==32)csv(true);
        if(id==20 && point>0){--point;updatePoint();hint();}
        if(id==21 && point+1<draft.size()){++point;updatePoint();hint();}
        if(id==33 || id==34){
            auto& from=id==33?undoStack:redoStack;
            auto& to=id==33?redoStack:undoStack;
            if(!from.empty()){
                to.push_back(draft);draft=std::move(from.back());from.pop_back();updatePoint();hint();
            }
        }
        if(id==25){
            const auto before=draft;
            auto g=linked?table.group(point):Curve::Group{point,point+1};
            for(size_t i=g.first;i<g.end;i++)draft[i]=table.points[i].delta;
            checkpoint(before);updatePoint();hint();
        }
        if(id==26 || id==27){
            const auto before=draft;
            if(ReadEditLong(controls[24],n) && n>=-1000 && n<=1000 && table.edit(draft,point,n*1000,id-25,linked)){
                checkpoint(before);updatePoint();hint();
            }else status(txt(L"调整超出范围，草稿未更改。",L"Outside range. Draft unchanged."));
        }
        if(id==30){auto before=draft;draft=table.offsets();checkpoint(before);updatePoint();hint();}

    }
    if(page==2 && ((id>=Monitor::firstButton && id<Monitor::firstButton+4) || id==Monitor::detailsButton || id==Monitor::snapshotButton)){
        Monitor::select(id==Monitor::detailsButton?4:id==Monitor::snapshotButton?5:id-Monitor::firstButton);hint();return;
    }
    if(id==52)csv();
    if(id==53 && !history.empty() && MessageBoxW(win,txt(L"清空本次监控历史？未导出的样本将丢失。",L"Clear history? Unsaved samples will be lost."),L"Unified Tuner",MB_OKCANCEL|MB_DEFBUTTON2|MB_ICONQUESTION)==IDOK){
        history.clear();Cpu::peak=0;hint();
    }
    if(id==54)toggleHud();
    if(id==55){
        if(osd){clearOsd();show(55,L"RTSS   OFF");hint();}
        else{osd=true;record();status(txt(L"需要 RTSS 2.16+ 共享内存。省略号表示尚未连接。",L"Requires RTSS shared memory v2.16+. Ellipsis means waiting."));}
    }
    actions();InvalidateRect(win,nullptr,FALSE);
}
// Typing adjusts the very same draft as dragging. One focus gesture = one undo entry.
static void editPoint(){
    if(settingPoint || !g_popup || !g_curveMode || page!=1 || point>=draft.size() || confirming)return;
    LONG n{};
    auto next=draft;
    invalidPoint=!ReadEditLong(controls[24],n) || n<-1000 || n>1000 || !table.edit(next,point,n*1000,0,linked);
    if(!invalidPoint && next!=draft){
        draft.swap(next);
        if(!typing)checkpoint(next);
        typing=true;pointReadout();
    }
    hint();curveHelp();actions();InvalidateRect(win,nullptr,FALSE);
}
static LRESULT CALLBACK proc(HWND h,UINT msg,WPARAM wp,LPARAM lp){
    switch(msg){
    case WM_CREATE:win=h;create();return 0;
    case WM_CLOSE:if(g_popup)closeEditor(false);else Navigate(owner,0);return 0;
    case WM_DESTROY:clearOsd();if(hud)DestroyWindow(hud);hud=nullptr;win=nullptr;g_panel=nullptr;return 0;
    case WM_COMMAND:{
        if(LOWORD(wp)==IDCANCEL && !lp){if(g_popup)closeEditor(false);else Navigate(owner,0);return 0;}
        if(!lp && LOWORD(wp)==IDOK)return 0;
        int id=LOWORD(wp);
        if(id==24 && HIWORD(wp)==EN_KILLFOCUS){typing=false;return 0;}
        if(id==24 && HIWORD(wp)==EN_CHANGE){editPoint();return 0;}
        if(HIWORD(wp)==BN_CLICKED && !PowerView::closing && !confirming && (g_popup || IsWindowEnabled(owner)))command(id);
        return 0;
    }
    case WM_LBUTTONDOWN:{
        int x=GET_X_LPARAM(lp),y=GET_Y_LPARAM(lp)+UiScale(55);
        if(g_popup && page==1 && !draft.empty() && x>=UiScale(66) && x<=UiScale(769) && y>=UiScale(149) && y<=UiScale(359)){
            const int uv=table.points.front().uv+MulDiv(x-UiScale(69),table.points.back().uv-table.points.front().uv,UiScale(696));
            SetFocus(h);point=0;
            for(size_t i=1;i<draft.size();++i)
                if(std::abs(table.points[i].uv-uv)<std::abs(table.points[point].uv-uv))point=i;
            if(!g_curveMode){updatePoint();actions();hint();InvalidateRect(h,nullptr,FALSE);return 0;}
            dragStart=GET_Y_LPARAM(lp);dragDelta=draft[point];dragBase=draft;
            SetCapture(h);dragging=true;updatePoint();hint();InvalidateRect(h,nullptr,FALSE);
        }return 0;
    }
    case WM_MOUSEMOVE:
        if(g_curveMode && dragging && (wp&MK_LBUTTON) && page==1 && point<draft.size()){
            const int gain=(wp&MK_SHIFT)?1:5;
            int delta=(std::clamp)(dragDelta+MulDiv(dragStart-GET_Y_LPARAM(lp),gain,UiScale(1))*1000,table.low,table.high);
            auto next=dragBase;
            if(table.edit(next,point,delta,0,linked)){
                draft.swap(next);updatePoint();actions();InvalidateRect(h,nullptr,FALSE);
            }
        }return 0;
    case WM_LBUTTONUP:if(dragging)ReleaseCapture();return 0;
    case WM_CAPTURECHANGED:
        if(dragging){dragging=false;checkpoint(dragBase);actions();hint();}
        return 0;
    case WM_DRAWITEM:UiDrawButton(reinterpret_cast<DRAWITEMSTRUCT*>(lp));return TRUE;
    case WM_CTLCOLOREDIT:case WM_CTLCOLORSTATIC:{
        auto dc=reinterpret_cast<HDC>(wp);bool edit=msg==WM_CTLCOLOREDIT;
        const int id=GetDlgCtrlID(reinterpret_cast<HWND>(lp));
        SetTextColor(dc,id==70?kUiAccent:id==71?kUiWarning:(id>=60 && id<=65)||id==6?kUiTextMuted:kUiText);
        SetBkColor(dc,edit?kUiCardInset:kUiCard);return reinterpret_cast<LRESULT>(edit?g_uiCardInset:g_uiCard);
    }
    
    case WM_PRINTCLIENT:draw(reinterpret_cast<HDC>(wp));return 0;
    case WM_PAINT:{
        PAINTSTRUCT p{};auto dc=BeginPaint(h,&p);
        RECT bounds{};GetClientRect(h,&bounds);
        HDC buffer=page==2?CreateCompatibleDC(dc):nullptr;
        HBITMAP image=buffer?CreateCompatibleBitmap(dc,bounds.right,bounds.bottom):nullptr;
        if(image){
            auto previous=SelectObject(buffer,image);draw(buffer);
            BitBlt(dc,0,0,bounds.right,bounds.bottom,buffer,0,0,SRCCOPY);
            SelectObject(buffer,previous);DeleteObject(image);
        }else draw(dc);
        if(buffer)DeleteDC(buffer);
        EndPaint(h,&p);return 0;
    }
    case WM_ERASEBKGND:return TRUE;
    }
    return DefWindowProcW(h,msg,wp,lp);
}
static bool ensure(HWND h){
    if(g_legacyMode)return false;
    if(!win){
        owner=h;
        WNDCLASSW wc{};wc.lpfnWndProc=proc;wc.hInstance=GetModuleHandleW(nullptr);wc.lpszClassName=L"UnifiedTunerStudio";
        wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);wc.hIcon=LoadIconW(wc.hInstance,MAKEINTRESOURCEW(101));
        RegisterClassW(&wc);
        g_panel=CreateWindowExW(WS_EX_CONTROLPARENT,wc.lpszClassName,L"Unified Tuner",WS_CHILD|WS_CLIPCHILDREN,
            0,0,UiScale(800),UiScale(516),h,nullptr,wc.hInstance,nullptr);
        if(!g_panel)return false;
        loadCurve();selectPage(page);
    }
    return true;
}
static void open(HWND h){
    if(!ensure(h))return;
    g_page=page==0?4:page+1;
    UiLayout(owner);record();actions();
}
static void reflow(){
    if(!win)return;
    // Only replace controls. Keep GPU snapshots, unsaved inputs, HUD and RTSS alive.
    const auto offset=input(controls[24]);const bool invalid=invalidPoint;
    if(dragging)ReleaseCapture();
    for(auto& h:controls)if(h){DestroyWindow(h);h=nullptr;}
    create();updatePoint();pointValue(offset);invalidPoint=invalid;
    if(hud){UiFont(hud,g_uiCaptionFont);show(54,txt(L"关闭桌面悬浮窗",L"Hide desktop overlay"));}
    selectPage(page);record();actions();UiLayout(owner);
}
static void tick(){
    record();if(win && IsWindowVisible(win))actions();
}
}
