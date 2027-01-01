#pragma once
/*
    Shared application state.

    Kept in one header as inline variables (C++17) so every translation unit sees
    the same instance without a separate definition file. This is what makes the
    split possible: the service layer and the power layer need the device handle
    and the detected platform/backend state that used to be file-local to
    main.cpp.

    UI widget handles deliberately stay with the UI (main.cpp / ui_theme.h).
*/
#include <Windows.h>
#include <string>
#include <vector>
#include "..\\shared\\nvpwr_ioctl.h"
#include "xmg_probe.h"
#include "nvapi_probe.h"
#include "nvapi_tuner.h"

/* Driver service identity and expected driver package file name. */
inline constexpr wchar_t kServiceName[] = L"Nvpwr";
inline constexpr wchar_t kDriverFile[] = L"Nvpwr.sys";

/*
    Menu sentinel for the coherent XMG 250 W backend.

    The narrow Nvpwr tier can now also reach 250 W on the 5080/5090 menu, so the
    XMG entry can no longer be identified by the literal 250. Sharing the value
    would route a plain 250 W selection into ApplyCoherent250(), which refuses on
    any platform that is not the XMG one.
*/
inline constexpr ULONG kXmgCoherent250Sentinel = 0xFFFFFFFEu;

/* Device handle + detected platform. */
inline HANDLE g_device = INVALID_HANDLE_VALUE;
inline ULONG g_profile = NvpwrProfileUnknown;
inline ULONG g_oemBaselineWatts = 0;
inline std::wstring g_gpuName = L"Unknown NVIDIA GPU";
inline std::vector<ULONG> g_targets;
inline ULONG g_populatedProfile = NvpwrProfileUnknown;
inline ULONG g_populatedBaselineWatts = 0;
inline bool g_populatedXmg250 = false;
inline std::wstring g_logPath;

/* External backends, their last transaction, and raw telemetry probes. */
inline XmgRuntimeSummary g_xmg{};
inline XmgTransactionSummary g_lastXmgTx{};
inline bool g_coherent250KnownApplied = false;
inline NvapiProbeSummary g_nvapi{};
inline NvapiTunerState g_tuner{};

/*
    Does the XMG runtime match the GPU profile the UI selected?

    WHERE: used by the UI (target list, status rendering) and the power layer
           (coherent Apply preflight).
    WHY:   it was duplicated logic; the coherent 250 W path must answer exactly
           the same question as the target list that offered it.
*/
inline bool Xmg250MatchesSelectedProfile()
{
    if (!XmgHasCoherent250Capability(g_xmg)) return false;
    if (g_profile == NvpwrProfileRtx5090Laptop) return g_xmg.DeviceId == 0x2C18u;
    if (g_profile == NvpwrProfileRtx5080Laptop) return g_xmg.DeviceId == 0x2C19u;
    return false;
}