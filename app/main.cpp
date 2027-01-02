#include <Windows.h>
#include <CommCtrl.h>
#include <winsvc.h>
#include <dxgi.h>
#include <shellapi.h>
#include <uxtheme.h>
#include <vector>
#include <algorithm>
#include <string>
#include <sstream>
#include <fstream>
#include <commdlg.h>
#include <iomanip>
#include <initializer_list>
#include <cstdlib>
#include <cerrno>
#include <cmath>
#include "curve.h"
#include "..\\shared\\nvpwr_ioctl.h"
#include "xmg_probe.h"
#include "nvapi_probe.h"
#include "nvapi_tuner.h"
#include "app_state.h"
#include "nvpwr_service.h"
#include "nvpwr_format.h"
#include "power_control.h"

#pragma comment(lib, "Comctl32.lib")
#pragma comment(lib, "Advapi32.lib")
#pragma comment(lib, "Dxgi.lib")
#pragma comment(lib, "Shell32.lib")
#pragma comment(lib, "UxTheme.lib")
#pragma comment(lib, "Dwmapi.lib")

/*
    Only UI widget handles live here. Data state (device handle, profile,
    targets, backend summaries, log path) comes from app_state.h so the service
    and power modules share one instance.
*/
static HWND g_combo = nullptr;
static HWND g_status = nullptr;
static HWND g_state = nullptr;
static bool g_legacyPowerReady=false;
static HWND g_restore = nullptr;
static HWND g_refresh = nullptr;
static HWND g_restart = nullptr;
static HWND g_driverHelp = nullptr;
static HWND g_adapter=nullptr,g_exportHardware=nullptr;
static bool g_pickGpu=false;
static ULONG DetectProfile(const std::wstring& name);
static HWND g_restartNvidia = nullptr;
static HWND g_step[2]{},g_guardEdit[2]{},g_guardLabel[2]{},g_guardTitle{},g_guardHelp{},g_sampleTitle{},g_nvEdit{};
static HWND g_ocSlider[2]{},g_ocCurrent[2]{},g_advanced{},g_advHelp{},g_discard{},g_curveLink{};
static bool g_direct=false;
static HWND g_platformEdit{},g_platformLabel{},g_platformNote{},g_platformSlider{},g_platformUnit{},g_platformStep[2]{};
static bool g_curveMode=false,g_restoreOffsets=false;
static HWND g_applyAll{},g_curveToggle{},g_popup{};
static void UpdateApplyAll();
static bool OffsetSupported(int i){
    const bool support[]={g_tuner.CoreMHz.Supported,g_tuner.MemoryMHz.Supported,g_tuner.XbarWritable,
        g_tuner.MsvddWritable,g_tuner.NvvddMv.Supported,g_tuner.RatioWritable};
    return support[i];
}
static bool OffsetEditable(int i){return (!g_curveMode || i==1) && OffsetSupported(i);}
static HWND g_nav[6]{},g_panel{},g_tuneNote{},g_limits{},g_trayHint{};
static unsigned g_page=0;
// Page 2 is a child of Diagnostics. Keyboard order follows the visible tabs.
static constexpr unsigned mainPages[]={0,1,3,4,5};
static unsigned activeTab(){return g_page==2?5:g_page;}
static bool g_legacyMode=false,g_legacyTargetSelected=false;
static void Navigate(HWND hwnd,unsigned page);
static void TuningFeedback();
static bool g_pendingEdits=false;
static HWND g_tuningInfo = nullptr;
static HWND g_wSlider=nullptr,g_wEdit=nullptr,g_wUnit=nullptr,g_quick[4]{};
static bool g_customView=false;

// Unified OC controls. They live here (before ui_theme.h) so the DPI/layout
// layer can rescale them together with the power controls.
static HWND g_tuneTitle = nullptr;
static HWND g_tuneLabel[6]{};
static HWND g_tuneEdit[6]{};
static HWND g_tuneRange[6]{};
static HWND g_tuneReset = nullptr;

/* Logging, file location and the driver service lifecycle live in
   nvpwr_service.cpp so this file stays UI-only. */

namespace CpuUi {
static HWND edit[4]{},slider[4]{},text[25]{};
static void layout(bool visible,int margin,int inner,int height);
}
namespace Perf { static HWND fields[2]{}; }
#include "ui_theme.h"
static bool ReadEditLong(HWND h,LONG& value);
#include "user_power_ui.h"
#include "tray.h"


static std::wstring DetectNvidiaGpuName()
{
    IDXGIFactory1* factory = nullptr;
    if (FAILED(CreateDXGIFactory1(__uuidof(IDXGIFactory1), reinterpret_cast<void**>(&factory))))
        return L"Unknown NVIDIA GPU";

    std::wstring result = L"Unknown NVIDIA GPU";
    for (UINT i = 0;; ++i) {
        IDXGIAdapter1* adapter = nullptr;
        if (factory->EnumAdapters1(i, &adapter) == DXGI_ERROR_NOT_FOUND) break;
        if (!adapter) continue;
        DXGI_ADAPTER_DESC1 d{};
        if (SUCCEEDED(adapter->GetDesc1(&d)) && d.VendorId == 0x10DE) {
            result = d.Description;
            adapter->Release();
            break;
        }
        adapter->Release();
    }
    factory->Release();
    return result;
}

/*
    UI profile selection is intentionally name-based and is NOT the security
    boundary. The kernel still validates the live OEM baseline and exact 616.92
    KMD layout before accepting a target. This keeps a spoofed/odd adapter name
    from being sufficient to authorize a high-power profile.
*/
static ULONG DetectProfile(const std::wstring& name)
{
    // Order matters: 5070 Ti must be matched before the generic 5070 profile.
    if (name.find(L"RTX 5070 Ti Laptop") != std::wstring::npos) return NvpwrProfileRtx5070TiLaptop;
    if (name.find(L"RTX 5050 Laptop") != std::wstring::npos) return NvpwrProfileRtx5050Laptop;
    if (name.find(L"RTX 5060 Laptop") != std::wstring::npos) return NvpwrProfileRtx5060Laptop;
    if (name.find(L"RTX 5070 Laptop") != std::wstring::npos) return NvpwrProfileRtx5070Laptop;
    if (name.find(L"RTX 5080 Laptop") != std::wstring::npos) return NvpwrProfileRtx5080Laptop;
    if (name.find(L"RTX 5090 Laptop") != std::wstring::npos) return NvpwrProfileRtx5090Laptop;

    // 40 Series Laptop GPUs (Ada Lovelace)
    if (name.find(L"RTX 4090 Laptop") != std::wstring::npos || name.find(L"RTX 4090 Mobile") != std::wstring::npos) return NvpwrProfileRtx4090Laptop;
    if (name.find(L"RTX 4080 Laptop") != std::wstring::npos || name.find(L"RTX 4080 Mobile") != std::wstring::npos) return NvpwrProfileRtx4080Laptop;
    if (name.find(L"RTX 4070 Laptop") != std::wstring::npos || name.find(L"RTX 4070 Mobile") != std::wstring::npos) return NvpwrProfileRtx4070Laptop;
    if (name.find(L"RTX 4060 Laptop") != std::wstring::npos || name.find(L"RTX 4060 Mobile") != std::wstring::npos) return NvpwrProfileRtx4060Laptop;
    if (name.find(L"RTX 4050 Laptop") != std::wstring::npos || name.find(L"RTX 4050 Mobile") != std::wstring::npos) return NvpwrProfileRtx4050Laptop;

    return NvpwrProfileUnknown;
}

static const wchar_t* ProfileName(ULONG p)
{
    switch (p) {
    case NvpwrProfileRtx5070TiLaptop: return L"RTX 5070 Ti Laptop";
    case NvpwrProfileRtx5080Laptop: return L"RTX 5080 Laptop";
    case NvpwrProfileRtx5090Laptop: return L"RTX 5090 Laptop";
    case NvpwrProfileRtx5050Laptop: return L"RTX 5050 Laptop";
    case NvpwrProfileRtx5060Laptop: return L"RTX 5060 Laptop";
    case NvpwrProfileRtx5070Laptop: return L"RTX 5070 Laptop";
    case NvpwrProfileRtx4090Laptop: return L"RTX 4090 Laptop";
    case NvpwrProfileRtx4080Laptop: return L"RTX 4080 Laptop";
    case NvpwrProfileRtx4070Laptop: return L"RTX 4070 Laptop";
    case NvpwrProfileRtx4060Laptop: return L"RTX 4060 Laptop";
    case NvpwrProfileRtx4050Laptop: return L"RTX 4050 Laptop";
    default: return L"Unsupported / unknown";
    }
}

static bool AllowSeparateMsvdd()
{
    return g_profile == NvpwrProfileRtx5070TiLaptop ||
        g_profile == NvpwrProfileRtx5080Laptop ||
        g_profile == NvpwrProfileRtx5090Laptop;
}

/* Xmg250MatchesSelectedProfile() moved to app_state.h so the power layer and the
   target list answer that question identically. */

