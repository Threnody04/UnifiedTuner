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
    unsigned watts=0,points=0,platform=0;
    bool legacy=g_legacyMode;
    Ppm::Changes policy=Perf::book.changes();
    bool cpu=!legacy && CpuUi::editing;
    OmenPanel::Snapshot cpuBase=CpuUi::base;
    Cpu::CpuLimits cpuLimits=cpu?CpuUi::draft():Cpu::CpuLimits{};
    bool deferred=!legacy && PowerView::deferredPcf();
    bool reset=g_restoreOffsets,pcf=false,power=false;
    wstring summary,blocked;
    bool tuning()const{return points || offsets.changed || reset;}
    bool pending()const{return cpu || !policy.empty() || tuning() || power || !offsets.valid;}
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
                const auto total=PowerView::platformMw();
                if(total!=Pcf::platformBase)platform=total;
                power=pcf=!total || platform || watts!=Pcf::stockW*1000;
                if(!valid || !watts)blocked=txt(L"请检查功耗和回退条件。",L"Check the power and guard inputs.");
                else if(!total)blocked=txt(L"整机目标仅接受 315–375 W 整数。",L"TPP must be 315–375 whole watts.");
                else if(pcf){
                    if(PowerView::session.pending())blocked=txt(L"请先恢复上一次功耗设置。",L"Restore the previous power session first.");
                    else if(!Pcf::inRangeMw(live,watts))
                        blocked=txt(L"GPU 可用范围  ",L"GPU range  ")+UiWatts((std::max)(live.minMw,Pcf::pcfMinMw))+L" – "+UiWatts((std::min)(live.maxMw,250000u));
                    else if(!live.ac)blocked=txt(L"请接通交流电源。",L"Connect AC power.");
                    else if(live.enforced!=Pcf::stockW*1000)blocked=txt(L"请先恢复显卡基线，当前为 ",L"Restore GPU baseline. Current ")+UiWatts(live.enforced);
                    else if(limits.temperatureReached(live.temperature))blocked=txt(L"已达到温度回退条件。",L"Temperature threshold reached.");
                    else if(platform && !live.platformBios())blocked=txt(L"整机试验需要 BIOS F.06。",L"TPP requires BIOS F.06.");
                    else if(platform && (live.utilization>15 || live.draw>=65000 || live.temperature>65))
                        blocked=txt(L"TPP 需 GPU ≤15%、低于 65 W、≤65°C。",L"TPP needs GPU ≤15%, <65 W, ≤65°C.");
                    else if(!live.events || (live.reasons&0xe8ull))blocked=txt(L"请检查限频标志及硬件事件。",L"Check GPU fault flags and events.");
                    else if(platform?!Pcf::platformReady(live,platform,watts):!Pcf::readyMw(live,watts))
                        blocked=txt(L"请检查功耗读数与平台策略。",L"Check the power readings and platform policy.");
                }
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
        if(cpu){
            if(auto why=CpuUi::block(cpuLimits))blocked=why;
        }
        if(!policy.empty() && (legacy || !Perf::book.valid()))
            blocked=txt(L"请检查 CPU 性能策略的范围和最小 / 最大状态。",L"Check CPU policy ranges and min/max states.");
        if(!offsets.valid)blocked=txt(L"请修正频率页的输入。",L"Correct invalid offset values.");
        if(guard.state==Pcf::Unverified || guard.state==Pcf::Checking || guard.state==Pcf::Returning)
            blocked=txt(L"等待功耗核验。",L"Waiting for power verification.");
        if(power && legacy)summary=watts==kXmgCoherent250Sentinel?L"XMG 250 W":watts?L"Nvpwr "+std::to_wstring(watts)+L" W":L"OEM";
        else if(platform)summary=L"TPP "+PowerView::digits(platform)+L" W   /   GPU "+PowerView::digits(watts)+L" W";
        else if(power)summary=pcf?L"PCF   "+PowerView::digits(watts)+L" W":(target.path==Path::HP?L"HP   ":L"NVML   ")+PowerView::title(target);
        auto add=[&](const wstring& text){if(!summary.empty())summary+=L"    /    ";summary+=text;};
        if(!policy.empty())add(txt(L"性能策略 ",L"Policies ")+std::to_wstring(policy.size()));
        if(cpu)add(CpuUi::pairText(cpuLimits));
        if(points)add(txt(L"曲线 ",L"Curve ")+std::to_wstring(points)+txt(L" 点",L" pts"));
        if(offsets.changed)add(txt(L"偏移 ",L"Offsets ")+std::to_wstring(offsets.changed)+txt(L" 项",L""));
        if(reset)add(txt(L"恢复偏移",L"Reset offsets"));
    }
    wstring confirmText()const{
        wstring s=txt(L"确认应用以下更改？\n\n",L"Apply these changes?\n\n");
        if(points)s+=txt(L"GPU 曲线   ",L"GPU curve   ")+std::to_wstring(points)+txt(L" 个电压点\n",L" points\n");
        if(reset)s+=txt(L"恢复本次会话的初始偏移\n",L"Restore session offsets\n");
        s+=offsets.details;
        if(!policy.empty())s+=Perf::confirm();
        if(cpu){
            if(cpuBase.sdk)s+=txt(L"CPU   Intel XTU / HP  ·  只提交一次，不自动恢复\n",L"CPU   Intel XTU / HP  ·  One shot, no automatic restore\n");
            else s+=txt(L"OMEN 大师模式（保存后退出仍生效）\n",L"OMEN Unleashed (persists after exit)\n");
            for(int i=0;i<4;i++)if(cpuBase.cpu.at(i)!=cpuLimits.at(i)){
                s+=wstring(CpuUi::names[i])+L"   "+(cpuBase.cpu.at(i)?std::to_wstring(cpuBase.cpu.at(i)):wstring(L"—"))+L" → "+std::to_wstring(cpuLimits.at(i))+(i==3?L" A\n":L" W\n");
            }
            if(cpuBase.sdk){
                s+=txt(L"只提交改过的项。OMEN 可能定期覆盖，软件不会抢写。不要同时编辑 XTU。\n",L"Only edited fields are submitted. OMEN may override them. Avoid concurrent XTU edits.\n");
                if(cpuLimits.peak)s+=txt(L"PL4 通过 HP 固件实验接口提交。无法读取完整原值或自动还原，请确认已记录原设置。提交后无法核验实际 PL4。\n",L"Experimental HP PL4 request. Record the original first. No complete PL4 readback or automatic undo.\n");
            }else s+=txt(L"将提交 OMEN 电源设置。请勿同时编辑。界面确认不代表硬件生效。要撤销，请在退出前载入初始值并应用。\n",
                L"Submits OMEN Power Settings. Do not edit OMEN concurrently. Verify hardware separately. Stage initial values and apply before exit to undo.\n");
            if(Cpu::live.temp==Cpu::NA)s+=txt(L"未读到 CPU 温度。请检查散热和外部传感器。\n",L"CPU temperature unavailable. Check cooling and external sensors.\n");
        }
        if(legacy && power){
            s+=txt(L"旧版驱动   ",L"Legacy driver   ")+summary+L"\n";
            if(watts==kXmgCoherent250Sentinel)s+=L"XMG v8   7 Core/NVPCF + 6 Entry13 + 6 Entry14\n";
            if(watts)s+=txt(L"实验性档位，可能超过原厂供电与散热设计。\n",L"Experimental target. It may exceed OEM electrical and thermal limits.\n");
        }else if(pcf){
            if(platform){
                s+=L"TPP   315 W → "+PowerView::digits(platform)+L" W\n";
                s+=watts==Pcf::stockW*1000?txt(L"GPU   不写入显卡目标\n",L"GPU   No GPU request\n"):L"GPU   175 W → "+PowerView::digits(watts)+L" W\n";
                s+=txt(L"整机与 GPU 共用回退条件。退出时尝试恢复 315 W 和显卡基线。持续负载未经验证。\n",
                    L"TPP shares GPU recovery settings. Release on exit. Sustained load unverified.\n");
                if(platform>Pcf::lastTrialMw)s+=txt(L"超过 350 W 的整机请求未经实机验证。驱动可能拒绝或降限。\n",
                    L"TPP above 350 W is untested. The driver may reject or clamp it.\n");
                if(tuning())s+=txt(L"先写频率再申请功耗。功耗申请失败或回退时，频率改动仍可能保留。\n",
                    L"Clocks apply first and may persist if power fails or is released.\n");
            }else s+=L"PCF   175 W → "+PowerView::digits(watts)+L" W\n";
            if(limits.minutes)s+=std::to_wstring(limits.minutes)+L" min\n";
            else if(platform)s+=txt(L"未设置定时，最小化后仍持续监测。\n",L"No timer. Monitoring continues in the tray.\n");
            if(limits.celsius)s+=txt(L"温度回退  ",L"Temperature cutoff  ")+std::to_wstring(limits.celsius)+L" °C\n";
            else if(platform)s+=txt(L"未设置软件温度回退，仍监测驱动热限频。\n",L"No software temperature cutoff. Driver thermal events remain monitored.\n");
            if(!platform)s+=txt(L"最小化后会话继续，退出时尝试恢复 175 W。系统或驱动故障可能导致恢复失败。\n",
                L"PCF stays active in the tray. Exit requests 175 W. A crash may prevent recovery.\n");
            if(watts>Pcf::manualTestAboveW*1000)s+=txt(L"此档仅供手动测试，持续负载未经验证。\n",L"Manual test only. Sustained load unverified.\n");
        }else if(power)s+=(target.path==Path::HP?L"HP   ":L"NVML   ")+PowerView::title(target)+
            txt(L"（不使用 PCF 保护）\n",L" (no PCF guard)\n");
        else if(tuning())s+=review.description();
        if(deferred)s+=txt(L"显卡功耗草稿暂不应用，回退条件不变。恢复默认会清除功耗草稿。\n",
            L"GPU power edits are deferred. Restoring defaults will clear the power draft.\n");
        s+=txt(L"\n各项依次提交，失败即停止，已完成的项目可能保留。超频或非原厂功耗可能导致黑屏、崩溃或硬件损伤。",
            L"\nChanges are submitted in sequence. Earlier changes may remain on failure. Tuning can cause crashes or hardware damage.");
        return s;
    }
};
static bool combinedChecking=false;
static bool execute(const Plan& p,wstring& done,wstring& error){
    const auto& req=p.offsets.request;
    if(!p.ready() || !Studio::confirming || g_popup || g_legacyMode!=p.legacy)return false;
    const Plan current;
    if(!current.ready() || current.policy!=p.policy || current.confirmText()!=p.confirmText() || current.review.mode!=p.review.mode ||
        current.review.before.identity!=p.review.before.identity || current.review.power.state!=p.review.power.state)return false;
    if(p.cpu && (!p.cpuBase.same(current.cpuBase) || p.cpuLimits!=current.cpuLimits))return false;
    if(req.SetCore && Curve::nonUniform(Pcf::supported(live))){
        error=txt(L"检测到非均匀曲线，请使用曲线模式。",L"Use curve mode to preserve the existing custom curve.");return false;
    }
    if(p.tuning() && (!Studio::memoryCompatible() || !p.review.recheck(p.points!=0,p.platform,p.watts,p.limits)))return false;
    if(p.points){
        if(!Studio::writeCurve(error))return false;
        done+=txt(L"曲线  ",L"Curve  ");
    }
    if(p.reset || p.offsets.changed){
        if(!Studio::memoryCompatible() || !p.review.recheck(false,p.platform,p.watts,p.limits))return false;
        NvapiTunerState post{};
        bool ok=p.reset?ResetNvapiTuning(AllowSeparateMsvdd(),post,error):
            ApplyNvapiTuning(req,AllowSeparateMsvdd(),post,error);
        if(!ok)return false;
        g_tuner=post;g_restoreOffsets=false;UpdateTuningControls();
        if(Studio::win && !g_curveMode && (req.SetCore || p.reset) && Studio::draft==Studio::table.offsets())Studio::loadCurve();
        done+=txt(L"偏移  ",L"Offsets  ");
    }
    if(p.cpu){
        if(!CpuUi::send(p.cpuLimits)){
            const auto why=CpuUi::block(p.cpuLimits);
            error=CpuUi::direct && !CpuUi::feedback.empty()?CpuUi::feedback:why?why:CpuUi::feedback;
            return false;
        }
        done+=txt(L"CPU 请求  ",L"CPU request  ");
    }
    if(!p.policy.empty()){
        using Result=Ppm::Catalog::Result;
        const auto result=Perf::book.apply(Perf::book.os,p.policy);
        Perf::render();
        if(result!=Result::Applied){
            error=result==Result::Conflict?txt(L"电源计划或参数已改变，请丢弃策略草稿后刷新。",L"Power plan changed. Discard policy edits and refresh."):
                result==Result::Reverted?txt(L"Windows 未接受更改，已核对原值。",L"Windows policy failed. Original values verified."):
                txt(L"无法确认回退，请检查 Windows 电源计划。",L"Rollback uncertain. Check Windows power settings.");
            return false;
        }
        done+=txt(L"性能策略  ",L"CPU policies  ");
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
        if(!now.sameDevice(p.review.before) || !(p.platform?Pcf::platformReady(now,p.platform,p.watts):Pcf::readyMw(now,p.watts)) || p.limits.temperatureReached(now.temperature))return false;
        Pcf::options=p.limits;
        if(!Pcf::startMw(now,p.watts,p.platform)){error=txt(L"功耗会话启动失败。",L"PCF startup failed.");return false;}
        guard=Pcf::poll();PowerView::samples.clear();
        combinedChecking=p.tuning() || p.cpu || !p.policy.empty();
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
    UiDraft(2,p.cpu || !p.policy.empty());
    SetWindowTextW(g_applyAll,Studio::txt(L"应用全部",L"Apply all"));
    EnableWindow(g_applyAll,p.ready() && !Studio::confirming);
    auto label=!p.blocked.empty() && p.pending()?p.blocked:
        !p.summary.empty()?Studio::txt(L"待应用    ",L"Pending    ")+p.summary:
        p.deferred?Studio::txt(L"功耗草稿未应用   /   会话保持不变",L"Power draft only   /   Session unchanged"):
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
        if(!done.empty())error=Studio::txt(L"已提交   ",L"Submitted   ")+done+L"\n"+error;
        MessageBoxW(hwnd,error.c_str(),L"Unified Tuner",MB_ICONWARNING);
    }
}
