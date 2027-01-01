#pragma once

// User mode has one write entry. The modal editor can only commit a local draft.
namespace Changes {
using Studio::txt;
using std::wstring;
using PowerView::live;
using PowerView::guard;
using UserPower::Path;
struct Plan {
    OffsetPlan offsets;
    Studio::TuningReview review;
    UserPower::Target target=PowerView::selected();
    Pcf::LimitsOption limits{};
    unsigned watts=0,points=0;
    bool legacy=g_legacyMode;
    bool deferred=!legacy && PowerView::deferredPcf();
    bool reset=g_restoreOffsets,pcf=false,power=false;
    wstring summary,blocked;
    bool tuning()const{return points || offsets.changed || reset;}
    bool pending()const{return tuning() || power || !offsets.valid;}
    bool ready()const{return pending() && blocked.empty();}
    Plan(){
        if(g_popup || PowerView::closing){blocked=L"Busy";return;}
        if(g_curveMode && Studio::draft.size()==Studio::table.points.size())
            for(size_t i=0;i<Studio::draft.size();++i)if(Studio::draft[i]!=Studio::table.points[i].delta)++points;
        if(legacy){
            power=g_legacyTargetSelected;
            if(power){
                const auto sel=static_cast<size_t>(SendMessageW(g_combo,CB_GETCURSEL,0,0));
                if(sel>=g_targets.size() || !g_legacyPowerReady)
                    blocked=txt(L"旧版驱动未就绪。",L"Legacy driver not ready.");
                else watts=g_targets[sel];
            }
        }else if(!PowerView::busy()){
            if(target==PowerView::custom){
                watts=PowerView::targetMw(g_wEdit);
                bool valid=PowerView::readGuards(limits);
                power=pcf=watts!=175000;
                if(!valid || !watts)blocked=txt(L"请检查功耗和回退条件。",L"Check the power and guard inputs.");
                else if(pcf && (PowerView::session.pending() || !Pcf::readyMw(live,watts) ||
                    (limits.celsius && live.temperature>=limits.celsius)))
                    blocked=txt(L"功耗未就绪，请检查基线、范围与回退条件。",L"Check power baseline, range and guards.");
            }else if(target.path!=Path::None){
                if(target==PowerView::direct)target.value=PowerView::directMw();
                power=!(target==live.current(target.path));
                if(power && !PowerView::session.allowed(live,target))
                    blocked=txt(L"功耗方式不可用或目标越界。",L"Power method or limit unavailable.");
            }
        }
        if(tuning()){
            if(auto reason=Studio::tuningBlock(live,guard,points!=0))blocked=reason;
            if(g_curveMode && Curve::conflicts())blocked=txt(L"偏移和曲线冲突，请核对。",L"Conflicting offsets and curve.");
            if(reset && (offsets.changed || !Curve::nativePending()))
                blocked=txt(L"请取消恢复或丢弃偏移草稿。",L"Cancel reset or discard offset edits.");
        }
        if(!offsets.valid)blocked=txt(L"请修正频率页的输入。",L"Correct invalid offset values.");
        if(guard.state==Pcf::Unverified || guard.state==Pcf::Checking || guard.state==Pcf::Returning)
            blocked=txt(L"等待功耗核验。",L"Waiting for power verification.");
        if(power && legacy)summary=watts==kXmgCoherent250Sentinel?L"XMG 250 W":watts?L"Nvpwr "+std::to_wstring(watts)+L" W":L"OEM";
        else if(power)summary=pcf?L"PCF   "+PowerView::digits(watts)+L" W":(target.path==Path::HP?L"HP   ":L"NVML   ")+PowerView::title(target);
        auto add=[&](const wstring& text){if(!summary.empty())summary+=L"    /    ";summary+=text;};
        if(points)add(txt(L"曲线 ",L"Curve ")+std::to_wstring(points)+txt(L" 点",L" pts"));
        if(offsets.changed)add(txt(L"偏移 ",L"Offsets ")+std::to_wstring(offsets.changed)+txt(L" 项",L""));
        if(reset)add(txt(L"恢复偏移",L"Reset offsets"));
    }
    wstring confirmText()const{
        wstring s=txt(L"确认应用以下更改？\n\n",L"Apply these changes?\n\n");
        if(points)s+=txt(L"GPU 曲线   ",L"GPU curve   ")+std::to_wstring(points)+txt(L" 个电压点\n",L" points\n");
        if(reset)s+=txt(L"恢复本次会话的初始偏移\n",L"Restore session offsets\n");
        s+=offsets.details;
        if(legacy && power){
            s+=txt(L"旧版驱动   ",L"Legacy driver   ")+summary+L"\n";
            if(watts==kXmgCoherent250Sentinel)s+=L"XMG v8   7 Core/NVPCF + 6 Entry13 + 6 Entry14\n";
            if(watts)s+=txt(L"实验性档位，可能超过原厂供电与散热设计。\n",L"Experimental target. It may exceed OEM electrical and thermal limits.\n");
        }else if(pcf){
            s+=L"PCF   175 W → "+PowerView::digits(watts)+L" W\n";
            if(limits.minutes)s+=std::to_wstring(limits.minutes)+L" min\n";
            if(limits.celsius)s+=std::to_wstring(limits.celsius)+L" °C\n";
            s+=txt(L"最小化后会话继续，退出时尝试恢复 175 W。系统或驱动故障可能导致恢复失败。\n",
                L"PCF stays active in the tray. Exit requests 175 W. A crash may prevent recovery.\n");
            if(watts>Pcf::manualTestAboveW*1000)s+=txt(L"此档仅供手动测试，持续负载未经验证。\n",L"Manual test only. Sustained load unverified.\n");
        }else if(power)s+=(target.path==Path::HP?L"HP   ":L"NVML   ")+PowerView::title(target)+
            txt(L"（不使用 PCF 保护）\n",L" (no PCF guard)\n");
        else s+=review.description();
        if(deferred)s+=txt(L"本次仅应用频率调整。功耗和回退条件草稿不生效，需先恢复再单独应用。\n",
            L"Only tuning will change. Release before applying staged power and recovery settings.\n");
        s+=txt(L"\n各项依次写入并核验，失败即停止，已完成的项目可能保留。超频或非原厂功耗可能导致黑屏、崩溃或硬件损伤。",
            L"\nChanges are verified in sequence. Earlier changes may remain on failure. Tuning can cause crashes or hardware damage.");
        return s;
    }
};
static bool combinedChecking=false;
static bool execute(const Plan& p,wstring& done,wstring& error){
    const auto& req=p.offsets.request;
    if(!p.ready() || !Studio::confirming || g_popup || g_legacyMode!=p.legacy)return false;
    const Plan current;
    if(!current.ready() || current.confirmText()!=p.confirmText() || current.review.mode!=p.review.mode ||
        current.review.before.identity!=p.review.before.identity || current.review.power.state!=p.review.power.state)return false;
    if(req.SetCore && Curve::nonUniform(Pcf::supported(live))){
        error=txt(L"检测到非均匀曲线，请使用曲线模式。",L"Use curve mode to preserve the existing custom curve.");return false;
    }
    if(p.tuning() && (!Studio::memoryCompatible() || !p.review.recheck(p.points!=0)))return false;
    if(p.points){
        if(!Studio::writeCurve(error))return false;
        done+=txt(L"曲线  ",L"Curve  ");
    }
    if(p.reset || p.offsets.changed){
        if(!Studio::memoryCompatible() || !p.review.recheck(false))return false;
        NvapiTunerState post{};
        bool ok=p.reset?ResetNvapiTuning(AllowSeparateMsvdd(),post,error):
            ApplyNvapiTuning(req,AllowSeparateMsvdd(),post,error);
        if(!ok)return false;
        g_tuner=post;g_restoreOffsets=false;UpdateTuningControls();
        if(Studio::win && !g_curveMode && (req.SetCore || p.reset) && Studio::draft==Studio::table.offsets())Studio::loadCurve();
        done+=txt(L"偏移  ",L"Offsets  ");
    }
    if(!p.power)return true;
    if(p.legacy){
        if(!g_legacyPowerReady)return false;
        const bool ok=ApplyDesired(p.watts);
        if(ok)g_legacyTargetSelected=false;
        else error=txt(L"旧版功耗请求失败，请检查诊断。",L"Legacy power request failed. Check diagnostics.");
        return ok;
    }
    if(PowerView::busy() || guard.state!=p.review.power.state || live.identity!=p.review.before.identity)return false;
    if(p.pcf){
        const auto now=UserPower::Probe();
        if(now.identity!=p.review.before.identity || !Pcf::readyMw(now,p.watts) || (p.limits.celsius && now.temperature>=p.limits.celsius))return false;
        Pcf::options=p.limits;
        if(!Pcf::startMw(now,p.watts)){error=txt(L"功耗会话启动失败。",L"PCF startup failed.");return false;}
        guard=Pcf::poll();PowerView::samples.clear();
        combinedChecking=p.tuning();
        PowerView::render();
        return true;
    }
    return UserPower::Change(PowerView::session,p.review.before,p.target,error);
}
}
static void UpdateApplyAll(){
    if(!g_applyAll || !g_trayHint || !g_wEdit || !g_tuneEdit[5] || !g_guardEdit[1] || g_popup)return;
    static bool updating=false;
    if(updating)return;
    updating=true;
    const Changes::Plan p;
    if(g_legacyMode)UiDraft(0,p.power);
    UiDraft(1,p.tuning() || !p.offsets.valid);
    SetWindowTextW(g_applyAll,Studio::txt(L"应用全部",L"Apply all"));
    EnableWindow(g_applyAll,p.ready() && !Studio::confirming);
    auto label=!p.blocked.empty() && p.pending()?p.blocked:
        !p.summary.empty()?Studio::txt(L"待应用    ",L"Pending    ")+p.summary:
        p.deferred?Studio::txt(L"功耗草稿待用   /   恢复后可应用",L"Power draft   /   Release to apply"):
        Studio::txt(L"最小化到托盘保持 PCF   /   Ctrl + 1–5",L"PCF stays active in tray   /   Ctrl + 1–5");
    SetWindowTextW(g_trayHint,label.c_str());updating=false;
}
static void ApplyAll(HWND hwnd){
    if(Studio::confirming || g_popup || PowerView::closing)return;
    const Changes::Plan plan;
    if(!plan.ready())return;
    Studio::Confirm lock;
    if(MessageBoxW(hwnd,plan.confirmText().c_str(),L"Unified Tuner",MB_OKCANCEL|MB_ICONWARNING|MB_DEFBUTTON2)!=IDOK)return;
    std::wstring done,error;
    bool ok=Changes::execute(plan,done,error);
    if(!ok && error.empty())error=Studio::changedMessage();
    LogLine(L"Apply all: "+plan.summary+(ok?L" accepted":L" failed: "+error));
    if(!g_legacyMode && !PowerView::busy())RefreshKeepingOffsets(hwnd);
    else TuningFeedback();
    if(!ok){
        if(!done.empty())error=Studio::txt(L"已核验   ",L"Verified   ")+done+L"\n"+error;
        MessageBoxW(hwnd,error.c_str(),L"Unified Tuner",MB_ICONWARNING);
    }
}