static void PopulateTargets(const NVPWR_STATUS& s)
{
    if (!g_combo) return;
    UiComboMessage(g_combo, CB_RESETCONTENT, 0, 0);
    g_targets.clear();g_legacyTargetSelected=false;

    ULONG stockW = s.OemBaseline ? (s.OemBaseline / 1000u) :
        ((s.State == NvpwrStateStockBaseline && s.UpperBoundary != 0) ? (s.UpperBoundary / 1000u) : 0u);
    if (stockW) g_oemBaselineWatts = stockW;

    wchar_t b[96];
    if (g_oemBaselineWatts)
        swprintf_s(b, L"OEM stock — %lu W", g_oemBaselineWatts);
    else
        swprintf_s(b, L"OEM stock");
    UiComboMessage(g_combo, CB_ADDSTRING, 0, (LPARAM)b);
    g_targets.push_back(0); /* 0 means Restore stock */

    if (g_profile == NvpwrProfileRtx5050Laptop ||
        g_profile == NvpwrProfileRtx5060Laptop ||
        g_profile == NvpwrProfileRtx5070Laptop) {
        /*
            LOW-POWER BLACKWELL LAPTOP PROFILE
            WHERE: RTX 5050 / 5060 / 5070 Laptop.
            WHAT: OEM 115 W is represented by the first "OEM stock" entry;
                  only 120..140 W need an explicit power-policy transition.
            WHY: selecting the OEM value should never rewrite an already-correct
                 stock state.  The kernel still requires an exact 115 W OEM
                 ceiling before it accepts any of these experimental targets.
        */
        for (ULONG w = 120; w <= 140; w += 5) {
            swprintf_s(b, L"%lu W — EXPERIMENTAL", w);
            UiComboMessage(g_combo, CB_ADDSTRING, 0, (LPARAM)b);
            g_targets.push_back(w);
        }
    } else if (g_profile == NvpwrProfileRtx5070TiLaptop) {
        for (ULONG w = 145; w <= 180; w += 5) {
            if (w <= 160) swprintf_s(b, L"%lu W%s", w, (w == 145 || w == 150 || w == 160) ? L" — verified" : L"");
            else swprintf_s(b, L"%lu W — EXPERIMENTAL", w);
            UiComboMessage(g_combo, CB_ADDSTRING, 0, (LPARAM)b);
            g_targets.push_back(w);
        }
    } else if (g_profile == NvpwrProfileRtx5080Laptop || g_profile == NvpwrProfileRtx5090Laptop) {
        for (ULONG w = 175; w <= 250; w += 5) {
            swprintf_s(b, L"%lu W — Nvpwr experimental", w);
            UiComboMessage(g_combo, CB_ADDSTRING, 0, (LPARAM)b);
            g_targets.push_back(w);
        }
        if (Xmg250MatchesSelectedProfile()) {
            swprintf_s(b, L"250 W — COHERENT 19-TARGET (XMG v8)");
            UiComboMessage(g_combo, CB_ADDSTRING, 0, (LPARAM)b);
            g_targets.push_back(kXmgCoherent250Sentinel);
        }
    } else if (g_profile == NvpwrProfileRtx4090Laptop) {
        /*
            RTX 4090 LAPTOP PROFILE
            Stock factory limit: typically 150..175 W (e.g. 150 W + 25 W Dynamic Boost).
            Balanced/quiet OEM profiles may start at 130 W or 140 W.
            Target range: 150..250 W step 5.
        */
        for (ULONG w = 150; w <= 250; w += 5) {
            if (w <= 175) swprintf_s(b, L"%lu W%s", w, (w == 150 || w == 175) ? L" — OEM range" : L"");
            else swprintf_s(b, L"%lu W — UNLOCKED", w);
            UiComboMessage(g_combo, CB_ADDSTRING, 0, (LPARAM)b);
            g_targets.push_back(w);
        }
    } else if (g_profile == NvpwrProfileRtx4080Laptop) {
        for (ULONG w = 150; w <= 225; w += 5) {
            if (w <= 175) swprintf_s(b, L"%lu W%s", w, (w == 150 || w == 175) ? L" — OEM range" : L"");
            else swprintf_s(b, L"%lu W — UNLOCKED", w);
            UiComboMessage(g_combo, CB_ADDSTRING, 0, (LPARAM)b);
            g_targets.push_back(w);
        }
    } else if (g_profile == NvpwrProfileRtx4060Laptop || g_profile == NvpwrProfileRtx4070Laptop) {
        for (ULONG w = 120; w <= 150; w += 5) {
            if (w <= 140) swprintf_s(b, L"%lu W%s", w, (w == 140) ? L" — OEM max" : L"");
            else swprintf_s(b, L"%lu W — UNLOCKED", w);
            UiComboMessage(g_combo, CB_ADDSTRING, 0, (LPARAM)b);
            g_targets.push_back(w);
        }
    } else if (g_profile == NvpwrProfileRtx4050Laptop) {
        for (ULONG w = 115; w <= 140; w += 5) {
            swprintf_s(b, L"%lu W — UNLOCKED", w);
            UiComboMessage(g_combo, CB_ADDSTRING, 0, (LPARAM)b);
            g_targets.push_back(w);
        }
    }
    UiComboMessage(g_combo, CB_SETCURSEL, 0, 0);
    LogLine(L"PopulateTargets: profile=" + std::to_wstring(g_profile) +
        L" OEM=" + std::to_wstring(g_oemBaselineWatts) +
        L" W entries=" + std::to_wstring((ULONG)g_targets.size()) +
        L" xmg250=" + std::to_wstring(Xmg250MatchesSelectedProfile() ? 1 : 0));
}

static std::wstring TuningCapabilityText()
{
    const bool xmg250 = XmgHasCoherent250Capability(g_xmg);
    std::wstringstream ss;
    /* The English text is emitted once and rendered through UiTranslate, so all
       three languages come from the phrase tables instead of parallel branches. */
    ss << L"OC: Core " << (g_tuner.CoreMHz.Supported ? L"WRITE" : L"N/A")
       << L" | Memory " << (g_tuner.MemoryMHz.Supported ? L"WRITE" : L"N/A")
       << L" | XBAR " << (g_tuner.XbarWritable ? L"WRITE" : L"N/A")
       << L" | MSVDD " << (g_tuner.MsvddWritable ? L"WRITE" : L"N/A")
       << L" | NVVDD " << (g_tuner.NvvddMv.Supported ? L"WRITE" : L"N/A")
       << L" | GPC:XBAR " << (g_tuner.RatioWritable ? L"WRITE" : L"N/A") << L"\r\n"
       << L"V/F info " << (g_tuner.VfInfoAvailable ? L"READ" : L"N/A")
       << L" | ADC/rail " << (g_tuner.AdcStatusAvailable ? L"READ" : L"N/A")
       << L" | XMG coherent 250 W " << (xmg250 ? L"PASS" : L"N/A")
       << L" | 275 W LOCKED";
    return ss.str();
}

static void SetEditLong(HWND h, LONG value)
{
    if (!h) return;
    const std::wstring t = std::to_wstring(value);
    SetWindowTextW(h, t.c_str());
}

static void SetEditDouble(HWND h, double value)
{
    if (!h) return;
    wchar_t b[64]{}; swprintf_s(b, L"%.4f", value); SetWindowTextW(h, b);
}

static bool ReadEditLong(HWND h, LONG& value)
{
    wchar_t b[64]{}; GetWindowTextW(h, b, 64); wchar_t* end = nullptr;
    errno=0; long v = wcstol(b, &end, 10); if (GetWindowTextLengthW(h)>=64 || errno==ERANGE || end == b || *end != 0) return false; value = static_cast<LONG>(v); return true;
}

static bool ReadEditDouble(HWND h, double& value)
{
    wchar_t b[64]{}; GetWindowTextW(h, b, 64); wchar_t* end = nullptr;
    double v = wcstod(b, &end); if (GetWindowTextLengthW(h)>=64 || !std::isfinite(v) || end == b || *end != 0) return false; value = v; return true;
}

static void UpdateTuningControls()
{
    for(int i=0;i<2;++i){
        const auto& range=i?g_tuner.MemoryMHz:g_tuner.CoreMHz;
        EnableWindow(g_ocSlider[i],OffsetEditable(i));
        if(range.Supported){
            SendMessageW(g_ocSlider[i],TBM_SETRANGEMIN,FALSE,range.Min);
            SendMessageW(g_ocSlider[i],TBM_SETRANGEMAX,TRUE,range.Max);
            SendMessageW(g_ocSlider[i],TBM_SETPOS,TRUE,range.Current);
        }
    }
    const NvapiTuneRange ranges[3] = { g_tuner.CoreMHz, g_tuner.MemoryMHz, g_tuner.NvvddMv };
    const int mapEdit[3] = {0, 1, 4};
    for (int i = 0; i < 3; ++i) {
        const int e = mapEdit[i];
        EnableWindow(g_tuneEdit[e],OffsetEditable(e));
        if (ranges[i].Supported) {
            SetEditLong(g_tuneEdit[e], ranges[i].Current);
            std::wstring unit = (e == 4) ? L" mV" : L" MHz";
            std::wstring r = std::to_wstring(ranges[i].Min) + L" .. " + std::to_wstring(ranges[i].Max) + unit;
            UiSetText(g_tuneRange[e], r.c_str());
        } else {
            SetWindowTextW(g_tuneEdit[e], L""); UiSetText(g_tuneRange[e], L"N/A");
        }
    }
    EnableWindow(g_tuneEdit[2],OffsetEditable(2));
    if (g_tuner.XbarWritable) {
        SetEditLong(g_tuneEdit[2], g_tuner.XbarMHz);
        UiSetText(g_tuneRange[2], L"−1000 … +1000 MHz");
    } else { SetWindowTextW(g_tuneEdit[2], L""); UiSetText(g_tuneRange[2], L"N/A"); }

    EnableWindow(g_tuneEdit[3],OffsetEditable(3));
    if (g_tuner.MsvddWritable) {
        SetEditLong(g_tuneEdit[3], g_tuner.MsvddMv);
        UiSetText(g_tuneRange[3], L"−100 … +100 mV");
    } else { SetWindowTextW(g_tuneEdit[3], L""); UiSetText(g_tuneRange[3], L"N/A / profile gated"); }

    EnableWindow(g_tuneEdit[5],OffsetEditable(5));
    if (g_tuner.RatioWritable) {
        SetEditDouble(g_tuneEdit[5], g_tuner.GpcXbarRatio);
        UiSetText(g_tuneRange[5], L"0.0 .. 2.0 (U16.16)");
    } else { SetWindowTextW(g_tuneEdit[5], L""); UiSetText(g_tuneRange[5], L"N/A"); }

    const bool anything = g_tuner.CoreMHz.Supported || g_tuner.MemoryMHz.Supported ||
        g_tuner.XbarWritable || g_tuner.MsvddWritable || g_tuner.NvvddMv.Supported || g_tuner.RatioWritable;
    EnableWindow(g_tuneReset, anything && Curve::nativePending());
    TuningFeedback();
    if(g_tuneTitle){UiLayout(GetParent(g_tuneTitle));InvalidateRect(GetParent(g_tuneTitle),nullptr,FALSE);}
}

static void UpdateTuningSummary()
{
    int count=0;
    for(HWND field:g_tuneEdit) if(IsWindowEnabled(field)) ++count;
    std::wstring text=L"Tuning controls   "+std::to_wstring(count)+L" / 6";
    if(!g_legacyMode)text=std::to_wstring(count)+PowerView::tr(L" adjustable",L" 项可调",L" доступно");
    UiSetText(g_tuningInfo,text.c_str());
}

