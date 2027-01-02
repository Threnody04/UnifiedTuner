#pragma once
#include "user_power.h"
#include "pcf_session.h"
static void UpdateTuningSummary();
static void UpdateTuningControls();
#include <deque>

// Included by the Win32 view only. Keep firmware profiles distinct from watt targets.
namespace PowerView {
using namespace UserPower;
static Reading live;
static Session session;
static std::vector<Target> options;
static std::deque<Reading> samples;
static constexpr UINT_PTR timer=4100;
static const wchar_t* tr(const wchar_t* en,const wchar_t* zh,const wchar_t* ru) {
    return UiIsChinese()?zh:UiIsRussian()?ru:en;
}
static const wchar_t* restoreLabel(){
    return tr(L"Restore defaults",L"恢复默认",L"По умолчанию");
}
static std::wstring title(Target t) {
    if(t.path==Path::NVML) return UiWatts(t.value);
    if(t.path==Path::HP) {
        switch(t.value) {
        case 0: return tr(L"Base",L"基础",L"База");
        case 1: return L"cTGP";
        case 2: return L"Boost (DTGP 1)";
        case 3: return L"DTGP 2";
        }
    }
    return L"N/A";
}
static Pcf::View guard;
static bool closing=false;
static bool busy(){
    return guard.state==Pcf::Checking || guard.state==Pcf::Active || guard.state==Pcf::Returning;
}
static constexpr Target custom{Path::None,0};
static unsigned targetMw(HWND field){
    wchar_t text[8]{};
    int len=GetWindowTextW(field,text,8);
    if(len<1 || len>5)return 0;
    int whole=len;
    unsigned fraction=0;
    if(len>=3 && (text[len-2]==L'.' || text[len-2]==L',')){
        if(text[len-1]<L'0' || text[len-1]>L'9')return 0;
        whole-=2;fraction=100*unsigned(text[len-1]-L'0');
    }
    if(whole>3)return 0;
    unsigned w=0;
    for(int i=0;i<whole;++i){
        if(text[i]<L'0' || text[i]>L'9')return 0;
        w=w*10+unsigned(text[i]-L'0');
    }
    unsigned mw=w*1000+fraction;
    return mw>=Pcf::floorW*1000 && mw<=Pcf::topW*1000?mw:0;
}
static std::wstring digits(unsigned mw){
    return std::to_wstring(mw/1000)+(mw%1000?L"."+std::to_wstring(mw%1000/100):L"");
}
inline unsigned watts(){
    return targetMw(g_wEdit)/1000;
}
static constexpr Target direct{Path::NVML,NA};
static unsigned directMw(){
    return targetMw(g_nvEdit);
}
static unsigned platformMw(){
    LONG w{};
    if(!ReadEditLong(g_platformEdit,w) || w<LONG(Pcf::platformBase/1000) || w>LONG(Pcf::platformMax/1000))return 0;
    return unsigned(w)*1000;
}
static void shortcuts(unsigned w,bool editable){
    const auto values=Pcf::recommendations(live,g_direct);
    for(int i=0;i<4;++i){
        auto v=values[i];
        UiSetText(g_quick[i],v?(digits(v)+L" W").c_str():L"—");
        UiSelected(g_quick[i],w && w==v);
        EnableWindow(g_quick[i],editable && v);
    }
    EnableWindow(g_wSlider,editable);
    EnableWindow(g_step[0],editable && w>5000);
    EnableWindow(g_step[1],editable && w && w<250000);
    if(w)SendMessageW(g_wSlider,TBM_SETPOS,TRUE,w/1000);
}
static bool readGuards(Pcf::LimitsOption& out){
    LONG m{},t{};
    if(!ReadEditLong(g_guardEdit[0],m) || !ReadEditLong(g_guardEdit[1],t))return false;
    out={unsigned(m),unsigned(t)};return out.valid();
}
static bool deferredPcf(){
    if(guard.state!=Pcf::Active)return false;
    Pcf::LimitsOption draft{};
    return targetMw(g_wEdit)!=guard.target() || !readGuards(draft) ||
        draft.minutes!=Pcf::options.minutes || draft.celsius!=Pcf::options.celsius;
}
static std::wstring activeGuards(){
    const auto limits=Pcf::options;
    auto off=tr(L"Off",L"关闭",L"Выкл.");
    return std::wstring(tr(L"Timer ",L"定时 ",L"Таймер "))+(limits.minutes?std::to_wstring(limits.minutes)+L" min":off)+
        tr(L"   /   Temp ",L"   /   温度 ",L"   /   Темп. ")+(limits.celsius?std::to_wstring(limits.celsius)+L" °C":off);
}
static void showControls(bool show,bool nv=false){
    if(show==g_customView && nv==g_direct)return;
    g_customView=show;g_direct=nv;
    HWND host=GetParent(g_combo);UiLayout(host);InvalidateRect(host,nullptr,TRUE);
}
static const wchar_t* why(){
    switch(guard.reason){
    case Pcf::Manual:return tr(L"Manual release",L"手动恢复",L"Вручную");
    case Pcf::ParentLost:return tr(L"UI heartbeat lost",L"窗口无响应",L"Нет отклика");
    case Pcf::Policy:return tr(L"Check GPU limits / Boost",L"上限或平台策略不符",L"Проверьте лимит");
    case Pcf::Hardware:return tr(L"Check events / wait 60 s",L"请查系统事件，静候 60 秒",L"Проверьте журнал, подождите 60 с");
    case Pcf::Thermal:return tr(L"Thermal throttling",L"驱动报告温度限频",L"Тепловой предел");
    case Pcf::HardwareSlowdown:return tr(L"Driver reported HW slowdown",L"驱动报告硬件降速",L"Аппаратное замедление");
    case Pcf::Supply:return tr(L"Check power / HW",L"供电或硬件异常",L"Питание или сбой");
    case Pcf::SampleFault:case Pcf::Stale:return tr(L"Telemetry lost",L"采样异常",L"Сбой датчика");
    case Pcf::Driver:return tr(L"Driver rejected request",L"驱动接口不可用或拒绝请求",L"Отказ драйвера");
    case Pcf::Conflict:return tr(L"Another session",L"其他会话占用",L"Другая сессия");
    case Pcf::OverPower:return tr(L"Power exceeded",L"功耗超出预期",L"Превышение мощности");
    case Pcf::Deadline:return tr(L"Time limit reached",L"定时结束",L"Таймер");
    case Pcf::UserTemp:return tr(L"Temperature threshold",L"达到温度回退阈值",L"Порог температуры");
    case Pcf::WorkerLost:return tr(L"Monitor exited",L"保护进程意外退出",L"Монитор завершён");
    default:return L"PCF";
    }
}
static std::wstring status(){
    if(guard.platformTarget){
        if(guard.state==Pcf::Active)return L"TPP  "+digits(guard.total)+L" / "+digits(guard.platformTarget)+L" W";
        if(guard.state==Pcf::Returning)return tr(L"Checking 315 W…",L"核验平台 315 W…",L"Проверка 315 Вт");
        if(guard.state==Pcf::Restored)return tr(L"TPP 315 W restored",L"平台已恢复 315 W",L"TPP 315 Вт");
    }
    switch(guard.state){
    case Pcf::Checking:return tr(L"Verifying PCF…",L"正在核验功耗上限…",L"Проверка PCF…");
    case Pcf::Active:return digits(guard.target())+tr(L" W target",L" W 目标监测中",L" Вт · цель");
    case Pcf::Returning:return tr(L"Verifying 175 W…",L"正在核验 175 W…",L"Проверка 175 Вт…");
    case Pcf::Restored:return tr(L"175 W restored",L"已恢复 175 W",L"Возврат к 175 Вт");
    case Pcf::Unverified:return tr(L"Recovery unverified",L"未确认恢复，请检查",L"Возврат не подтверждён");
    case Pcf::Rejected:return tr(L"Not applied",L"未应用",L"Не применено");
    default:return tr(L"Custom power",L"自定义功耗",L"Мощность");
    }
}
static void customSelection(){
    unsigned w=targetMw(g_wEdit);
    if(w)SendMessageW(g_wSlider,TBM_SETPOS,TRUE,w/1000);
    const bool running=busy();
    const bool blocked=guard.state==Pcf::Unverified || session.pending();
    Pcf::LimitsOption guards{};
    const bool valid=readGuards(guards);
    const bool staged=deferredPcf();
    const unsigned total=platformMw();
    const bool trial=total!=Pcf::platformBase;
    const bool edited=trial || w!=Pcf::stockW*1000 || !valid || guards.minutes || guards.celsius;
    UiDraft(0,staged || (!running && guard.state!=Pcf::Unverified && edited));
    const bool ok=valid && Pcf::readyMw(live,w);
    for(auto h:{g_guardEdit[0],g_guardEdit[1]})EnableWindow(h,!running && !blocked);
    const bool editable=!running && !blocked && live.platformBios() && Pcf::supported(live);
    EnableWindow(g_platformEdit,editable);
    EnableWindow(g_platformSlider,editable);
    EnableWindow(g_platformStep[0],editable && total>Pcf::platformBase);
    EnableWindow(g_platformStep[1],editable && total && total<Pcf::platformMax);
    if(total)SendMessageW(g_platformSlider,TBM_SETPOS,TRUE,total/1000);
    UiSetText(g_platformLabel,tr(L"Platform TPP  ·  315–375 W",L"整机目标 TPP  ·  315–375 W",L"TPP  ·  315–375 Вт"));
    const auto note=!live.platformBios()?std::wstring(tr(L"Requires BIOS F.06",L"当前 BIOS 未适配整机试验",L"Требуется BIOS F.06")):
        running && guard.platformTarget?status():
        !total?std::wstring(tr(L"Whole watts only",L"请输入范围内的整数",L"Только целые числа")):
        total>Pcf::lastTrialMw?std::wstring(tr(L"Above 350 W · untested on hardware",L"超过 350 W · 未经实机验证，驱动可能降限",L"Свыше 350 Вт · не проверено")):
        std::wstring(tr(L"Start on AC at idle · shared recovery settings",L"交流轻载启动 · 与显卡共用右侧回退条件",L"Питание от сети · общие настройки"));
    UiSetText(g_platformNote,note.c_str());
    EnableWindow(g_restore,running?guard.state!=Pcf::Returning:(!blocked && edited));
    EnableWindow(g_combo,!running && !blocked);
    EnableWindow(g_restart,!running && !blocked);
    EnableWindow(g_restartNvidia,!running && !blocked);
    EnableWindow(g_refresh,!running);
    EnableWindow(g_wEdit,!running && !blocked);
    UiSetText(g_restore,restoreLabel());
    shortcuts(w,!running && !blocked);
    UiSetText(g_guardTitle,staged?tr(L"Draft recovery",L"回退条件草稿",L"Черновик"):tr(L"Auto restore defaults",L"自动恢复默认",L"Автосброс"));
    UiSetText(g_limits,staged?(std::wstring(tr(L"Active  ",L"生效中  ",L"Сейчас  "))+activeGuards()).c_str():!valid?tr(L"Check the ranges. Use whole numbers.",L"请按范围填写整数。",L"Проверьте диапазоны."):
        !guards.minutes && !guards.celsius?tr(L"No extra conditions",L"未设置额外条件",L"Выкл."):
        tr(L"First condition met triggers recovery",L"任一条件满足时自动恢复默认",L"Возврат при любом условии"));
    const auto display=running?guard.target():w;
    UiSetText(g_summaryValue[2],display?(digits(display)+L" W").c_str():L"—");
    UiSetText(g_summaryHint[2],busy() || guard.state==Pcf::Unverified ? status().c_str() :
        w==175000?tr(L"PCF baseline",L"PCF 基线",L"База PCF"):tr(L"Preview · not applied",L"预览中，尚未应用",L"Предпросмотр"));
    std::wstring hint;
    const bool down=guard.state==Pcf::Active && (live.enforced<guard.target() ||
        guard.pcf<guard.target() || guard.f7<guard.target() || guard.total<guard.platformTarget);
    if(down)hint=tr(L"Lower cap detected. Monitoring without rewriting.",L"检测到上限下调，继续监测，不重复写入。",L"Лимит снижен. Наблюдение без перезаписи.");
    else if(staged)hint=tr(L"Draft only. Restore defaults clears this power draft.",L"输入框为草稿。「恢复默认」会清除功耗草稿。",L"Сброс удалит черновик мощности.");
    else if(running)hint=guard.state==Pcf::Active?tr(L"Monitoring PCF / F7 / enforced",L"监测 PCF、F7 和执行上限",L"Контроль PCF / F7 / лимита"):status();
    else if(blocked)hint=tr(L"Check limits and refresh",L"请核对实际功耗并刷新",L"Проверьте лимиты");
    else if(!valid)hint=tr(L"Check recovery settings",L"请检查右侧回退条件",L"Проверьте условия");
    else if(!w)hint=tr(L"Enter 5–250 W",L"请输入 5–250 W，最多一位小数",L"Введите 5–250 Вт");
    else if(!Pcf::inRangeMw(live,w)){
        hint=L"PCF  "+UiWatts((std::max)(live.minMw,Pcf::pcfMinMw))+L" – "+UiWatts((std::min)(live.maxMw,250000u));
        if(w<Pcf::pcfMinMw)hint+=live.requestKnown()?tr(L"  ·  Check NVML",L"  ·  低功耗请查看 NVML",L"  ·  NVML"):
            tr(L"  ·  NVML request unavailable",L"  ·  NVML 请求值不可读",L"  ·  NVML недоступен");
    }
    else if(!live.ac)hint=tr(L"Connect AC",L"请接入电源",L"Подключите питание");
    else if(live.enforced!=175000)hint=tr(L"175 W baseline required",L"需要先确认 175 W 基线",L"Нужно 175 Вт");
    else if(trial)hint=w==175000?tr(L"TPP only · no GPU request",L"仅调整整机目标，不写入 GPU 上限",L"Только TPP"):
        tr(L"Apply GPU and TPP together",L"同时申请 GPU 与整机目标，恢复时一并释放",L"Применить GPU и TPP");
    else if(w==175000)hint=tr(L"At baseline. Select a preset or enter 5–250 W.",L"当前为基线。选择快捷档位或输入 5–250 W。",L"Выберите лимит 5–250 Вт.");
    else if(live.draw!=NA && live.draw>180000)hint=tr(L"Stop the workload and retry",L"请先停止高负载，再应用上限。",L"Остановите нагрузку");
    else if(!ok)hint=tr(L"Check sensors and limits",L"请检查传感器及限频状态",L"Проверьте датчики");
    else if(w>Pcf::manualTestAboveW*1000)hint=tr(L"Manual test · load unverified",L"手动测试 · 持续负载未经验证",L"Тест · нагрузка не проверена");
    else hint=tr(L"0.1 W steps · PCF restores to 175 W",L"输入精度 0.1 W，PCF 会话结束时尝试恢复 175 W。",L"Шаг 0,1 Вт · возврат к 175 Вт");
    if(!running && guard.reason!=Pcf::None)hint=std::wstring(why())+L"\r\n"+hint;
    UiSetText(g_hint,hint.c_str());
}
static void setWatts(unsigned w){
    if(busy())return;
    SetWindowTextW(g_direct?g_nvEdit:g_wEdit,std::to_wstring(w).c_str());
}
static Target selected() {
    size_t index=static_cast<size_t>(SendMessageW(g_combo,CB_GETCURSEL,0,0));
    return index<options.size()?options[index]:Target{};
}
static void selection() {
    Target choice=selected();
    showControls(choice==custom,choice==direct);
    if(g_customView){customSelection();return;}
    if(!busy() && platformMw()!=Pcf::platformBase)SetWindowTextW(g_platformEdit,L"315");
    const Target reset=powerDefault(live,session,choice.path);
    const bool factory=reset.path==Path::NVML && reset.value==live.defaultMw;
    auto note=reset.path!=Path::None?std::wstring(factory?
        tr(L"GPU default  ",L"显卡默认值  ",L"По умолчанию  "):
        tr(L"Session baseline  ",L"本次初始值  ",L"Исходное  "))+title(reset):L"";
    UiSetText(g_limits,note.c_str());
    UiSetText(g_restore,restoreLabel());
    if(g_direct){
        choice.value=directMw();
        shortcuts(choice.value,!busy() && guard.state!=Pcf::Unverified);
        const auto range=UiWatts(live.minMw)+L" – "+UiWatts((std::min)(live.maxMw,live.nvmlCeilingMw()));
        UiSetText(g_hint,(range+tr(L"  ·  No PCF protection",L"  ·  不使用 PCF 保护",L"  ·  без PCF")).c_str());
    }else if(choice.path==Path::HP)UiSetText(g_hint,tr(L"Firmware controls actual power.",L"固件分配实际功耗，请在监控页核对。",L"Управляет прошивка."));
    UiSetText(g_summaryValue[2],g_direct && !choice.value?L"—":title(choice).c_str());
    UiSetText(g_summaryHint[2],choice.path==Path::HP?
        tr(L"HP firmware profile",L"HP 固件档位",L"Профиль HP"):
        choice.path==Path::NVML?L"NVIDIA NVML":tr(L"Monitoring only",L"只读监控",L"Мониторинг"));
    EnableWindow(g_combo,!options.empty());
    UiDraft(0,choice.path!=Path::None && !(choice==live.current(choice.path)));
    const bool changed=choice.path!=Path::None && !(choice==live.current(choice.path));
    EnableWindow(g_restore,guard.state!=Pcf::Unverified && (reset.path!=Path::None?
        (session.pending() || changed || !(reset==live.current(reset.path))):(!session.pending() && changed)));
    EnableWindow(g_restart,!session.pending() && !g_pickGpu);
    EnableWindow(g_restartNvidia,!session.pending() && !g_pickGpu);
}
static std::wstring eventText() {
    if(!live.events) return L"N/A";
    std::wstring result;
    if(live.reasons&0x4) result+=tr(L"Power cap ",L"功耗限制 ",L"Мощность ");
    if(live.reasons&0x60) result+=tr(L"Thermal ",L"温度限制 ",L"Нагрев ");
    if(live.reasons&0x80) result+=tr(L"Power brake ",L"外部制动 ",L"Питание ");
    if(live.reasons&0x8) result+=tr(L"HW slowdown ",L"硬件降速 ",L"Замедление ");
    if(result.empty()) return tr(L"No power / thermal flag",L"未见功耗或温度限频标记",L"Нет флагов T/P");
    return result;
}
static void metrics() {
    UiSetText(g_summaryValue[0],UiWatts(live.enforced).c_str());
    UiSetText(g_summaryValue[1],UiWatts(live.draw).c_str());
    UiSetText(g_summaryHint[0],(tr(L"Driver maximum  ",L"驱动上限  ",L"Макс.  ")+UiWatts(live.maxMw)).c_str());
    std::wstring text=live.utilization==NA?L"N/A":std::to_wstring(live.utilization)+L"%";
    if(live.temperature!=NA) text+=L"    /    "+std::to_wstring(live.temperature)+L" °C";
    UiSetText(g_summaryHint[1],text.c_str());
    unsigned count=0,peak=0;
    unsigned long long total=0;
    for(const auto& x:samples) if(x.draw!=NA && x.utilization>=90 && x.utilization<=100) {
        ++count; total+=x.draw; peak=(std::max)(peak,x.draw);
    }
    std::wstring note=eventText()+L"\r\n";
    if(count>=8) note+=tr(L"Load avg / peak  ",L"高负载均值 / 峰值  ",L"Сред. / пик  ")+UiWatts(unsigned(total/count))+L" / "+UiWatts(peak);
    else if(samples.empty())note+=tr(L"Sampling starts on next tick (1 s)",L"下一秒开始采样，累计 8 次高负载后统计",L"Начало сбора через 1 с");
    else note+=std::wstring(tr(L"1 s samples ≥90%   ",L"每秒采样（利用率 ≥90%）  ",L"Нагрузка ≥90%  "))+std::to_wstring(count)+L" / 8";
    UiSetText(g_note,note.c_str());
}
static void render();
static void tick() {
    if(busy()){
        auto prior=guard.state;
        guard=Pcf::poll();
        if(prior!=guard.state){
            samples.clear();
            if(busy())render();
            LogLine(L"PCF "+status()+L" / "+why()+L" / rc "+std::to_wstring(guard.rc));
            if(!busy()){
                if(guard.platformTarget)SetWindowTextW(g_platformEdit,L"315");
                live=Probe();
                TuningFeedback();
                UpdateTuningSummary();
                render();
                return;
            }
        }
    }
    bool ac=live.ac;
    Sample(live);
    if(ac!=live.ac) {
        selection();
        UiSetText(g_state,live.ac?tr(L"AC restored · Refresh",L"已接入电源，请刷新",L"Сеть · Обновить"):
            tr(L"Battery · read only",L"电池供电 · 只读",L"Батарея · чтение"));
    }
    if(g_customView)customSelection();
    samples.push_back(live);
    if(samples.size()>30) samples.pop_front();
    metrics();UpdateApplyAll();
}
static std::wstring compatibility(const Reading& r){
    // Export only named capabilities. No UUID, device instance, paths or raw firmware.
    std::wostringstream s;
    auto hex=[](unsigned value)->std::wstring{
        if(value==NA)return L"N/A";
        wchar_t b[12]{};swprintf_s(b,L"%08X",value);return b;
    };
    const auto yes=[](bool value){return value?L"yes":L"no";};
    s<<L"Unified Tuner 4.6.3   /   capability snapshot\r\n"
     <<L"Manufacturer = "<<r.host.manufacturer<<L"\r\nBoard = "<<r.host.board<<L"\r\nBIOS = "<<r.host.bios
     <<L"\r\nDriver = "<<r.driver<<L"\r\nNVIDIA count = "<<r.adapters.size()<<L"\r\n";
    for(const auto& gpu:r.adapters)s<<L"GPU "<<gpu.index<<L" = "<<gpu.name<<L"\r\n";
    s<<L"Selected = "<<(r.adapter==NA?std::wstring(L"none"):std::to_wstring(r.adapter))
     <<L"\r\nPCI device = "<<hex(r.pciDevice)<<L"\r\nPCI subsystem = "<<hex(r.pciSubsystem)
     <<L"\r\nVBIOS = "<<r.vbios<<L"\r\nNVML = "<<r.nvStatus
     <<L"\r\nMin / default / max = "<<UiWatts(r.minMw)<<L" / "<<UiWatts(r.defaultMw)<<L" / "<<UiWatts(r.maxMw)
     <<L"\r\nRequest / enforced = "<<UiWatts(r.request)<<L" / "<<UiWatts(r.enforced)
     <<L"\r\nNVML controls detected = "<<yes(r.nvmlAvailable())
     <<L"\r\nHP profile readable = "<<yes(r.hp<=3)<<L"\r\nHP query = "<<r.hpStatus
     <<L"\r\nPCF device match = "<<yes(Pcf::supported(r))
     <<L"\r\nTPP device match = "<<yes(Pcf::supported(r) && r.platformBios())
     <<L"\r\nAC = "<<yes(r.ac)<<L"\r\n";
    if(Pcf::supported(r) || r.nvmlAvailable()){
        s<<L"Suggested GPU presets ("<<(Pcf::supported(r)?L"PCF":L"NVML")<<L") = ";
        for(auto preset:Pcf::recommendations(r,!Pcf::supported(r)))if(preset)s<<UiWatts(preset)<<L"  ";
        s<<L"\r\n";
    }
    return s.str();
}
static bool writeHardware(const wchar_t* path,const std::wstring& text){
    const int size=WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,text.c_str(),int(text.size()),nullptr,0,nullptr,nullptr);
    if(size<=0)return false;
    std::string bytes(size,'\0');
    if(WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,text.c_str(),int(text.size()),bytes.data(),size,nullptr,nullptr)!=size)return false;
    std::ofstream file(path,std::ios::binary);
    file.write("\xEF\xBB\xBF",3);file.write(bytes.data(),size);file.close();
    return bool(file);
}
static void saveHardware(HWND owner){
    const auto snapshot=compatibility(live);
    wchar_t path[MAX_PATH]=L"UnifiedTuner-hardware.txt";
    OPENFILENAMEW dialog{sizeof(OPENFILENAMEW)};
    dialog.hwndOwner=owner;dialog.lpstrFile=path;dialog.nMaxFile=MAX_PATH;
    dialog.lpstrFilter=L"Text\0*.txt\0";dialog.lpstrDefExt=L"txt";
    dialog.Flags=OFN_PATHMUSTEXIST|OFN_OVERWRITEPROMPT|OFN_NOCHANGEDIR;
    if(!GetSaveFileNameW(&dialog))return;
    if(!writeHardware(path,snapshot))MessageBoxW(owner,tr(L"Export failed",L"无法写入兼容性报告",L"Ошибка экспорта"),L"Unified Tuner",MB_ICONWARNING);
}
static void adapterList(){
    const bool layout=g_pickGpu!=live.needsPicker();
    g_pickGpu=live.needsPicker();
    if(!live.gpu.empty()){
        g_gpuName=live.gpu;
        g_profile=DetectProfile(g_gpuName);
        UiSetText(g_subtitle,g_gpuName.c_str());
    }
    if(g_pickGpu){
        SendMessageW(g_adapter,CB_RESETCONTENT,0,0);
        const auto prompt=tr(L"Choose an NVIDIA GPU",L"选择 NVIDIA 显卡",L"Выберите GPU NVIDIA");
        SendMessageW(g_adapter,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(prompt));
        for(const auto& gpu:live.adapters){
            auto name=L"GPU "+std::to_wstring(gpu.index)+L"    "+gpu.name;
            if(gpu.uuid.empty())name+=tr(L"   unavailable",L"   不可选",L"   недоступно");
            SendMessageW(g_adapter,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(name.c_str()));
        }
        SendMessageW(g_adapter,CB_SETCURSEL,live.adapter==NA?0:live.adapter+1,0);
        EnableWindow(g_adapter,!session.pending() && !busy() && guard.state!=Pcf::Unverified && !closing);
    }
    if(layout){auto owner=GetParent(g_combo);UiLayout(owner);InvalidateRect(owner,nullptr,TRUE);}
}
static void render() {
    adapterList();
    Target prev=selected();
    options=Choices(live);
    // One precise NVML editor replaces the long list of duplicate integer targets.
    options.erase(std::remove_if(options.begin(),options.end(),[](Target t){return t.path==Path::NVML;}),options.end());
    static std::wstring editorDevice;
    if(!live.identity.empty() && editorDevice!=live.identity && !busy() && !session.pending()){
        editorDevice=live.identity;
        SetWindowTextW(g_nvEdit,L"");
        SetWindowTextW(g_platformEdit,L"315");
        SetWindowTextW(g_wEdit,std::to_wstring(Pcf::stockW).c_str());
        for(auto h:g_guardEdit)SetWindowTextW(h,L"0");
    }
    if(live.nvmlAvailable()){
        if(!GetWindowTextLengthW(g_nvEdit))SetWindowTextW(g_nvEdit,digits(live.request).c_str());
        options.push_back(direct);
    }
    if((Pcf::supported(live) && !session.pending()) || busy() || guard.state==Pcf::Unverified)
        options.insert(options.begin(),custom);
    UiComboMessage(g_combo,CB_RESETCONTENT,0,0);
    int pick=0;
    for(size_t i=0;i<options.size();++i) {
        Target t=options[i];
        auto label=(t.path==Path::HP?L"HP OMEN    /    ":L"NVML    /    ")+title(t);
        if(t==custom)label=tr(L"Custom watts   /   PCF",L"自定义功耗   /   PCF",L"Мощность   /   PCF");
        else if(t==direct)label=tr(L"Custom watts   /   NVML",L"自定义功耗   /   NVML",L"Мощность   /   NVML");
        else if(t==live.current(t.path)) {
            label+=tr(L"   ·   Current",L"   ·   当前",L"   ·   Сейчас");
            if(prev.path==Path::None && options.front().path!=Path::None && (t.path==Path::HP || live.hp==NA)) pick=int(i);
        }
        if(prev==t || (session.pending() && (t==session.last || (t==direct && session.last.path==Path::NVML)))) pick=int(i);
        UiComboMessage(g_combo,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(label.c_str()));
    }
    if(options.empty()) UiComboMessage(g_combo,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(
        tr(L"Read only",L"当前仅可监控",L"Только чтение")));
    SendMessageW(g_combo,CB_SETCURSEL,pick,0);
    EnableWindow(g_combo,!options.empty());
    UiSetText(g_state,(busy() || guard.state==Pcf::Unverified)?status().c_str():!live.ac?tr(L"Battery · read only",L"电池供电 · 只读",L"Батарея · чтение"):
        options.empty()?tr(L"User mode · monitor",L"用户态 · 只读监控",L"Мониторинг"):
        session.pending()?tr(L"User mode · changed",L"用户态 · 已更改",L"Профиль изменён"):
        tr(L"User mode · ready",L"用户态 · 就绪",L"Готово"));
    UiSetText(g_label,tr(L"Power control",L"功耗调节",L"Мощность"));
    UiSetText(g_restore,restoreLabel());
    UiSetText(g_restart,tr(L"Legacy driver mode",L"旧版驱动模式",L"Режим драйвера"));
    UiSetText(g_exportHardware,tr(L"Export report",L"导出兼容报告",L"Экспорт"));
    UiSetText(g_driverHelp,tr(L"Mode help",L"模式说明",L"Справка"));
    UiSetText(g_summaryLabel[0],tr(L"Active limit",L"执行上限",L"Лимит"));
    UiSetText(g_summaryLabel[1],tr(L"GPU power draw",L"GPU 实际功耗",L"Мощность GPU"));
    UiSetText(g_summaryLabel[2],busy()?tr(L"Session target",L"会话目标",L"Цель"):tr(L"Selected target",L"所选目标",L"Выбор"));
    UiSetText(g_tuneTitle,tr(L"Clock offsets",L"频率与偏移",L"Разгон"));
    TuningFeedback();
    UiSetStateColor(guard.state==Pcf::Unverified?kUiDanger:!live.ac || guard.state==Pcf::Rejected?kUiWarning:kUiAccent);
    UiSetText(g_hint,session.pending() && !session.allowed(live,session.original)?
        tr(L"Check AC and profile changes. Refresh.",L"请核对供电和外部档位更改，再刷新。",L"Проверьте питание и профиль."):
        session.pending()?tr(L"Undo before changing control paths.",L"切换控制方式前请先点「恢复默认」。",L"Перед сменой режима верните настройки."):
        live.hpStatus.find(L"80041003")!=std::wstring::npos?tr(L"HP WMI denied access. Run as administrator.",L"HP WMI 拒绝访问，请使用管理员权限。",L"HP WMI требует прав администратора."):
        g_pickGpu && live.adapter==NA?tr(L"Choose a GPU in the top left.",L"请先在左上角选择要监控或调节的显卡。",L"Выберите GPU."):
        options.empty()?tr(L"No verifiable power control available.",L"未检测到可回读的功耗控制接口。",L"Нет доступных настроек."):
        tr(L"Only supported settings are listed. Verify under load.",L"档位由固件分配功耗，实际瓦数请看负载读数。",L"Проверьте мощность под нагрузкой."));
    UiSetText(g_footer,(L"Unified Tuner 4.6.3    /    "+std::wstring(tr(L"User mode",L"用户态",L"Пользовательский режим"))+L"    /    NVIDIA "+live.driver).c_str());
    std::wstringstream report;
    SYSTEMTIME stamp{};GetLocalTime(&stamp);
    wchar_t time[16]{};swprintf_s(time,L"%02u:%02u:%02u",stamp.wHour,stamp.wMinute,stamp.wSecond);
    report<<tr(L"Capability report   ",L"功能检查   ",L"Проверка   ")<<time<<L"\r\n";
    auto known=[](const std::wstring& s){return s.empty()?std::wstring(L"—"):s;};
    report<<tr(L"Board   ",L"主板   ",L"Плата   ")<<known(live.host.manufacturer)<<L"   "<<known(live.host.board)
        <<L"     BIOS  "<<known(live.host.bios)<<L"\r\n";
    report<<L"NVIDIA   "<<live.adapters.size()<<tr(L" detected    ",L" 块    ",L" GPU    ")
        <<known(live.gpu)<<L"    "<<known(live.driver)<<L"\r\n";
    report<<L"VBIOS   "<<known(live.vbios);
    if(live.pciDevice!=NA && live.pciSubsystem!=NA)
        report<<L"     PCI   "<<std::hex<<std::uppercase<<live.pciDevice<<L" / "<<live.pciSubsystem<<std::nouppercase<<std::dec;
    report<<L"\r\n";
    if(g_pickGpu)report<<tr(L"Select a GPU in the header. NVML only.",L"请在左上角选卡。多卡模式仅使用 NVML，禁用整机、频率和驱动重启。",L"Выберите GPU. Только NVML.")<<L"\r\n";
    else if(!live.host.omen())report<<tr(L"Use standard controls. No verified OEM profile.",L"未适配此主板的私有控制，按显卡报告的通用能力开放。",L"Нет профиля платы.")<<L"\r\n";
    else if(!live.omenGpu())report<<tr(L"GPU outside verified HP profile.",L"主板已识别，显卡型号未匹配此 HP 功耗方案。",L"GPU не подходит.")<<L"\r\n";
    else if(!Pcf::supported(live))report<<tr(L"PCF requires driver 621.47 and a verified GPU.",L"PCF 需要 621.47 驱动和可核验的设备身份。",L"PCF требует 621.47.")<<L"\r\n";
    else if(!live.platformBios())report<<tr(L"TPP requires BIOS F.06.",L"整机试验仅适配 BIOS F.06。",L"TPP требует BIOS F.06.")<<L"\r\n";
    if(guard.state==Pcf::Unverified)report<<tr(L"Recovery unconfirmed. Stop load and refresh.",L"恢复尚未确认。请停止负载，返回功耗页刷新。",L"Проверьте лимит.")<<L"\r\n";
    else if(!live.ac)report<<tr(L"Connect AC to adjust power.",L"当前使用电池，请接入交流电源。",L"Подключите питание.")<<L"\r\n";
    else if(busy())report<<status()<<L"\r\n";
    else if(options.empty())report<<tr(L"Power monitoring only.",L"当前仅可监控功耗。",L"Только мониторинг.")<<L"\r\n";
    else report<<tr(L"Power controls detected. Missing optional readings alone do not require a restart.",L"检测到功耗控制接口。部分可选读数缺失时，无需仅为此重启显卡。",L"Доступны настройки мощности.")<<L"\r\n";
    report<<L"PCF    "<<(Pcf::supported(live)?tr(L"Device matched",L"机型与驱动匹配",L"Совместимо"):tr(L"Not matched",L"未匹配",L"Нет"))
          <<L"      NVML    "<<(live.requestKnown()?tr(L"Request readable",L"可读请求值",L"Чтение"):tr(L"No direct writes",L"直接写入不可用",L"Без записи"))<<L"\r\n\r\n";
    report<<tr(L"User mode   /   no Nvpwr service started",L"用户态   /   不启动 Nvpwr 服务",L"Без запуска Nvpwr")<<L"\r\n";
    if(g_profile==NvpwrProfileRtx5090Laptop || g_profile==NvpwrProfileRtx5080Laptop) {
        report<<tr(L"250 W compatibility only    /    ",L"250 W 适配检查（非当前目标）    /    ",L"Проверка 250 W    /    ");
        if(live.maxMw==NA) report<<L"N/A";
        else if(live.maxMw<250000) report<<tr(L"Outside reported range",L"超出驱动报告的范围",L"Вне диапазона");
        else if(Pcf::supported(live))report<<tr(L"PCF manual test only",L"PCF 手动测试，持续负载未经验证",L"Только ручной тест PCF");
        else report<<tr(L"Load verification required",L"需验证实际负载",L"Нужна проверка");
        report<<L"\r\n";
    }
    report<<L"NVML    "<<UiWatts(live.minMw)<<L" – "<<UiWatts(live.maxMw)
          <<tr(L"    Requested  ",L"    请求值  ",L"    Запрос  ")<<UiWatts(live.request)<<L"\r\n"
          <<live.nvStatus<<L"\r\n";
    report<<tr(L"NVML default (read only)  ",L"NVML 默认值（只读）  ",L"NVML по умолчанию  ")<<UiWatts(live.defaultMw)
          <<tr(L"   NVML ceiling  ",L"   NVML 直写上限  ",L"   Лимит NVML  ")<<UiWatts((std::min)(live.maxMw,live.nvmlCeilingMw()))<<L"\r\n";
    if(!live.nvmlAvailable()){
        report<<(live.requestKnown()?tr(L"Current request outside restorable range",L"当前请求超出软件可恢复范围，直写已关闭。",L"Лимит вне диапазона"):
            !live.setter?tr(L"Missing NVML setter",L"驱动无 NVML 设置接口",L"Нет функции записи"):
            !live.hasNvmlRange()?tr(L"No valid device range",L"无法核验设备或功耗范围",L"Нет диапазона"):
            tr(L"Missing or invalid NVML request. Monitoring only.",L"未读到有效 NVML 请求值，无法确认恢复目标。",L"Нет запроса NVML"))<<L"\r\n";
    }
    if(!live.hpStatus.empty()) report<<live.hpStatus<<L"    "<<title(live.current(Path::HP))<<L"\r\n";
    if(live.identity.empty()) report<<tr(L"GPU identity unavailable. Read only.",L"无法确认 GPU 身份，仅读取。",L"Нет идентификатора GPU.")<<L"\r\n";
    if(session.pending()) report<<tr(L"Session baseline  ",L"本次初始值  ",L"Исходное  ")<<title(session.original)<<L"\r\n";
    if(Pcf::supported(live) || guard.state!=Pcf::Idle){
        report<<L"PCF    "<<status()<<L"    /    "<<why()<<L"    rc="<<guard.rc<<L"\r\n";
        report<<tr(L"Driver thermal flags · AC and system events monitored",
            L"温控依据驱动限频标记，持续监测供电和系统事件",L"Тепловые флаги драйвера и контроль питания")<<L"\r\n";
    }
    report<<L"\r\n"<<FormatNvapiTuner(g_tuner);
    UiSetText(g_status,report.str().c_str());
    selection();
    metrics();UpdateApplyAll();
}
static void refresh(bool redraw=true) {
    samples.clear();
    live=Probe();
    if(guard.state==Pcf::Unverified && Pcf::inspect(live))guard.state=Pcf::Restored;
    session.reconcile(live);
    LogLine(L"User mode: "+live.gpu+L" "+live.driver+L" / "+live.nvStatus+L" / "+live.hpStatus+
        L" / HP "+title(live.current(Path::HP))+L" / enforced "+UiWatts(live.enforced)+L" / max "+UiWatts(live.maxMw));
    if(redraw)render();
}
// Only a manual reset discards the pending power draft. Fault recovery still retains it.
static void resetPcfDraft(){
    SetWindowTextW(g_platformEdit,L"315");
    SetWindowTextW(g_wEdit,std::to_wstring(Pcf::stockW).c_str());
    for(auto h:g_guardEdit)SetWindowTextW(h,L"0");
    customSelection();
}
static void restore(HWND hwnd){
    if(closing || guard.state==Pcf::Returning || guard.state==Pcf::Unverified)return;
    if(busy()){
        Pcf::stop();
        guard.state=Pcf::Returning;
        resetPcfDraft();
        render();
        return;
    }
    const Target choice=selected();
    if(choice==custom && !session.pending()){
        resetPcfDraft();return;
    }
    Target t=powerDefault(live,session,choice.path);
    if(t.path==Path::None){
        if(session.pending() || choice.path==Path::None)return;
        t=live.current(choice.path); // No verified default. Only discard the local draft.
    }else{
        std::wstring result;
        const bool ok=Change(session,live,t,result,true);
        LogLine(L"Restore power "+title(t)+L" / "+result);
        if(!ok){
            refresh();MessageBoxW(hwnd,result.c_str(),L"Unified Tuner",MB_ICONWARNING);return;
        }
    }
    // Align the visible selection as well, so Apply all cannot replay the old target.
    if(t.path==Path::NVML && t.value!=NA)SetWindowTextW(g_nvEdit,digits(t.value).c_str());
    const Target pick=t.path==Path::NVML?direct:t;
    for(size_t i=0;i<options.size();++i)if(options[i]==pick){
        SendMessageW(g_combo,CB_SETCURSEL,i,0);break;
    }
    refresh();
}
static void legacyLabels() {
    showControls(false);
    UiDraft(0,false);
    UiSetText(g_limits,L"");
    options.clear();
    samples.clear();g_legacyPowerReady=false;
    UiComboMessage(g_combo,CB_RESETCONTENT,0,0);
    g_targets.clear();
    EnableWindow(g_combo,TRUE);
    EnableWindow(g_restore,FALSE);
    UiSetText(g_restart,L"Restart helper");
    UiSetText(g_driverHelp,tr(L"User mode",L"返回用户态",L"Без драйвера"));
    UiSetText(g_label,L"Target power");
    UiSetText(g_restore,restoreLabel());
    UiSetText(g_summaryLabel[1],L"OEM baseline");
    UiSetText(g_summaryLabel[2],L"Selected target");
    UiSetText(g_summaryHint[0],L"Readback from driver");
    UiSetText(g_summaryHint[1],L"Factory power limit");
    UiSetText(g_summaryHint[2],L"Pending selection");
    UiSetText(g_summaryValue[2],L"N/A");
    UiSetText(g_note,L"Experimental targets require validation on your device.");
    UiSetText(g_hint,L"Verify the selected limit before applying.");
    UiSetText(g_footer,L"Unified Tuner 4.6.3    /    Legacy driver mode");
}
}
