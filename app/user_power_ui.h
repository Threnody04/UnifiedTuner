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
    if(len!=3 && len!=5)return 0;
    unsigned w=0;
    for(int i=0;i<3;++i){
        if(text[i]<L'0' || text[i]>L'9')return 0;
        w=w*10+unsigned(text[i]-L'0');
    }
    unsigned mw=w*1000;
    if(len==5){
        if((text[3]!=L'.' && text[3]!=L',') || text[4]<L'0' || text[4]>L'9')return 0;
        mw+=100*unsigned(text[4]-L'0');
    }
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
    wchar_t b[8]{};GetWindowTextW(g_nvEdit,b,8);
    const std::wstring s=b;
    const auto pos=s.find_first_of(L".,");
    if(s.empty() || s.size()>5 || s.find_first_not_of(L"0123456789.,")!=std::wstring::npos ||
        (pos!=std::wstring::npos && (!pos || pos+2!=s.size() || s.back()<L'0' || s.back()>L'9')))return 0;
    return unsigned(wcstoul(b,nullptr,10))*1000+(pos==std::wstring::npos?0u:unsigned(s.back()-L'0')*100);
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
    case Pcf::Supply:return tr(L"Check power / HW",L"供电或硬件异常",L"Питание или сбой");
    case Pcf::SampleFault:case Pcf::Stale:return tr(L"Telemetry lost",L"采样异常",L"Сбой датчика");
    case Pcf::Driver:return tr(L"Driver rejected request",L"驱动接口不可用或拒绝请求",L"Отказ драйвера");
    case Pcf::Conflict:return tr(L"Another session",L"其他会话占用",L"Другая сессия");
    case Pcf::OverPower:return tr(L"Power exceeded",L"功耗超出预期",L"Превышение мощности");
    case Pcf::Deadline:return tr(L"Time limit reached",L"定时结束",L"Таймер");
    case Pcf::UserTemp:return tr(L"Temperature target",L"达到自定义温度",L"Порог температуры");
    case Pcf::WorkerLost:return tr(L"Monitor exited",L"保护进程意外退出",L"Монитор завершён");
    default:return L"PCF";
    }
}
static std::wstring status(){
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
    UiDraft(0,staged || (!running && guard.state!=Pcf::Unverified && (w!=175000 || !valid || guards.minutes || guards.celsius)));
    const bool ok=valid && Pcf::readyMw(live,w);
    for(auto h:{g_guardEdit[0],g_guardEdit[1]})EnableWindow(h,!running && !blocked);
    EnableWindow(g_step[0],!running && !blocked && w>150000);
    EnableWindow(g_step[1],!running && !blocked && w && w<250000);
    EnableWindow(g_restore,running && guard.state!=Pcf::Returning);
    EnableWindow(g_combo,!running && !blocked);
    EnableWindow(g_restart,!running && !blocked);
    EnableWindow(g_restartNvidia,!running && !blocked);
    EnableWindow(g_refresh,!running);
    for(HWND h:{g_wSlider,g_wEdit,g_quick[0],g_quick[1],g_quick[2],g_quick[3]})EnableWindow(h,!running && !blocked);
    UiSetText(g_restore,tr(L"Restore 175 W",L"恢复 175 W",L"Вернуть 175 Вт"));
    for(int i=0;i<4;i++)UiSelected(g_quick[i],w==Pcf::presets[i]*1000);
    UiSetText(g_guardTitle,staged?tr(L"Draft recovery",L"回退条件草稿",L"Черновик"):tr(L"Auto restore to 175 W",L"自动恢复 175 W",L"Возврат к 175 Вт"));
    UiSetText(g_limits,staged?(std::wstring(tr(L"Active  ",L"生效中  ",L"Сейчас  "))+activeGuards()).c_str():!valid?tr(L"Check the ranges. Use whole numbers.",L"请按范围填写整数。",L"Проверьте диапазоны."):
        !guards.minutes && !guards.celsius?tr(L"No extra conditions",L"未设置额外条件",L"Выкл."):
        tr(L"First condition met triggers recovery",L"任一条件满足时请求恢复 175 W",L"Возврат при любом условии"));
    const auto display=running?guard.target():w;
    UiSetText(g_summaryValue[2],display?(digits(display)+L" W").c_str():L"—");
    UiSetText(g_summaryHint[2],busy() || guard.state==Pcf::Unverified ? status().c_str() :
        w==175000?tr(L"PCF baseline",L"PCF 基线",L"База PCF"):tr(L"Preview · not applied",L"预览中，尚未应用",L"Предпросмотр"));
    std::wstring hint;
    if(staged)hint=tr(L"Draft only. Release before applying new power and guards.",L"输入框为草稿，恢复后再应用新功耗与回退条件。",L"Черновик. Сначала снимите лимит.");
    else if(running)hint=guard.state==Pcf::Active?tr(L"Monitoring PCF / F7 / enforced",L"监测 PCF、F7 和执行上限",L"Контроль PCF / F7 / лимита"):status();
    else if(blocked)hint=tr(L"Check limits and refresh",L"请核对实际功耗并刷新",L"Проверьте лимиты");
    else if(!valid)hint=tr(L"Check recovery settings",L"请检查右侧回退条件",L"Проверьте условия");
    else if(!w)hint=tr(L"Enter 150–250 W",L"请输入 150–250 W，最多一位小数",L"Введите 150–250 Вт");
    else if(!Pcf::inRangeMw(live,w))hint=tr(L"Outside driver range · max ",L"超出驱动范围 · 最高 ",L"Вне диапазона · макс. ")+UiWatts(live.maxMw);
    else if(!live.ac)hint=tr(L"Connect AC",L"请接入电源",L"Подключите питание");
    else if(live.enforced!=175000)hint=tr(L"175 W baseline required",L"需要先确认 175 W 基线",L"Нужно 175 Вт");
    else if(w==175000)hint=tr(L"At baseline. Select a preset or enter 150–250 W.",L"当前为基线。选择快捷档位或输入 150–250 W。",L"Выберите лимит 150–250 Вт.");
    else if(live.draw!=NA && live.draw>180000)hint=tr(L"Stop the workload and retry",L"请先停止高负载，再应用上限。",L"Остановите нагрузку");
    else if(!ok)hint=tr(L"Check sensors and limits",L"请检查传感器及限频状态",L"Проверьте датчики");
    else if(w>Pcf::manualTestAboveW*1000)hint=tr(L"Manual test · load unverified",L"手动测试 · 持续负载未经验证",L"Тест · нагрузка не проверена");
    else hint=tr(L"0.1 W steps · PCF restores to 175 W",L"输入精度 0.1 W，PCF 会话结束时尝试恢复 175 W。",L"Шаг 0,1 Вт · возврат к 175 Вт");
    if(!running && guard.reason!=Pcf::None)hint=std::wstring(why())+L"\r\n"+hint;
    UiSetText(g_hint,hint.c_str());
}
static void setWatts(unsigned w){
    if(busy())return;
    SetWindowTextW(g_wEdit,std::to_wstring(w).c_str());
    customSelection();
}
static Target selected() {
    size_t index=static_cast<size_t>(SendMessageW(g_combo,CB_GETCURSEL,0,0));
    return index<options.size()?options[index]:Target{};
}
static void selection() {
    Target choice=selected();
    showControls(choice==custom,choice==direct);
    if(g_customView){customSelection();return;}
    UiSetText(g_limits,session.pending()?(std::wstring(tr(L"Restore to  ",L"将恢复至本次初始值  ",L"Вернуть  "))+title(session.original)).c_str():L"");
    UiSetText(g_restore,tr(L"Undo",L"恢复初始值",L"Вернуть"));
    if(g_direct){
        choice.value=directMw();
        const auto range=UiWatts(live.minMw)+L" – "+UiWatts((std::min)(live.maxMw,live.nvmlCeilingMw()));
        UiSetText(g_hint,(range+tr(L"  ·  No PCF protection",L"  ·  不使用 PCF 保护",L"  ·  без PCF")).c_str());
    }else if(choice.path==Path::HP)UiSetText(g_hint,tr(L"Firmware controls actual power.",L"固件分配实际功耗，请在监控页核对。",L"Управляет прошивка."));
    UiSetText(g_summaryValue[2],g_direct && !choice.value?L"—":title(choice).c_str());
    UiSetText(g_summaryHint[2],choice.path==Path::HP?
        tr(L"HP firmware profile",L"HP 固件档位",L"Профиль HP"):
        choice.path==Path::NVML?L"NVIDIA NVML":tr(L"Monitoring only",L"只读监控",L"Мониторинг"));
    EnableWindow(g_combo,!options.empty());
    UiDraft(0,choice.path!=Path::None && !(choice==live.current(choice.path)));
    EnableWindow(g_restore,session.pending() && session.allowed(live,session.original));
    EnableWindow(g_restart,!session.pending());
    EnableWindow(g_restartNvidia,!session.pending());
}
static std::wstring eventText() {
    if(!live.events) return L"N/A";
    std::wstring result;
    if(live.reasons&0x4) result+=tr(L"Power cap ",L"功耗限制 ",L"Мощность ");
    if(live.reasons&0x60) result+=tr(L"Thermal ",L"温度限制 ",L"Нагрев ");
    if(live.reasons&0x80) result+=tr(L"Power brake ",L"外部制动 ",L"Питание ");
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
static void render() {
    bool release=busy() && guard.state!=Pcf::Returning;
    if(release!=g_showStop){
        g_showStop=release;
        UiLayout(GetParent(g_combo));InvalidateRect(GetParent(g_combo),nullptr,TRUE);
    }
    Target prev=selected();
    options=Choices(live);
    // One precise NVML editor replaces the long list of duplicate integer targets.
    options.erase(std::remove_if(options.begin(),options.end(),[](Target t){return t.path==Path::NVML;}),options.end());
    if(!live.identity.empty() && live.requestKnown() && live.request<=live.nvmlCeilingMw()){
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
    UiSetText(g_restore,tr(L"Undo",L"恢复初始值",L"Вернуть"));
    UiSetText(g_restart,tr(L"Legacy driver mode",L"旧版驱动模式",L"Режим драйвера"));
    UiSetText(g_driverHelp,tr(L"Mode help",L"模式说明",L"Справка"));
    UiSetText(g_summaryLabel[0],tr(L"Active limit",L"执行上限",L"Лимит"));
    UiSetText(g_summaryLabel[1],tr(L"GPU power draw",L"GPU 实际功耗",L"Мощность GPU"));
    UiSetText(g_summaryLabel[2],busy()?tr(L"Session target",L"会话目标",L"Цель"):tr(L"Selected target",L"所选目标",L"Выбор"));
    UiSetText(g_tuneTitle,tr(L"Clock offsets",L"频率与偏移",L"Разгон"));
    TuningFeedback();
    UiSetStateColor(guard.state==Pcf::Unverified?kUiDanger:!live.ac || guard.state==Pcf::Rejected?kUiWarning:kUiAccent);
    UiSetText(g_hint,session.pending() && !session.allowed(live,session.original)?
        tr(L"Check AC and profile changes. Refresh.",L"请核对供电和外部档位更改，再刷新。",L"Проверьте питание и профиль."):
        session.pending()?tr(L"Undo before changing control paths.",L"切换控制方式前请先恢复初始值。",L"Перед сменой режима верните настройки."):
        live.hpStatus.find(L"80041003")!=std::wstring::npos?tr(L"HP WMI denied access. Run as administrator.",L"HP WMI 拒绝访问，请使用管理员权限。",L"HP WMI требует прав администратора."):
        options.empty()?tr(L"No verifiable power control available.",L"未检测到可回读的功耗控制接口。",L"Нет доступных настроек."):
        tr(L"Only supported settings are listed. Verify under load.",L"档位由固件分配功耗，实际瓦数请看负载读数。",L"Проверьте мощность под нагрузкой."));
    UiSetText(g_footer,(L"Unified Tuner 4.3.1    /    "+std::wstring(tr(L"User mode",L"用户态",L"Пользовательский режим"))+L"    /    NVIDIA "+live.driver).c_str());
    std::wstringstream report;
    SYSTEMTIME stamp{};GetLocalTime(&stamp);
    wchar_t time[16]{};swprintf_s(time,L"%02u:%02u:%02u",stamp.wHour,stamp.wMinute,stamp.wSecond);
    report<<tr(L"Capability report   ",L"功能检查   ",L"Проверка   ")<<time<<L"\r\n";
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
    if(!live.requestKnown()) report<<tr(L"NVML watt control unavailable.",L"NVML 不支持可验证的瓦数设置。",L"Лимит NVML недоступен.")<<L"\r\n";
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
static void refresh() {
    samples.clear();
    live=Probe();
    if(guard.state==Pcf::Unverified && Pcf::inspect(live))guard.state=Pcf::Restored;
    session.reconcile(live);
    LogLine(L"User mode: "+live.gpu+L" "+live.driver+L" / "+live.nvStatus+L" / "+live.hpStatus+
        L" / HP "+title(live.current(Path::HP))+L" / enforced "+UiWatts(live.enforced)+L" / max "+UiWatts(live.maxMw));
    render();
}
static void restore(HWND hwnd){
    if(busy()){Pcf::stop();return;}
    if(guard.state==Pcf::Unverified || !session.pending())return;
    const Target t=session.original;
    if(!session.allowed(live,t)) return;
    std::wstring ask=tr(L"Apply and verify  ",L"确认应用并回读  ",L"Применить и проверить  ")+title(t)+L"?";
    if(t.path==Path::NVML)ask+=tr(L"\nNVML does not use PCF protection.",L"\nNVML 直接写入不使用 PCF 保护。",L"\nNVML без защиты PCF.");
    if(MessageBoxW(hwnd,ask.c_str(),L"Unified Tuner 4.3.1",MB_OKCANCEL|MB_DEFBUTTON2|MB_ICONQUESTION)!=IDOK) return;
    std::wstring result;
    bool ok=Change(session,live,t,result);
    LogLine(L"User power "+title(t)+L" / "+result);
    refresh();
    if(!ok) MessageBoxW(hwnd,result.c_str(),L"Unified Tuner",MB_ICONWARNING);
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
    UiSetText(g_restore,L"Restore OEM");
    UiSetText(g_summaryLabel[1],L"OEM baseline");
    UiSetText(g_summaryLabel[2],L"Selected target");
    UiSetText(g_summaryHint[0],L"Readback from driver");
    UiSetText(g_summaryHint[1],L"Factory power limit");
    UiSetText(g_summaryHint[2],L"Pending selection");
    UiSetText(g_summaryValue[2],L"N/A");
    UiSetText(g_note,L"Experimental targets require validation on your device.");
    UiSetText(g_hint,L"Verify the selected limit before applying.");
    UiSetText(g_footer,L"Unified Tuner 4.3.1    /    Legacy driver mode");
}
}