static void RefreshExternalProbes()
{
    if(!g_legacyMode) {
        if(PowerView::live.needsPicker())g_tuner={};
        else ProbeNvapiTuner(g_tuner,AllowSeparateMsvdd());
        UpdateTuningControls();
        UpdateTuningSummary();
        return;
    }
    if (g_profile == NvpwrProfileRtx5080Laptop || g_profile == NvpwrProfileRtx5090Laptop) {
        std::wstring xerr;
        if (!XmgEnsureRuntimeAvailable(xerr) && !xerr.empty())
            LogLine(L"XMG runtime lifecycle: " + xerr);
    }

    XmgRuntimeSummary xr{};
    if (XmgQueryRuntime(xr)) {
        g_xmg = xr;
        if (XmgHasCoherent250Capability(g_xmg)) {
            if (XmgIsFullTarget(g_xmg) || XmgIsLegacyCoreTarget(g_xmg))
                g_coherent250KnownApplied = true;
            else if (XmgIsFullStock(g_xmg))
                g_coherent250KnownApplied = false;
            // INVALID/MIXED preserves the last known bit fail-closed.
        }
    } else {
        // Preserve g_coherent250KnownApplied fail-closed if a previously
        // verified coherent state becomes temporarily unqueryable.
        g_xmg = xr;
    }

    RunNvapiReadOnlyProbe(g_nvapi); // legacy/raw capability details for audit log.
    ProbeNvapiTuner(g_tuner, AllowSeparateMsvdd());
    UpdateTuningControls();
    UpdateTuningSummary();

    LogLine(L"External probe: XMG present=" + std::to_wstring(g_xmg.Present ? 1 : 0) +
        L" protocol=" + std::to_wstring(g_xmg.ProtocolOk ? 1 : 0) +
        L" cap=0x" + std::to_wstring(g_xmg.CapabilityFlags) +
        L" state=" + std::to_wstring(g_xmg.StateClassification) +
        L" known250=" + std::to_wstring(g_coherent250KnownApplied ? 1 : 0));
}

/*
    Driver service lifecycle, logging and file location live in nvpwr_service.cpp.
    Power-state transitions (SendTarget / Restore* / Apply*) live in
    power_control.cpp. State naming and milliwatt formatting are shared through
    nvpwr_format.h.
*/

/* LogStatusSnapshot() and Query() moved to power_control.cpp. */

static void RenderStatus(const NVPWR_STATUS& s)
{
    ULONG baselineW = s.OemBaseline ? (s.OemBaseline / 1000u) :
        ((s.State == NvpwrStateStockBaseline && s.UpperBoundary) ? (s.UpperBoundary / 1000u) : 0u);
    const bool xmg250Now = Xmg250MatchesSelectedProfile();
    if (g_targets.empty() || g_populatedProfile != g_profile ||
        (baselineW && baselineW != g_populatedBaselineWatts) ||
        g_populatedXmg250 != xmg250Now) {
        PopulateTargets(s);
        g_populatedProfile = g_profile;
        g_populatedBaselineWatts = baselineW;
        g_populatedXmg250 = xmg250Now;
    }

    /*
        The kernel enforces a platform gate before it accepts any target. Compute
        it once here so the UI can explain a disabled Apply button instead of
        leaving the user with no reason.
    */
    BOOL profileReady = FALSE;
    ULONG gateMinW = 0, gateMaxW = 0;
    const wchar_t* gateRule = L"";
    if (g_profile == NvpwrProfileRtx5050Laptop || g_profile == NvpwrProfileRtx5060Laptop ||
        g_profile == NvpwrProfileRtx5070Laptop) {
        profileReady = (baselineW == 115); gateMinW = 120; gateMaxW = 140;
        gateRule = L"an OEM baseline of exactly 115 W";
    } else if (g_profile == NvpwrProfileRtx5070TiLaptop) {
        profileReady = (baselineW == 140); gateMinW = 145; gateMaxW = 180;
        gateRule = L"an OEM baseline of exactly 140 W";
    } else if (g_profile == NvpwrProfileRtx5080Laptop || g_profile == NvpwrProfileRtx5090Laptop) {
        profileReady = (baselineW >= 150 && baselineW <= 175); gateMinW = 175; gateMaxW = 250;
        gateRule = L"an OEM baseline between 150 W and 175 W";
    } else if (g_profile == NvpwrProfileRtx4090Laptop) {
        profileReady = (baselineW >= 115 && baselineW <= 175); gateMinW = 150; gateMaxW = 250;
        gateRule = L"an OEM baseline between 115 W and 175 W";
    } else if (g_profile == NvpwrProfileRtx4080Laptop) {
        profileReady = (baselineW >= 115 && baselineW <= 175); gateMinW = 150; gateMaxW = 225;
        gateRule = L"an OEM baseline between 115 W and 175 W";
    } else if (g_profile == NvpwrProfileRtx4070Laptop || g_profile == NvpwrProfileRtx4060Laptop) {
        profileReady = (baselineW >= 95 && baselineW <= 140); gateMinW = 120; gateMaxW = 150;
        gateRule = L"an OEM baseline between 95 W and 140 W";
    } else if (g_profile == NvpwrProfileRtx4050Laptop) {
        profileReady = (baselineW >= 75 && baselineW <= 140); gateMinW = 115; gateMaxW = 140;
        gateRule = L"an OEM baseline between 75 W and 140 W";
    }

    std::wstringstream top;
    if (XmgIsFullTarget(g_xmg) && Xmg250MatchesSelectedProfile()) {
        top << L"APPLIED — 250.0 W coherent 19-target";
    } else {
        top << StateName(s.State);
        if (s.State == NvpwrStateApplied) top << L"  —  " << W(s.AppliedTarget);
    }
    const bool unsafe=s.LastOperation.Rollback>=NVPWR_ROLLBACK_FAILED;
    UiSetText(g_state,unsafe?L"Recovery needs verification":top.str().c_str());
    std::wstring footer=L"Unified Tuner 4.6.3    /    Unified RTX Tuner    ·    x64";
    if (s.BuildTag[0]) footer+=std::wstring(L"    /    NVIDIA ")+s.BuildTag;
    UiSetText(g_footer,footer.c_str());

    ULONG baselineDisplay = s.OemBaseline ? s.OemBaseline :
        ((s.State == NvpwrStateStockBaseline) ? s.UpperBoundary : 0xFFFFFFFFu);

    std::wstringstream ss;
    ss << OperationDiagnostics(s) << top.str() << L"\r\n"
       << L"GPU:                  " << g_gpuName << L"\r\n"
       << L"Profile:              " << ProfileName(g_profile) << L"\r\n"
       << L"OEM baseline:         " << W(baselineDisplay) << L"\r\n"
       << L"Matched KMD build:    " << (s.BuildTag[0] ? s.BuildTag : L"unknown") << L"\r\n"
       << L"Resolved RVAs:        global=0x" << std::hex << std::uppercase << s.GpuGlobalRva
       << L"  boardSet=0x" << s.BoardSetFuncRva << std::dec << L"\r\n"
       << L"Detected timestamp:   0x" << std::hex << std::uppercase << s.TimeDateStamp
       << L"    image: 0x" << s.SizeOfImage << std::dec << L"\r\n\r\n"
       << L"Base / F7 input:      " << W(s.CtgpTarget) << L"\r\n"
       << L"Dynamic amount:       " << W(s.PpabAmount) << L"\r\n"
       << L"Upper ceiling:        " << W(s.UpperBoundary) << L"\r\n"
       << L"MAX effective:        " << W(s.MaxEffective) << L"\r\n"
       << L"Current effective:    " << W(s.CurrentEffective) << L"\r\n"
       << L"Current F7:           " << W(s.CurrentF7Value) << L"\r\n"
       << L"Predicted F7:         " << W(s.PredictedF7) << L"\r\n\r\n"
       << L"NVIDIA status: 0x" << std::hex << std::uppercase << s.LastNvStatus
       << L"    NTSTATUS: 0x" << (ULONG)s.LastNtStatus << std::dec << L"\r\n"
       << L"Flags init/elig/amount: " << (int)s.RootInitialized << L" / "
       << (int)s.Eligibility << L" / " << (int)s.AmountActive << L"\r\n"
       << L"--- extended policy fields (read-only) ---\r\n"
       << L"PolicyKey: 0x" << std::hex << std::uppercase << (ULONG)s.PolicyKey << std::dec
       << L"   MaxMode/Count/Src0: " << (int)s.MaxMode << L" / " << (int)s.MaxCount
       << L" / 0x" << std::hex << std::uppercase << (ULONG)s.MaxSource0 << std::dec
       << L"   CurrentMode/Count: " << (int)s.CurrentMode << L" / " << (int)s.CurrentCount << L"\r\n"
       << L"LowerBoundary: " << W(s.LowerBoundary)
       << L"   MaxSecondary: " << W(s.MaxSecondary)
       << L"   MaxSource0Value: " << W(s.MaxSource0Value) << L"\r\n"
       << L"Aux28: 0x" << std::hex << std::uppercase << s.Aux28
       << L"   Aux2C: 0x" << s.Aux2C << std::dec
       << L"   Supported: " << W(s.SupportedMin) << L" .. " << W(s.SupportedMax) << L"\r\n"
       << L"RegistryCount: " << s.RegistryCount << L"   SelectedIndex: " << s.SelectedIndex
       << L"   GpuId: 0x" << std::hex << std::uppercase << s.GpuId << std::dec;

    ss << L"\r\n" << TuningCapabilityText() << L"\r\n" << XmgFormatRuntime(g_xmg);
    if (g_lastXmgTx.Operation != 0u || !g_lastXmgTx.Error.empty())
        ss << L"\r\n" << XmgFormatTransaction(g_lastXmgTx) << L"\r\n";
    ss << FormatNvapiProbe(g_nvapi);
    ss << FormatNvapiTuner(g_tuner);
    if (baselineW > 0 && !profileReady) {
        ss << L"\r\nPower gate: this profile requires " << gateRule
           << L", but the live ceiling is " << baselineW
           << L" W. Nvpwr refuses to raise power on a platform it cannot match, so Apply stays "
           << L"disabled. The advertised range for this profile is " << gateMinW << L"-" << gateMaxW << L" W.";
    }
    UiSetText(g_status, ss.str().c_str());
    UiSummary(s.CurrentEffective, baselineDisplay, s.State);

    const BOOL readable = (s.State != NvpwrStateWrongBuild &&
        s.State != NvpwrStateModuleNotFound &&
        s.State != NvpwrStateGpuNotFound &&
        s.State != NvpwrStateContextInvalid);
    g_legacyPowerReady=readable && profileReady && !unsafe;
    EnableWindow(g_restore, readable);
}

static void Refresh(HWND owner, bool showError)
{
    if(!g_legacyMode) {
        PowerView::refresh(false);
        RefreshExternalProbes();
        PowerView::render();
        return;
    }
    std::wstring error;
    if (g_device == INVALID_HANDLE_VALUE && !BootstrapDriver(error)) {
        UiSetText(g_state, L"Power service offline");
        g_legacyPowerReady=false;
        EnableWindow(g_restore, FALSE);
        RefreshExternalProbes();
        std::wstring details = error + FormatNvapiProbe(g_nvapi) + FormatNvapiTuner(g_tuner);
        UiSetText(g_status, details.c_str());
        return;
    }
    NVPWR_STATUS s{};
    if (!Query(s, error)) {
        g_legacyPowerReady=false;
        EnableWindow(g_restore,FALSE);
        UiSetText(g_state, L"Power status error / NvAPI tuner still available");
        RefreshExternalProbes();
        std::wstring details = error + FormatNvapiProbe(g_nvapi) + FormatNvapiTuner(g_tuner);
        UiSetText(g_status, details.c_str());
        if (showError) UiMessage(owner, error.c_str(), L"Nvpwr", MB_ICONERROR);
        return;
    }
    LogStatusSnapshot(L"Refresh", s);
    RefreshExternalProbes();
    RenderStatus(s);
}

