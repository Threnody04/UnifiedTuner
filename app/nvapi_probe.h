#pragma once
#include <Windows.h>
#include <string>

/*
    Private-NvAPI interface presence probe.

    WHERE: appended to the technical-details panel next to the tuner report.
    WHAT:  presence-only checks through nvapi_QueryInterface.
    WHY:   this used to open its own NvAPI session and re-run every GET that
           nvapi_tuner.cpp already runs, which doubled the driver calls on every
           GUI refresh to re-derive the same facts. Its unique value is which
           interfaces exist at all - including the SET entry points, which the
           tuner never calls.
*/
struct NvapiProbeItem {
    const wchar_t* Name = L"";
    ULONG Id = 0;
    bool Present = false;
};

struct NvapiProbeSummary {
    bool NvapiLoaded = false;
    std::wstring Error;

    NvapiProbeItem Pstates20Get{};
    NvapiProbeItem Pstates20Set{};
    NvapiProbeItem ClockDomainsInfo{};
    NvapiProbeItem ClockDomainsControlGet{};
    NvapiProbeItem ClockDomainsControlSet{};
    NvapiProbeItem PropInfo{};
    NvapiProbeItem PropControlGet{};
    NvapiProbeItem PropControlSet{};
    NvapiProbeItem VfInfo{};
    NvapiProbeItem VfControlGet{};
    NvapiProbeItem VfControlSet{};
    NvapiProbeItem AdcInfo{};
    NvapiProbeItem AdcStatus{};
};

bool RunNvapiReadOnlyProbe(NvapiProbeSummary& out);
std::wstring FormatNvapiProbe(const NvapiProbeSummary& s);