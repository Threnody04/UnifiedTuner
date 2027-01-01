#include "nvapi_probe.h"
#include "nvapi_ids.h"
#include <sstream>

/*
    Presence-only private-NvAPI probe.

    WHERE: called once per GUI refresh and rendered into the details panel.
    WHAT:  asks nvapi64.dll whether each interface this project knows about is
           exported.
    WHY:   the earlier version opened a second NvAPI session, enumerated the GPU
           and re-issued the same GET calls the tuner probe already makes, purely
           to print a status per interface. That duplicated driver work on every
           refresh. The SET entry points are still worth probing because the
           tuner never calls them, so their presence is genuine new information.
*/

namespace {
using QueryInterfaceFn = void* (__cdecl*)(ULONG);
using namespace nvapi_ids;

struct Spec {
    const wchar_t* Name;
    ULONG Id;
};
}

bool RunNvapiReadOnlyProbe(NvapiProbeSummary& out)
{
    out = {};
    HMODULE nvapi = LoadLibraryExW(L"nvapi64.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!nvapi) {
        out.Error = L"nvapi64.dll could not be loaded";
        return false;
    }
    out.NvapiLoaded = true;

    auto qi = reinterpret_cast<QueryInterfaceFn>(GetProcAddress(nvapi, "nvapi_QueryInterface"));
    if (!qi) {
        out.Error = L"nvapi_QueryInterface is missing";
        FreeLibrary(nvapi);
        return false;
    }

    const Spec specs[] = {
        { L"Pstates20 GET (core/memory/NVVDD)",     ID_PSTATES_GET },
        { L"Pstates20 SET",                         ID_PSTATES_SET },
        { L"Clock domains info",                    ID_CLK_INFO },
        { L"Clock domains control GET (XBAR/MSVDD)",ID_CLK_GET },
        { L"Clock domains control SET",             ID_CLK_SET },
        { L"GPC:XBAR propagation info",             ID_PROP_INFO },
        { L"GPC:XBAR propagation control GET",      ID_PROP_GET },
        { L"GPC:XBAR propagation control SET",      ID_PROP_SET },
        { L"V/F points info",                       ID_VF_INFO },
        { L"V/F points control GET",                ID_VF_CONTROL_GET },
        { L"V/F points control SET",                ID_VF_SET },
        { L"ADC/rail info",                         ID_ADC_INFO },
        { L"ADC/rail status",                       ID_ADC_STATUS },
    };
    NvapiProbeItem* slots[] = {
        &out.Pstates20Get, &out.Pstates20Set,
        &out.ClockDomainsInfo, &out.ClockDomainsControlGet, &out.ClockDomainsControlSet,
        &out.PropInfo, &out.PropControlGet, &out.PropControlSet,
        &out.VfInfo, &out.VfControlGet, &out.VfControlSet,
        &out.AdcInfo, &out.AdcStatus,
    };

    for (size_t i = 0; i < sizeof(specs) / sizeof(specs[0]); ++i) {
        slots[i]->Name = specs[i].Name;
        slots[i]->Id = specs[i].Id;
        slots[i]->Present = qi(specs[i].Id) != nullptr;
    }

    FreeLibrary(nvapi);
    return true;
}

std::wstring FormatNvapiProbe(const NvapiProbeSummary& s)
{
    std::wstringstream ss;
    ss << L"\r\n=== Private-NvAPI interface presence ===\r\n";
    if (!s.NvapiLoaded) {
        ss << L"NvAPI: unavailable";
        if (!s.Error.empty()) ss << L" - " << s.Error;
        ss << L"\r\n";
        return ss.str();
    }

    const NvapiProbeItem* order[] = {
        &s.Pstates20Get, &s.Pstates20Set,
        &s.ClockDomainsInfo, &s.ClockDomainsControlGet, &s.ClockDomainsControlSet,
        &s.PropInfo, &s.PropControlGet, &s.PropControlSet,
        &s.VfInfo, &s.VfControlGet, &s.VfControlSet,
        &s.AdcInfo, &s.AdcStatus,
    };
    for (const NvapiProbeItem* item : order) {
        ss << L"  " << item->Name << L" [0x" << std::hex << std::uppercase << item->Id << std::dec
           << L"]: " << (item->Present ? L"PRESENT" : L"MISSING") << L"\r\n";
    }
    ss << L"Presence only; no interface is called by this probe.\r\n";
    return ss.str();
}