/*
    The power layer is UI-agnostic (see power_control.h). These adapters are the
    only bridge between it and the widgets: the power layer reports state/errors
    and asks for a refresh instead of touching controls directly.
*/
static HWND g_powerUiWindow = nullptr;

static void HookSetStateText(const wchar_t* text)
{
    UiSetText(g_state, text);
}

static void HookShowError(const wchar_t* text, const wchar_t* caption)
{
    UiMessage(g_powerUiWindow, text, caption, MB_ICONERROR);
}

static void HookRefreshView(bool showError)
{
    Refresh(g_powerUiWindow, showError);
}

static void HookRefreshProbes()
{
    RefreshExternalProbes();
}

static void InstallPowerUiHooks(HWND hwnd)
{
    g_powerUiWindow = hwnd;
    PowerUiHooks hooks{};
    hooks.Window = hwnd;
    hooks.SetStateText = HookSetStateText;
    hooks.ShowError = HookShowError;
    hooks.RefreshView = HookRefreshView;
    hooks.RefreshProbes = HookRefreshProbes;
    PowerSetUiHooks(hooks);
}

/* Power-state transitions (SendTarget / Restore* / Apply*) moved to
   power_control.cpp. They are UI-agnostic and reach the widgets only through
   the hooks installed by InstallPowerUiHooks(). */

// One parsed plan drives the change summary, button state and hardware request.
struct OffsetPlan {
    NvapiTuneRequest request{};
    bool valid=true,dirty[6]{};
    int available=0,changed=0;
    std::wstring details;
    OffsetPlan(){
        const auto& t=g_tuner;
        const LONG values[]={t.CoreMHz.Current,t.MemoryMHz.Current,t.XbarMHz,t.MsvddMv,t.NvvddMv.Current};
        const LONG low[]={t.CoreMHz.Min,t.MemoryMHz.Min,-1000,-100,t.NvvddMv.Min};
        const LONG high[]={t.CoreMHz.Max,t.MemoryMHz.Max,1000,100,t.NvvddMv.Max};
        const wchar_t* names[]={UiIsChinese()?L"核心":L"Core",UiIsChinese()?L"显存":L"VRAM",L"XBAR",L"MSVDD",L"NVVDD"};
        auto& q=request;
        LONG* fields[]={&q.CoreMHz,&q.MemoryMHz,&q.XbarMHz,&q.MsvddMv,&q.NvvddMv};
        bool* set[]={&q.SetCore,&q.SetMemory,&q.SetXbar,&q.SetMsvdd,&q.SetNvvdd,&q.SetRatio};
        for(int i=0;i<6;i++){
            if(!OffsetEditable(i))continue;
            ++available;
            if(i==5){
                double v{};
                if(!ReadEditDouble(g_tuneEdit[i],v) || v<0 || v>2){dirty[i]=true;valid=false;continue;}
                if(std::abs(v-t.GpcXbarRatio)<=0.000051)continue;
                q.GpcXbarRatio=v;
                wchar_t text[90]{};swprintf_s(text,L"GPC:XBAR  %.4f → %.4f\n",t.GpcXbarRatio,v);details+=text;
            }else{
                LONG v{};
                if(!ReadEditLong(g_tuneEdit[i],v) || v<low[i] || v>high[i]){dirty[i]=true;valid=false;continue;}
                if(v==values[i])continue;
                *fields[i]=v;
                details+=names[i]+std::wstring(L"  ")+std::to_wstring(values[i])+L" → "+std::to_wstring(v)+(i<3?L" MHz\n":L" mV\n");
            }
            *set[i]=dirty[i]=true;++changed;
        }
    }
};
// Keep only edited offsets. Unchanged fields must follow the new hardware readback.
static void RefreshKeepingOffsets(HWND hwnd){
    std::wstring edits[6];bool keep[6]{};
    const auto id=PowerView::live.identity;
    const OffsetPlan plan;
    if(g_pendingEdits)for(int i=0;i<6;i++){
        keep[i]=plan.dirty[i];
        if(keep[i]){
            auto& s=edits[i];s.resize(GetWindowTextLengthW(g_tuneEdit[i])+1);
            GetWindowTextW(g_tuneEdit[i],s.data(),int(s.size()));s.pop_back();
        }
    }
    Refresh(hwnd,false);
    if(!id.empty() && id==PowerView::live.identity)for(int i=0;i<6;i++)
        if(keep[i] && IsWindowEnabled(g_tuneEdit[i]))SetWindowTextW(g_tuneEdit[i],edits[i].c_str());
}
#include "perf_ui.h"
#include "cpu_ui.h"
#include "pcf_guard.h"
#include "studio.h"

static void TuningFeedback(){
    if(!g_tuneNote || !g_tuneReset)return;
    const auto& t=g_tuner;
    const OffsetPlan plan;
    const int available=plan.available,changed=plan.changed;
    const bool valid=plan.valid;
    auto changes=plan.details;
    const auto block=Studio::tuningBlock(PowerView::live,PowerView::guard,false);
    const bool blocked=block!=nullptr;
    g_pendingEdits=changed || !valid;
    UiDraft(1,g_pendingEdits || g_restoreOffsets || (g_curveMode && Studio::draft!=Studio::table.offsets()));
    EnableWindow(g_discard,g_pendingEdits || g_restoreOffsets || (g_curveMode && Studio::draft!=Studio::table.offsets()));
    for(int i=0;i<2;++i){
        const auto& range=i?t.MemoryMHz:t.CoreMHz;
        const auto line=range.Supported?Studio::txt(L"设备已读   ",L"Read   ")+std::to_wstring(range.Current)+L" MHz":L"—";
        SetWindowTextW(g_ocCurrent[i],i==0 && g_curveMode?Studio::txt(L"已锁定  ·  GPU 曲线控制",L"Locked  ·  GPU curve"):line.c_str());
    }
    EnableWindow(g_tuneReset,available && !g_pickGpu && Curve::nativePending());
    EnableWindow(g_curveToggle,!g_pickGpu);
    auto msg=blocked && (g_pendingEdits || Curve::nativePending())?block:
        !available?Studio::txt(L"当前设备没有可写的超频项目。",L"No writable tuning controls on this device."):
        !valid?Studio::txt(L"请按标注范围填写，只有比率可以使用小数。",L"Check the ranges. Only the ratio accepts decimals."):
        changed?Studio::txt(L"有待应用的更改。确认时只会列出修改过的项目。",L"Pending changes. Review the changed values before applying."):
        g_curveMode?Studio::txt(L"核心由曲线控制。保存曲线后，点击右上角「应用全部」。",L"Save the curve, then use Apply all to commit all drafts."):
        Curve::nativePending()?Studio::txt(L"已应用。恢复频率会返回本次调节前的设置。",L"Applied. Restore returns to this session’s initial values."):
        Studio::txt(L"修改会保留为草稿。请在右上角点击「应用全部」。",L"Edits stay in the draft until you use Apply all.");
    if(valid && changed && changed<=2 && !blocked && changes.size()<58){
        changes=Studio::txt(L"待应用  ",L"Pending  ")+changes;msg=changes.c_str();
    }
    if(g_restoreOffsets)msg=Studio::txt(L"待恢复初始偏移。点击「应用全部」确认。",L"Initial offsets queued. Confirm with Apply all.");
    else if(!g_pendingEdits && g_curveMode && Studio::draft!=Studio::table.offsets())
        msg=blocked?block:Studio::txt(L"曲线草稿已保存。点击「应用全部」确认。",L"Curve saved to draft. Confirm with Apply all.");
    SetWindowTextW(g_tuneNote,msg);
    {
        SetWindowTextW(g_tuneReset,g_restoreOffsets?Studio::txt(L"取消恢复",L"Cancel reset"):g_curveMode?Studio::txt(L"恢复显存",L"Reset VRAM"):Studio::txt(L"恢复偏移",L"Reset offsets"));
    }
}

#include "apply_all.h"

static void Navigate(HWND hwnd,unsigned target){
    if(target>5 || (target==2 && g_legacyMode) || g_popup || Studio::confirming || PowerView::closing)return;
    if(Studio::dragging)ReleaseCapture();
    if(target>=3 && target<=4){
        if(g_legacyMode)return;
        if(target==3)OmenCpu::read();
        Studio::page=target==4?0:target-1;
        Studio::open(hwnd);
        if(!Studio::win)return;
        Studio::selectPage(Studio::page);
        Studio::actions();
    }else{
        g_page=target;
        if(target==2){Perf::refresh();CpuUi::refresh();}
        EnableWindow(g_refresh,g_legacyMode || !PowerView::busy());
        UiLayout(hwnd);
        TuningFeedback();
    }
    for(auto h:g_nav)InvalidateRect(h,nullptr,FALSE);
    UpdateApplyAll();SetFocus(g_nav[activeTab()]);
    InvalidateRect(hwnd,nullptr,TRUE);
}

