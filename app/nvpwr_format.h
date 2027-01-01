#pragma once
/*
    Text formatting for driver status values.

    WHERE: included by the UI layer (main.cpp) and the power layer
           (power_control.cpp).
    WHY:   both layers render the same state names and milliwatt values. Keeping
           them inline in one header removes the second copy that used to live in
           main.cpp and could drift from the power layer's own logging.
*/
#include <Windows.h>
#include <string>
#include <sstream>
#include <iomanip>
#include "..\\shared\\nvpwr_ioctl.h"

inline const wchar_t* StateName(ULONG s)
{
    switch (s) {
    case NvpwrStateArmed: return L"ARMED / staging at OEM ceiling";
    case NvpwrStateApplied: return L"APPLIED";
    case NvpwrStateMixed: return L"MIXED - click Restore stock";
    case NvpwrStateWrongBuild: return L"UNSUPPORTED NVIDIA DRIVER";
    case NvpwrStateModuleNotFound: return L"nvlddmkm.sys not found";
    case NvpwrStateGpuNotFound: return L"GPU context not found";
    case NvpwrStateContextInvalid: return L"CONTEXT INVALID";
    case NvpwrStatePreconditionNotReady: return L"PRECONDITION NOT READY";
    case NvpwrStateStockBaseline: return L"OEM STOCK";
    default: return L"UNKNOWN";
    }
}

inline std::wstring OperationDiagnostics(const NVPWR_STATUS& s)
{
    std::wstringstream out;
    out << std::uppercase << std::hex;
    if (s.QueryException)
        out << L"Read fault / " << NvpwrStageName(s.QueryFaultStage) << L"   SEH 0x" << s.QueryException << L"\r\n";
    const auto& r = s.LastOperation;
    if (!r.Operation) return out.str();
    out << (r.Operation == 1 ? L"Last apply" : L"Last restore") << L" / " << NvpwrStageName(r.Stage)
        << L"   NT 0x" << (ULONG)r.Status << L"   NVIDIA 0x" << r.NvidiaStatus;
    if (r.ExceptionCode) out << L"   SEH 0x" << r.ExceptionCode;
    out << L"\r\n";
    if (r.Rollback == NVPWR_ROLLBACK_UNSAFE) out << (r.ExceptionCode ? L"Recovery unverified after a memory fault.\r\n" : L"Recovery unverified.\r\n");
    if (r.Rollback == NVPWR_ROLLBACK_VERIFIED) out << L"Rollback verified.\r\n";
    if (r.Rollback == NVPWR_ROLLBACK_FAILED)
        out << L"Rollback failed / " << NvpwrStageName(r.RollbackStage) << L"   NT 0x" << (ULONG)r.RollbackStatus
            << L"   NVIDIA 0x" << r.RollbackNvStatus << L"   SEH 0x" << r.RollbackException << L"\r\n";
    return out.str();
}

inline std::wstring W(ULONG mw)
{
    if (mw == 0xFFFFFFFFu) return L"N/A";
    std::wstringstream ss;
    ss << std::fixed << std::setprecision(1) << (mw / 1000.0) << L" W";
    return ss.str();
}