static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    if(Tray::recreated && msg==Tray::recreated){
        if(Tray::added){
            Tray::removeIcon(hwnd);
            if(!Tray::sync(hwnd))Tray::show(hwnd);
        }
        return 0;
    }
    switch (msg) {
    case Tray::callback:
        Tray::notify(hwnd,wParam,lParam);return 0;
    case WM_CREATE: {
        Tray::init(hwnd);
        LogLine(L"WM_CREATE: GUI initialization started");
        auto label=[&](const wchar_t* text)->HWND {
            HWND h=CreateWindowW(L"STATIC",L"",WS_CHILD|WS_VISIBLE,0,0,0,0,hwnd,nullptr,nullptr,nullptr);
            UiFont(h);UiSetText(h,text);return h;
        };
        g_title=label(L"Unified Tuner");UiFont(g_title,g_uiHeadingFont);
        g_subtitle=label(L"GPU power settings");
        g_adapter=CreateWindowW(WC_COMBOBOXW,L"",WS_CHILD|WS_TABSTOP|CBS_DROPDOWNLIST|CBS_OWNERDRAWFIXED|CBS_HASSTRINGS|WS_VSCROLL,
            0,0,0,0,hwnd,(HMENU)1011,nullptr,nullptr);
        SetWindowTheme(g_adapter,L"DarkMode_CFD",nullptr);
        SetWindowSubclass(g_adapter,UiComboProc,2,0);
        /* CBS_OWNERDRAWFIXED + CBS_HASSTRINGS: the drop-down is painted by
           UiDrawComboItem so the field and the popup rows get Win11 rounded
           chrome instead of the square stock control. */
        g_language=CreateWindowW(WC_COMBOBOXW,L"",WS_CHILD|WS_VISIBLE|WS_TABSTOP|CBS_DROPDOWNLIST|CBS_OWNERDRAWFIXED|CBS_HASSTRINGS,0,0,0,0,hwnd,(HMENU)(INT_PTR)1010,nullptr,nullptr);
        SendMessageW(g_language,CB_ADDSTRING,0,(LPARAM)L"English");
        SendMessageW(g_language,CB_ADDSTRING,0,(LPARAM)L"Русский");
        SendMessageW(g_language,CB_ADDSTRING,0,(LPARAM)L"简体中文");
        SendMessageW(g_language,CB_SETCURSEL,g_uiLanguage,0);UiFont(g_language);
        g_state=label(L"NVIDIA · NVML");
        SetWindowLongPtrW(g_state,GWL_STYLE,GetWindowLongPtrW(g_state,GWL_STYLE)|SS_CENTERIMAGE|SS_ENDELLIPSIS);
        SetWindowLongPtrW(g_subtitle,GWL_STYLE,GetWindowLongPtrW(g_subtitle,GWL_STYLE)|SS_CENTERIMAGE|SS_ENDELLIPSIS);
        const wchar_t* titles[]={L"Active limit",L"OEM baseline",L"Selected target"};
        const wchar_t* hints[]={L"Readback from driver",L"Factory power limit",L"Pending selection"};
        for(int i=0;i<3;++i) {
            g_summaryLabel[i]=label(titles[i]);g_summaryValue[i]=label(L"N/A");g_summaryHint[i]=label(hints[i]);
            UiFont(g_summaryValue[i],g_uiMetricFont);
        }
        g_label=label(L"Target power");
        g_hint=label(L"Verify the selected limit before applying.");
        g_combo=CreateWindowW(WC_COMBOBOXW,L"",WS_CHILD|WS_VISIBLE|WS_TABSTOP|CBS_DROPDOWNLIST|CBS_OWNERDRAWFIXED|CBS_HASSTRINGS|WS_VSCROLL,0,0,0,0,hwnd,(HMENU)1001,nullptr,nullptr);
        UiComboMessage(g_combo,CB_ADDSTRING,0,(LPARAM)L"Detecting GPU / OEM baseline...");
        UiComboMessage(g_combo,CB_SETCURSEL,0,0);UiFont(g_combo);
        g_restore=CreateWindowW(L"BUTTON",L"",WS_CHILD|WS_VISIBLE|WS_TABSTOP,0,0,0,0,hwnd,(HMENU)1003,nullptr,nullptr);
        g_refresh=CreateWindowW(L"BUTTON",L"",WS_CHILD|WS_VISIBLE|WS_TABSTOP,0,0,0,0,hwnd,(HMENU)1004,nullptr,nullptr);
        g_restart=CreateWindowW(L"BUTTON",L"",WS_CHILD|WS_VISIBLE|WS_TABSTOP,0,0,0,0,hwnd,(HMENU)1005,nullptr,nullptr);
        g_driverHelp=CreateWindowW(L"BUTTON",L"",WS_CHILD|WS_VISIBLE|WS_TABSTOP,0,0,0,0,hwnd,(HMENU)1006,nullptr,nullptr);
        for(HWND control:{g_restore,g_refresh,g_restart,g_driverHelp})UiFont(control);
        UiSetText(g_restore,PowerView::restoreLabel());UiSetText(g_refresh,L"Refresh");
        UiSetText(g_restart,L"Restart helper");UiSetText(g_driverHelp,L"Driver help");

        for(int i=0;i<6;i++){
            g_nav[i]=CreateWindowW(L"BUTTON",L"",WS_CHILD|WS_VISIBLE|WS_TABSTOP,0,0,0,0,hwnd,(HMENU)(INT_PTR)(1300+i),nullptr,nullptr);
            UiAttachButton(g_nav[i]);
        }
        g_tuneNote=label(L"");g_limits=label(L"");g_trayHint=label(L"");
        SetWindowLongPtrW(g_trayHint,GWL_STYLE,GetWindowLongPtrW(g_trayHint,GWL_STYLE)|SS_RIGHT);
        auto action=[&](int id,const wchar_t* text){
            HWND b=CreateWindowW(L"BUTTON",text,WS_CHILD|WS_TABSTOP,0,0,0,0,hwnd,(HMENU)(INT_PTR)id,nullptr,nullptr);
            UiAttachButton(b);return b;
        };
        auto entry=[&](int id,const wchar_t* text){
            HWND box=CreateWindowW(L"EDIT",text,WS_CHILD|WS_TABSTOP|ES_CENTER|ES_AUTOHSCROLL,0,0,0,0,hwnd,(HMENU)(INT_PTR)id,nullptr,nullptr);
            SendMessageW(box,EM_SETLIMITTEXT,5,0);return box;
        };
        g_guardTitle=label(L"");g_guardHelp=label(L"");g_sampleTitle=label(L"");
        g_advanced=label(L"");g_advHelp=label(L"");
        for(int i=0;i<2;i++){
            g_step[i]=action(1220+i,i?L"+ 0.1":L"− 0.1");
            g_guardLabel[i]=label(L"");g_guardEdit[i]=entry(1222+i,L"0");
            g_ocCurrent[i]=label(L"");
            g_ocSlider[i]=CreateWindowW(TRACKBAR_CLASSW,L"",WS_CHILD|WS_TABSTOP|TBS_NOTICKS,0,0,0,0,hwnd,(HMENU)(INT_PTR)(1120+i),nullptr,nullptr);
            SetWindowTheme(g_ocSlider[i],L"DarkMode_Explorer",nullptr);
        }
        g_nvEdit=entry(1224,L"");
        auto powerSlider=[&](int id,int low,int high,int initial,const wchar_t* name){
            HWND slider=CreateWindowW(TRACKBAR_CLASSW,name,WS_CHILD|WS_TABSTOP|TBS_NOTICKS|TBS_BOTH,0,0,0,0,hwnd,(HMENU)(INT_PTR)id,nullptr,nullptr);
            SendMessageW(slider,TBM_SETRANGE,TRUE,MAKELONG(low,high));
            SendMessageW(slider,TBM_SETPAGESIZE,0,5);
            SendMessageW(slider,TBM_SETPOS,TRUE,initial);
            SetWindowTheme(slider,L"DarkMode_Explorer",nullptr);
            return slider;
        };
        Cpu::begin();
        for(int i=0;i<25;++i)CpuUi::text[i]=label(L"");
        for(int i=0;i<4;++i){
            CpuUi::slider[i]=powerSlider(1400+i,Cpu::CpuLimits::low[i],Cpu::CpuLimits::high[i],
                Cpu::CpuLimits::low[i],CpuUi::names[i]);
            CpuUi::edit[i]=entry(1410+i,L"");
        }
        CpuUi::discard=action(1420,L"");CpuUi::reset=action(1421,L"");CpuUi::backend=action(1422,L"");
        Perf::create(hwnd,label,action,entry);
        g_platformSlider=powerSlider(1226,Pcf::platformBase/1000,Pcf::platformMax/1000,Pcf::platformBase/1000,L"TPP (W)");
        g_platformUnit=label(L"W");
        g_platformStep[0]=action(1227,L"− 1");g_platformStep[1]=action(1228,L"+ 1");
        g_platformEdit=entry(1225,L"315");g_platformLabel=label(L"");g_platformNote=label(L"");
        g_discard=action(1122,L"");g_curveLink=action(1123,L"");
        g_curveToggle=action(1124,L"");g_applyAll=action(1125,L"");
        Studio::caption();
        g_tuneTitle=label(L"RTX tuning");
        const wchar_t* tuneNames[]={L"Core offset",L"Memory offset",L"XBAR offset",L"MSVDD offset",L"NVVDD offset",L"GPC:XBAR ratio"};
        for(int i=0;i<6;++i) {
            g_tuneLabel[i]=label(tuneNames[i]);
            g_tuneEdit[i]=CreateWindowExW(0,L"EDIT",L"",WS_CHILD|WS_VISIBLE|WS_TABSTOP|ES_AUTOHSCROLL,0,0,0,0,hwnd,(HMENU)(INT_PTR)(1110+i),nullptr,nullptr);
            UiFont(g_tuneEdit[i]);
            g_tuneRange[i]=label(L"N/A");
        }
        g_tuneReset=CreateWindowW(L"BUTTON",L"",WS_CHILD|WS_VISIBLE|WS_TABSTOP,0,0,0,0,hwnd,(HMENU)1101,nullptr,nullptr);
        g_restartNvidia=CreateWindowW(L"BUTTON",L"",WS_CHILD|WS_VISIBLE|WS_TABSTOP,0,0,0,0,hwnd,(HMENU)1007,nullptr,nullptr);
        UiFont(g_tuneReset);UiFont(g_restartNvidia);
        UiSetText(g_tuneReset,L"Reset tuning");UiSetText(g_restartNvidia,L"Restart GPU");
        EnableWindow(g_tuneReset,FALSE);

        /* Flat owner-drawn chrome: rounded fills with hover/pressed states. */
        for(HWND button:{g_restore,g_refresh,g_restart,g_driverHelp,g_tuneReset,g_restartNvidia})
            UiAttachButton(button);

        g_wSlider=powerSlider(1200,Pcf::floorW,Pcf::topW,Pcf::stockW,L"GPU (W)");
        g_wEdit=CreateWindowW(L"EDIT",std::to_wstring(Pcf::stockW).c_str(),WS_CHILD|WS_TABSTOP|ES_CENTER,0,0,0,0,hwnd,(HMENU)1201,nullptr,nullptr);
        SendMessageW(g_wEdit,EM_SETLIMITTEXT,7,0);
        g_wUnit=label(L"W");ShowWindow(g_wUnit,SW_HIDE);
        for(int i=0;i<4;++i){
            g_quick[i]=CreateWindowW(L"BUTTON",L"",
                WS_CHILD|WS_TABSTOP,0,0,0,0,hwnd,(HMENU)(INT_PTR)(1210+i),nullptr,nullptr);
            UiAttachButton(g_quick[i]);
        }
        g_details=label(L"System diagnostics");
        g_exportHardware=action(1012,L"");
        g_status=CreateWindowExW(0,L"EDIT",L"",WS_CHILD|WS_VISIBLE|WS_TABSTOP|ES_MULTILINE|ES_READONLY|ES_AUTOVSCROLL|WS_VSCROLL,0,0,0,0,hwnd,nullptr,nullptr,nullptr);UiFont(g_status);
        g_note=label(L"Experimental targets require validation on your device.");
        g_tuningInfo=label(L"Running capability probes...");
        SetWindowLongPtrW(g_tuningInfo,GWL_STYLE,GetWindowLongPtrW(g_tuningInfo,GWL_STYLE)|SS_RIGHT);
        g_footer=label(L"Unified Tuner 4.6.3    /    Unified RTX Tuner    ·    x64");
        SetWindowSubclass(g_language,UiComboProc,2,0);
        SetWindowSubclass(g_combo,UiComboProc,2,0);
        UiLayout(hwnd);
        UiApplyFonts();

        /* Ask the visual styles engine for dark combo/scrollbar chrome so the
           standard controls do not stay light against the dark surface. */
        if(g_combo) SetWindowTheme(g_combo,L"DarkMode_CFD",nullptr);
        if(g_status) SetWindowTheme(g_status,L"DarkMode_Explorer",nullptr);
        if(g_language) SetWindowTheme(g_language,L"DarkMode_CFD",nullptr);
        for(HWND control:{g_tuneEdit[0],g_tuneEdit[1],g_tuneEdit[2],g_tuneEdit[3],g_tuneEdit[4],g_tuneEdit[5]})
            if(control) SetWindowTheme(control,L"DarkMode_Explorer",nullptr);

        /* Win11 frame: rounded corners + dark caption. Re-applied after the
           window is shown as well, because some builds ignore it this early. */
        UiApplyWindowChrome(hwnd);

        InstallPowerUiHooks(hwnd);

        g_gpuName = DetectNvidiaGpuName();
        g_profile = DetectProfile(g_gpuName);
        LogLine(L"GPU detection: name='" + g_gpuName + L"' profile=" + std::to_wstring(g_profile));
        UiSetText(g_subtitle,g_gpuName.c_str());

        Refresh(hwnd,false);UpdateApplyAll();
        if(!SetTimer(hwnd,PowerView::timer,1000,nullptr))return -1;
        return 0;
    }
    case WM_HSCROLL:
        for(int i=0;i<4;++i)if(reinterpret_cast<HWND>(lParam)==CpuUi::slider[i] && g_page==2 && IsWindowEnabled(CpuUi::slider[i])){
            SetEditLong(CpuUi::edit[i],LONG(SendMessageW(CpuUi::slider[i],TBM_GETPOS,0,0)));return 0;
        }
        if(reinterpret_cast<HWND>(lParam)==g_platformSlider && g_customView && IsWindowEnabled(g_platformSlider) && !PowerView::busy())
            SetEditLong(g_platformEdit,LONG(SendMessageW(g_platformSlider,TBM_GETPOS,0,0)));
        for(int i=0;i<2;i++)if(OffsetEditable(i) && reinterpret_cast<HWND>(lParam)==g_ocSlider[i])
            {g_restoreOffsets=false;SetEditLong(g_tuneEdit[i],LONG(SendMessageW(g_ocSlider[i],TBM_GETPOS,0,0)));}
        if(reinterpret_cast<HWND>(lParam)==g_wSlider && (g_customView || g_direct))
            PowerView::setWatts(static_cast<unsigned>(SendMessageW(g_wSlider,TBM_GETPOS,0,0)));
        return 0;
    case WM_TIMER:

        if(wParam==PowerView::timer && !g_legacyMode && (!IsIconic(hwnd) || PowerView::busy())){
            const bool wasBusy=PowerView::busy();
            PowerView::tick();
            if(Changes::combinedChecking && PowerView::guard.state!=Pcf::Checking){
                Changes::combinedChecking=false;
                if(PowerView::guard.state!=Pcf::Active && !PowerView::closing)
                    MessageBoxW(g_popup?g_popup:hwnd,Studio::txt(L"功耗未通过核验。之前的 CPU 请求、频率或曲线仍可能生效，请检查。",
                        L"Power unverified. CPU or clock changes may remain."),L"Unified Tuner",MB_ICONWARNING);
            }
            if(wasBusy && PowerView::guard.state==Pcf::Unverified){
                // Never strand an unconfirmed recovery behind a hidden window.
                if(g_popup)Studio::closeEditor(false);
                Tray::show(hwnd);
                if(!PowerView::closing)Navigate(hwnd,0);
                if(PowerView::closing){
                    PowerView::closing=false;
                    Navigate(hwnd,0);
                    MessageBoxW(hwnd,PowerView::tr(
                        L"Could not verify the platform and GPU defaults. Exit cancelled. Stop the workload and refresh.",
                        L"未能确认平台与显卡已恢复默认，已取消退出。请停止负载并刷新检查。",
                        L"Возврат к исходным лимитам не подтверждён. Выход отменён. Остановите нагрузку и обновите данные."),
                        L"Unified Tuner 4.6.3",MB_OK|MB_ICONWARNING);
                }
            }else if(PowerView::closing && !PowerView::busy()){
                PowerView::closing=false;
                SendMessageW(hwnd,WM_CLOSE,0,0);
            }else if(Tray::added && !Tray::sync(hwnd))Tray::show(hwnd);
        }
        if(wParam==PowerView::timer){
            Cpu::sample();CpuUi::watch(Cpu::live);CpuUi::render();
            Studio::tick();
            UpdateApplyAll();
            if(g_page==1 && !g_legacyMode)TuningFeedback();
        }
        return 0;
    case WM_COMMAND:
        if(PowerView::closing || g_popup || (Studio::confirming && HIWORD(wParam)!=EN_CHANGE))return 0;
        struct UpdateAfterCommand { ~UpdateAfterCommand(){if(g_applyAll)UpdateApplyAll();} } updateAfterCommand;
        if(LOWORD(wParam)>=1430 && LOWORD(wParam)<=1439){Perf::command(hwnd,LOWORD(wParam),HIWORD(wParam));return 0;}
        if(!g_legacyMode && (PowerView::busy() || PowerView::guard.state==Pcf::Unverified) &&
           (LOWORD(wParam)==1005 || LOWORD(wParam)==1007))return 0;
        if(HIWORD(wParam)==EN_CHANGE && (LOWORD(wParam)>=1410 && LOWORD(wParam)<=1413)){
            CpuUi::changed(LOWORD(wParam)-1410);return 0;
        }
        if(LOWORD(wParam)==1422 && g_page==2 && IsWindowEnabled(CpuUi::backend)){
            CpuUi::switchBackend();return 0;
        }
        if(LOWORD(wParam)==1420 && g_page==2){
            CpuUi::discardEdits();return 0;
        }
        if(LOWORD(wParam)==1421 && g_page==2 && IsWindowEnabled(CpuUi::reset)){
            CpuUi::fill(CpuUi::direct?CpuUi::sdkInitial:CpuUi::initial,true);return 0;
        }
        if(LOWORD(wParam)>=1110 && LOWORD(wParam)<1116 && HIWORD(wParam)==EN_CHANGE){
            if(g_restoreOffsets && GetFocus()==reinterpret_cast<HWND>(lParam))g_restoreOffsets=false;
            int i=LOWORD(wParam)-1110;LONG value{};
            if(i<2 && ReadEditLong(g_tuneEdit[i],value))SendMessageW(g_ocSlider[i],TBM_SETPOS,TRUE,value);
            TuningFeedback();
        }
        if((LOWORD(wParam)==1227 || LOWORD(wParam)==1228) && HIWORD(wParam)==BN_CLICKED && g_customView && !PowerView::busy()){
            const int i=LOWORD(wParam)-1227;
            const auto total=PowerView::platformMw();
            if(total && IsWindowEnabled(g_platformStep[i]))SetEditLong(g_platformEdit,LONG(total/1000)+(i?1:-1));
            return 0;
        }
        if((LOWORD(wParam)==1220 || LOWORD(wParam)==1221) && (g_customView || g_direct) && !PowerView::busy()){
            auto box=g_direct?g_nvEdit:g_wEdit;
            auto mw=PowerView::targetMw(box);
            if(mw)SetWindowTextW(box,PowerView::digits((std::clamp)(LOWORD(wParam)==1220?mw-100:mw+100,5000u,250000u)).c_str());
            return 0;
        }
        if(HIWORD(wParam)==EN_CHANGE && ((g_customView && (LOWORD(wParam)==1222 || LOWORD(wParam)==1223 || LOWORD(wParam)==1225)) ||
            (g_direct && LOWORD(wParam)==1224))){PowerView::selection();return 0;}
        if((g_customView || g_direct) && LOWORD(wParam)>=1210 && LOWORD(wParam)<1214 && HIWORD(wParam)==BN_CLICKED){
            const auto mw=Pcf::recommendations(PowerView::live,g_direct)[LOWORD(wParam)-1210];
            if(mw && !PowerView::busy())SetWindowTextW(g_direct?g_nvEdit:g_wEdit,PowerView::digits(mw).c_str());
            return 0;
        }
        if(g_customView && LOWORD(wParam)==1201 && HIWORD(wParam)==EN_CHANGE){
            PowerView::selection();return 0;
        }
        if (LOWORD(wParam)>=1110 && LOWORD(wParam)<1116 &&
            (HIWORD(wParam)==EN_SETFOCUS || HIWORD(wParam)==EN_KILLFOCUS))
            InvalidateRect(hwnd,nullptr,FALSE);
        if (HIWORD(wParam)==CBN_CLOSEUP || HIWORD(wParam)==CBN_SELCHANGE)
            InvalidateRect(reinterpret_cast<HWND>(lParam),nullptr,FALSE);
        switch (LOWORD(wParam)) {
        case 1001:
            if(HIWORD(wParam)==CBN_SELCHANGE) {
                if(g_legacyMode){g_legacyTargetSelected=true;UiSelection();}
                else PowerView::selection();
            }
            return 0;
        case 1122:
            g_restoreOffsets=false;
            if(g_curveMode)Studio::discardCurve();
            UpdateTuningControls();UpdateApplyAll();return 0;
        case 1123:if(g_page==1 && g_curveMode)Studio::openEditor(hwnd);return 0;
        case 1124:
            if(g_page==1 && !g_legacyMode){
                if(!Studio::ensure(hwnd))return 0;
                Studio::switchMode();UiLayout(hwnd);UpdateApplyAll();InvalidateRect(hwnd,nullptr,TRUE);
            }
            return 0;
        case 1125:if(HIWORD(wParam)==BN_CLICKED)ApplyAll(hwnd);return 0;
        case 1300:case 1301:case 1302:case 1303:case 1304:case 1305:
            if(HIWORD(wParam)==BN_CLICKED && (LOWORD(wParam)!=1302 || g_page==5))Navigate(hwnd,LOWORD(wParam)-1300);
            return 0;
        case 1012:
            if(HIWORD(wParam)==BN_CLICKED && !g_legacyMode && !Studio::confirming && !g_popup)PowerView::saveHardware(hwnd);
            return 0;
        case 1011: {
            if(HIWORD(wParam)!=CBN_SELCHANGE || !g_pickGpu || g_legacyMode)return 0;
            const auto choice=SendMessageW(g_adapter,CB_GETCURSEL,0,0);
            auto& reading=PowerView::live;
            const auto cancel=[&](){SendMessageW(g_adapter,CB_SETCURSEL,reading.adapter==UserPower::NA?0:reading.adapter+1,0);};
            if(choice<=0 || unsigned(choice-1)==reading.adapter || g_popup || Studio::confirming ||
                PowerView::busy() || PowerView::session.pending() || PowerView::guard.state==Pcf::Unverified ||
                Curve::nativePending() || Studio::hasCurve() || g_restoreOffsets){cancel();return 0;}
            if((g_drafts[0] || g_drafts[1]) && MessageBoxW(hwnd,Studio::txt(
                L"切换显卡将清除未应用的草稿，已保存的方案不受影响。继续？",
                L"Switch GPU and discard unapplied edits? Saved profiles will be kept."),
                L"Unified Tuner",MB_YESNO|MB_DEFBUTTON2|MB_ICONQUESTION)!=IDYES){cancel();return 0;}
            if(!UserPower::ChooseAdapter(reading,unsigned(choice-1))){cancel();return 0;}
            g_curveMode=false;g_pendingEdits=false;
            Refresh(hwnd,false);
            if(Studio::win){Studio::loadCurve();Studio::record();Studio::hint();Studio::actions();InvalidateRect(Studio::win,nullptr,FALSE);}
            Studio::modeLabels();UiLayout(hwnd);UpdateApplyAll();
            return 0;
        }
        case 1010:
            if(HIWORD(wParam)==CBN_SELCHANGE) {
                UiLanguageChanged(hwnd);Studio::caption();Studio::reflow();
                if(!g_legacyMode) PowerView::render();
                TuningFeedback();UpdateTuningSummary();
            }
            return 0;
        case 1002:case 1100:return 0; // Old per-page apply IDs are inert.
        case 1003:
            if(g_page!=0 || HIWORD(wParam)!=BN_CLICKED || !IsWindowEnabled(g_restore) || Studio::confirming || g_popup)return 0;
            if(!g_legacyMode) { PowerView::restore(hwnd);UpdateApplyAll();return 0; }
            g_legacyTargetSelected=false;
            LogLine(L"UI Restore OEM clicked");
            if(RestoreStock()){UiComboMessage(g_combo,CB_SETCURSEL,0,0);UiSelection();}
            return 0;
        case 1004:
            if(!g_legacyMode){
                if(g_page==2){Perf::refresh();CpuUi::refresh(true);Cpu::sample();UiLayout(hwnd);InvalidateRect(hwnd,nullptr,TRUE);return 0;}
                if(PowerView::busy())return 0;
                if(g_page==3){OmenCpu::read();if(Studio::Monitor::mode==5)Studio::Monitor::readPolicy();}
                const bool reloadCurve=Studio::win && (g_page==1 || Studio::identity!=PowerView::live.identity);
                if(reloadCurve && Studio::draft!=Studio::table.offsets() && MessageBoxW(hwnd,Studio::txt(
                    L"重新读取会替换曲线草稿。继续？",L"Reload and replace the curve draft?"),
                    L"Unified Tuner",MB_OKCANCEL|MB_DEFBUTTON2|MB_ICONQUESTION)!=IDOK)return 0;
                if(g_page==1 && g_pendingEdits && MessageBoxW(hwnd,Studio::txt(
                    L"重新读取会替换本页偏移草稿。继续？",L"Reload and replace the offsets on this page?"),
                    L"Unified Tuner",MB_OKCANCEL|MB_DEFBUTTON2|MB_ICONQUESTION)!=IDOK)return 0;
                if(g_page==1){g_restoreOffsets=false;Refresh(hwnd,true);}
                else RefreshKeepingOffsets(hwnd);
                if(Studio::win){
                    if(reloadCurve)Studio::loadCurve();
                    Studio::record();Studio::hint();Studio::actions();InvalidateRect(Studio::win,nullptr,FALSE);
                }
                return 0;
            }
            LogLine(L"UI Refresh clicked");
            UiSetText(g_state, L"Refreshing...");
            UpdateWindow(hwnd);
            Refresh(hwnd, true);
            return 0;
        case 1005: {
            if(Perf::book.dirty() || CpuUi::editing){
                MessageBoxW(hwnd,Studio::txt(L"请先处理 CPU 草稿。",L"Resolve CPU drafts first."),L"Unified Tuner",MB_ICONINFORMATION);return 0;
            }
            if(g_pickGpu)return 0;
            if(Studio::hasCurve()){Studio::notice(hwnd);return 0;}
            if(!g_legacyMode) {
                if(PowerView::session.pending()) return 0;
                if(MessageBoxW(hwnd,PowerView::tr(
                    L"Start the optional test-signed Nvpwr driver and probe XMG? Windows signing policy still applies.",
                    L"是否进入旧版模式？这将尝试启动测试签名的 Nvpwr 驱动并探测 XMG 服务。系统签名策略保持不变。",
                    L"Запустить тестовый драйвер Nvpwr и проверить XMG?"),
                    L"Unified Tuner 4.6.3",MB_OKCANCEL|MB_ICONWARNING|MB_DEFBUTTON2)!=IDOK) return 0;
                if(g_restoreOffsets)return 0;
                if(g_curveMode)Studio::switchMode();
                g_legacyMode=true;
                UserPower::Shutdown();
                PowerView::legacyLabels();
                UiLayout(hwnd);
                Refresh(hwnd,false);
                return 0;
            }
            LogLine(L"Manual Nvpwr helper restart requested");
            NVPWR_STATUS before{};
            std::wstring qerr;
            if (g_device != INVALID_HANDLE_VALUE && Query(before, qerr) && before.State != NvpwrStateStockBaseline) {
                LogLine(L"Restart gate: active/non-stock state detected; restoring OEM before unload");
                if (!RestoreStockRaw(false)) {
                    UiMessage(hwnd, L"OEM restore failed. Nvpwr helper restart was refused. Reboot Windows to reconstruct OEM NVIDIA runtime state.", L"Nvpwr safety gate", MB_ICONERROR);
                    return 0;
                }
            }
            CloseDeviceHandle();
            std::wstring err;
            if (!EnsureDriverService(err, true) || !OpenDevice(err)) {
                LogLine(L"Driver restart failed: " + err);
                UiMessage(hwnd, err.c_str(), L"Nvpwr", MB_ICONERROR);
            } else {
                LogLine(L"Driver restart successful");
                Refresh(hwnd, false);
            }
            return 0;
        }
        case 1101:
            if(g_page==1 && Curve::nativePending()){
                g_restoreOffsets=!g_restoreOffsets;
                if(g_restoreOffsets)UpdateTuningControls();
                TuningFeedback();UpdateApplyAll();
            }
            return 0;
        case 1007: {
            if(g_pickGpu)return 0;
            if(Studio::hasCurve()){Studio::notice(hwnd);return 0;}
            if(PowerView::session.pending()) return 0;
            if (UiMessage(hwnd,
                L"Restart the NVIDIA display device?\r\n\r\nThe app will first restore the Nvpwr OEM power state and the captured NvAPI tuning baseline. The display can go black while Windows disables/enables the GPU.",
                L"Restart NVIDIA device", MB_OKCANCEL|MB_ICONWARNING) != IDOK) return 0;
            if (g_device != INVALID_HANDLE_VALUE && !RestoreStockRaw(true)) return 0;
            {
                NvapiTunerState post{}; std::wstring terr;
                if (!ResetNvapiTuning(AllowSeparateMsvdd(),post,terr)) {
                    UiMessage(hwnd,(L"NvAPI tuning restore failed; NVIDIA restart refused:\r\n"+terr).c_str(),L"Safety gate",MB_ICONERROR);
                    return 0;
                }
                g_tuner=post; UpdateTuningControls();
            }
            const std::wstring script=LocateAuxFile(L"restart-nvidia-device.ps1");
            if (script.empty()) { UiMessage(hwnd,L"restart-nvidia-device.ps1 was not found next to the project/app.",L"Nvpwr",MB_ICONERROR); return 0; }
            std::wstring params=L"-NoProfile -ExecutionPolicy Bypass -File \""+script+L"\" -Yes";
            HINSTANCE r=ShellExecuteW(hwnd,L"open",L"powershell.exe",params.c_str(),nullptr,SW_SHOWNORMAL);
            if ((INT_PTR)r <= 32) UiMessage(hwnd,L"Could not start the supported Windows PnP restart script.",L"Nvpwr",MB_ICONERROR);
            else LogLine(L"NVIDIA PnP restart script launched: "+script);
            return 0;
        }
        case 1006: {
            if(g_legacyMode) {
                NVPWR_STATUS s{};
                std::wstring error;
                if(g_coherent250KnownApplied || (g_device!=INVALID_HANDLE_VALUE &&
                   (!Query(s,error) || s.State!=NvpwrStateStockBaseline))) {
                    UiMessage(hwnd,PowerView::tr(L"Restore OEM before switching.",L"请先恢复并确认原厂状态。",L"Верните OEM."),L"Nvpwr",MB_ICONWARNING);
                    return 0;
                }
                CloseDeviceHandle();
                XmgReleaseRuntimeIfOwned();
                g_legacyMode=false;g_legacyTargetSelected=false;
                UiLayout(hwnd);Refresh(hwnd,false);
                return 0;
            }
            MessageBoxW(hwnd,PowerView::tr(
                L"User mode uses NVML and HP firmware profiles on supported hardware. Secure Boot can stay on. Undo restores the first session value. Close other power tools. Legacy mode requires a loadable Nvpwr driver.",
                L"用户态支持 PCF 自定义功耗、NVML 和 HP 档位。PCF 以驱动上限为准，恢复 175 W 后可以重新应用。温控由驱动负责。请勿同时使用多个调节工具。旧版模式需要 Nvpwr 驱动。",
                L"NVML и профили HP без тестовой подписи. Не запускайте другие утилиты одновременно. Режим драйвера требует Nvpwr."),
                L"Unified Tuner 4.6.3",MB_OK);
            return 0;
        }

        }
        break;
    case WM_NOTIFY:
        if(lParam && (reinterpret_cast<NMHDR*>(lParam)->hwndFrom==g_wSlider ||
            reinterpret_cast<NMHDR*>(lParam)->hwndFrom==CpuUi::slider[0] ||
            reinterpret_cast<NMHDR*>(lParam)->hwndFrom==CpuUi::slider[1] ||
            reinterpret_cast<NMHDR*>(lParam)->hwndFrom==CpuUi::slider[2] ||
            reinterpret_cast<NMHDR*>(lParam)->hwndFrom==CpuUi::slider[3] ||
            reinterpret_cast<NMHDR*>(lParam)->hwndFrom==g_platformSlider ||
            reinterpret_cast<NMHDR*>(lParam)->hwndFrom==g_ocSlider[0] || reinterpret_cast<NMHDR*>(lParam)->hwndFrom==g_ocSlider[1]))
            return UiTrackbar(reinterpret_cast<NMCUSTOMDRAW*>(lParam));
        break;
    case WM_DRAWITEM: {
        auto* dis=reinterpret_cast<DRAWITEMSTRUCT*>(lParam);
        if(dis && dis->CtlType==ODT_BUTTON) { UiDrawButton(dis); return TRUE; }
        if(dis && dis->CtlType==ODT_COMBOBOX) { UiDrawComboItem(dis); return TRUE; }
        break;
    }
    case WM_MEASUREITEM: {
        /* Ownerdraw combo rows use the DPI-scaled row height instead of the raw
           font height. Sent while the combo is being created. */
        auto* mis=reinterpret_cast<MEASUREITEMSTRUCT*>(lParam);
        if(mis && mis->CtlType==ODT_COMBOBOX) { mis->itemHeight=UiScale(30); return TRUE; }
        break;
    }
    case WM_DPICHANGED: {
        const UINT newDpi = HIWORD(wParam) ? HIWORD(wParam) : LOWORD(wParam);
        const RECT* suggested = reinterpret_cast<const RECT*>(lParam);
        MONITORINFO monitor{sizeof(MONITORINFO)};
        const bool fitted=suggested && GetMonitorInfoW(MonitorFromRect(suggested,MONITOR_DEFAULTTONEAREST),&monitor);
        UiSetDpi(fitted?UiFittedDpi(newDpi,monitor.rcWork):newDpi);Studio::reflow();
        if (suggested) {
            RECT size=*suggested;
            if(fitted){
                const auto area=monitor.rcWork;
                const auto width=(std::min)(size.right-size.left,area.right-area.left);
                const auto height=(std::min)(size.bottom-size.top,area.bottom-area.top);
                size.left=(std::clamp)(size.left,area.left,area.right-width);
                size.top=(std::clamp)(size.top,area.top,area.bottom-height);
                size.right=size.left+width;size.bottom=size.top+height;
            }
            SetWindowPos(hwnd,nullptr,size.left,size.top,size.right-size.left,size.bottom-size.top,SWP_NOZORDER|SWP_NOACTIVATE);
        }
        UiLayout(hwnd);
        InvalidateRect(hwnd, nullptr, TRUE);
        LogLine(L"DPI: WM_DPICHANGED -> " + std::to_wstring(newDpi));
        return 0;
    }
    case WM_SIZE:
        if(wParam==SIZE_MINIMIZED){
            if(Tray::sync(hwnd))ShowWindow(hwnd,SW_HIDE);
            return 0;
        }
        if(Tray::added && !IsIconic(hwnd))Tray::removeIcon(hwnd);
        UiLayout(hwnd);InvalidateRect(hwnd,nullptr,TRUE);return 0;
    case WM_GETMINMAXINFO: {
        auto limits=reinterpret_cast<MINMAXINFO*>(lParam);
        limits->ptMinTrackSize.x=UiScale(928);limits->ptMinTrackSize.y=UiScale(700);return 0;
    }
    case WM_PRINTCLIENT: {
        HDC dc=reinterpret_cast<HDC>(wParam);
        RECT rect{};GetClientRect(hwnd,&rect);FillRect(dc,&rect,g_uiBackground);
        UiPaintFrame(dc);return 0;
    }
    case WM_PAINT: {
        PAINTSTRUCT ps{};HDC dc=BeginPaint(hwnd,&ps);
        RECT rect{};GetClientRect(hwnd,&rect);FillRect(dc,&rect,g_uiBackground);
        UiPaintFrame(dc);
        EndPaint(hwnd,&ps);return 0;
    }
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLOREDIT:
    case WM_CTLCOLORLISTBOX: {
        HDC dc=reinterpret_cast<HDC>(wParam);
        HWND control=reinterpret_cast<HWND>(lParam);
        return reinterpret_cast<LRESULT>(UiCtlColor(msg,dc,control));
    }
    case WM_QUERYENDSESSION:
        if(PowerView::busy())Pcf::stop();
        return TRUE;
    case WM_ENDSESSION:
        if(wParam){Tray::removeIcon(hwnd);Pcf::close();}
        return 0;
    case WM_CLOSE:
        if(g_popup){Studio::closeEditor(false);return 0;}
        if(PowerView::busy()){
            Pcf::stop();
            PowerView::closing=true;
            return 0;
        }
        if(Studio::confirming)return 0;
        if(Tray::added && (Studio::hasCurve() || Curve::nativePending()))Tray::show(hwnd);
        if(!Studio::confirmExit(hwnd))return 0;
        if(Tray::added && (PowerView::guard.state==Pcf::Unverified || PowerView::session.pending()))
            Tray::show(hwnd);
        if(PowerView::guard.state==Pcf::Unverified && MessageBoxW(hwnd,PowerView::tr(
            L"Power recovery is unconfirmed. Stop the workload and check the active limit. Exit anyway?",
            L"尚未确认平台与显卡已恢复默认。请停止负载并检查执行上限。仍然退出吗？",
            L"Возврат к исходным лимитам не подтверждён. Выйти?"),L"Unified Tuner 4.6.3",MB_YESNO|MB_DEFBUTTON2|MB_ICONWARNING)!=IDYES)return 0;
        if(PowerView::session.pending() && MessageBoxW(hwnd,PowerView::tr(
            L"Exit without undoing power changes? The session baseline will be lost.",
            L"功耗更改尚未撤销。退出会丢失本次初始值，仍要退出吗？",
            L"Выйти без возврата профиля?"),
            L"Unified Tuner 4.6.3",MB_YESNO|MB_DEFBUTTON2|MB_ICONWARNING)!=IDYES) return 0;
        break;
    case WM_DESTROY:
        Cpu::close();
        Tray::removeIcon(hwnd);
        KillTimer(hwnd,PowerView::timer);
        Pcf::close();
        UserPower::Shutdown();
        LogLine(L"WM_DESTROY: closing GUI/device handle and owned XMG runtime session");
        if(g_legacyMode) XmgReleaseRuntimeIfOwned();
        CloseDeviceHandle();
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

static void EnablePerMonitorDpiV2()
{
    /*
        WHERE: process startup, before any HWND is created.
        WHAT: request Per-Monitor DPI Awareness V2 dynamically from user32.
        WHY: the old SetProcessDPIAware() mode scales correctly only for the
             startup monitor.  Per-Monitor V2 lets WM_DPICHANGED resize the
             window/fonts when it is moved between 100/125/150/175/200% displays.
             Dynamic lookup keeps the project buildable against older SDK setups.
    */
    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    if (user32) {
        using SetDpiContextFn = BOOL(WINAPI*)(HANDLE);
        auto setContext = reinterpret_cast<SetDpiContextFn>(
            GetProcAddress(user32, "SetProcessDpiAwarenessContext"));
        if (setContext) {
            HANDLE kPerMonitorAwareV2 = reinterpret_cast<HANDLE>(static_cast<INT_PTR>(-4));
            if (setContext(kPerMonitorAwareV2)) {
                LogLine(L"DPI: Per-Monitor V2 enabled");
                return;
            }
        }
    }
    SetProcessDPIAware();
    LogLine(L"DPI: Per-Monitor V2 unavailable; using legacy system-DPI awareness");
}

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, PWSTR command, int nCmdShow)
{
    if(command && !wcsncmp(command,L"--pcf-session ",14))return Pcf::child(command);
    HANDLE guiLock=CreateMutexW(nullptr,TRUE,L"Local\\NvpwrControl4MainWindow");
    if(!guiLock || GetLastError()==ERROR_ALREADY_EXISTS){
        HWND old=FindWindowW(L"NvpwrControlWindow",nullptr);
        if(old){ShowWindow(old,SW_RESTORE);SetForegroundWindow(old);}
        if(guiLock)CloseHandle(guiLock);
        return 1;
    }
    ResolveLogPath();
    LogLine(L"============================================================");
    LogLine(L"Unified Tuner 4.6.3 starting");
    LogLine(L"Log file: " + g_logPath);
    EnablePerMonitorDpiV2();
    UiInit();
    INITCOMMONCONTROLSEX icc{ sizeof(icc), ICC_STANDARD_CLASSES | ICC_BAR_CLASSES };
    InitCommonControlsEx(&icc);

    WNDCLASSW wc{};
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInst;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hIcon = LoadIconW(hInst, MAKEINTRESOURCEW(101));
    wc.hbrBackground = g_uiBackground;
    wc.lpszClassName = L"NvpwrControlWindow";
    if (!RegisterClassW(&wc)) return 1;

    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA,0,&work,0);
    const int width=(int)(std::min)(LONG(UiScale(988)),work.right-work.left);
    const int height=(int)(std::min)(LONG(UiScale(744)),work.bottom-work.top);
    HWND hwnd = CreateWindowExW(0, wc.lpszClassName,
        UiIsChinese() ? L"Unified Tuner 4.6.3 — 统一 RTX 调优器" : L"Unified Tuner 4.6.3",
        WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
        (work.left+work.right-width)/2, (work.top+work.bottom-height)/2, width, height, nullptr, nullptr, hInst, nullptr);
    if (!hwnd) return 2;

    ShowWindow(hwnd, nCmdShow);
    UiApplyWindowChrome(hwnd);
    UpdateWindow(hwnd);

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if(g_popup && (msg.hwnd==g_popup || IsChild(g_popup,msg.hwnd)) && msg.message==WM_KEYDOWN){
            if(msg.wParam==VK_ESCAPE){Studio::closeEditor(false);continue;}
            if(msg.wParam==VK_TAB && IsDialogMessageW(g_popup,&msg))continue;
            if(!Studio::dragging && GetFocus()!=Studio::controls[24]){
                int action=0;
                if(GetKeyState(VK_CONTROL)&0x8000)action=msg.wParam=='Z'?33:msg.wParam=='Y'?34:0;
                else action=msg.wParam==VK_LEFT?20:msg.wParam==VK_RIGHT?21:0;
                if(action){Studio::command(action);continue;}
            }
        }else if(msg.message==WM_KEYDOWN && IsWindowEnabled(hwnd) && (msg.hwnd==hwnd || IsChild(hwnd,msg.hwnd))){
            if((GetKeyState(VK_CONTROL)&0x8000) && msg.wParam>='1' && msg.wParam<='5'){
                Navigate(hwnd,mainPages[msg.wParam-'1']);continue;
            }
            if(msg.wParam==VK_ESCAPE && g_page!=0){Navigate(hwnd,g_page==2?5:0);continue;}
            if(msg.wParam==VK_TAB && IsDialogMessageW(hwnd,&msg))continue;
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    LogLine(L"Unified Tuner exiting code=" + std::to_wstring((int)msg.wParam));
    CloseLog();
    UiDestroy();
    CloseHandle(guiLock);
    return (int)msg.wParam;
}
