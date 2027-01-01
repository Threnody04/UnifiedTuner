#include "power_control.h"
#include "app_state.h"
#include "nvpwr_service.h"
#include "nvpwr_format.h"
#include "xmg_probe.h"
#include <sstream>

/*
    Power-state orchestration.

    WHERE: extracted from main.cpp (see power_control.h for why).
    WHAT:  every function below reproduces the previous main.cpp body verbatim,
           with three mechanical changes:
             - the HWND parameter is gone; output goes through PowerUiHooks,
             - UiSetText(g_state, ..)  -> SetState(..),
             - UiMessage(owner, ..)    -> ShowError(..),
             - UpdateWindow(owner)     -> TouchWindow(),
             - Refresh(owner, ..)      -> RefreshView(..).
    WHY:   behaviour must not change; only its location.
*/

static PowerUiHooks g_ui{};

void PowerSetUiHooks(const PowerUiHooks& hooks)
{
    g_ui = hooks;
}

static void SetState(const wchar_t* text)
{
    if (g_ui.SetStateText) g_ui.SetStateText(text);
}

static void ShowError(const wchar_t* text, const wchar_t* caption)
{
    if (g_ui.ShowError) g_ui.ShowError(text, caption);
}

static void RefreshView(bool showError)
{
    if (g_ui.RefreshView) g_ui.RefreshView(showError);
}

static void RefreshProbes()
{
    if (g_ui.RefreshProbes) g_ui.RefreshProbes();
}

static void TouchWindow()
{
    if (g_ui.Window) UpdateWindow(g_ui.Window);
}

void LogStatusSnapshot(const wchar_t* tag, const NVPWR_STATUS& s)
{
    std::wstringstream ss;
    ss << tag
       << L": state=" << StateName(s.State) << L"(" << s.State << L")"
       << L" detail=" << s.Detail
       << L" nt=0x" << std::hex << std::uppercase << (ULONG)s.LastNtStatus
       << L" nv=0x" << s.LastNvStatus << std::dec
       << L" profile=" << s.ActiveProfile
       << L" oem=" << s.OemBaseline
       << L" base=" << s.CtgpTarget
       << L" amount=" << s.PpabAmount
       << L" upper=" << s.UpperBoundary
       << L" max=" << s.MaxEffective
       << L" current=" << s.CurrentEffective
       << L" f7=" << s.CurrentF7Value
       << L" predicted=" << s.PredictedF7
       << L" applied=" << s.AppliedTarget << L" " << OperationDiagnostics(s);
    LogLine(ss.str());
}

bool Query(NVPWR_STATUS& s, std::wstring& error)
{
    DWORD got = 0;
    ZeroMemory(&s, sizeof(s));
    if (!DeviceIoControl(g_device, IOCTL_NVPWR_STATUS, nullptr, 0, &s, sizeof(s), &got, nullptr) || got < sizeof(s.Version)) {
        error = L"Status query failed: " + Win32Error(GetLastError());
        LogLine(L"Query: FAILED: " + error);
        return false;
    }
    /*
        The previous build never read the version field, so a newer GUI talking to
        an older driver would interpret a differently-sized structure as valid.
    */
    if (s.Version != NVPWR_STATUS_VERSION || got < sizeof(s)) {
        std::wstringstream ss;
        ss << L"Driver ABI mismatch: Nvpwr.sys reports status version " << s.Version
           << L" but this build expects " << NVPWR_STATUS_VERSION
           << L". Rebuild and reload Nvpwr.sys (an older driver may still be loaded).";
        error = ss.str();
        LogLine(L"Query: ABI mismatch: " + error);
        return false;
    }
    return true;
}

static std::wstring ReadFailureDetails()
{
    NVPWR_STATUS latest{};
    std::wstring error;
    if (!Query(latest, error)) return L"\r\n" + error;
    LogStatusSnapshot(L"Operation failure", latest);
    return L"\r\n\r\n" + OperationDiagnostics(latest);
}

static bool SendTarget(ULONG watts)
{
    LogLine(L"SendTarget: request " + std::to_wstring(watts) + L" W profile=" + std::to_wstring(g_profile));
    NVPWR_SET_POWER req{};
    req.Version = NVPWR_SET_VERSION;
    req.TargetMilliwatts = watts * 1000u;
    req.Profile = g_profile;
    req.Reserved = 0;
    DWORD got = 0;
    if (!DeviceIoControl(g_device, IOCTL_NVPWR_SET_POWER, &req, sizeof(req), nullptr, 0, &got, nullptr)) {
        DWORD e = GetLastError();
        std::wstring msg = L"Set power failed (" + std::to_wstring(e) + L"): " + Win32Error(e) +
            ReadFailureDetails();
        LogLine(L"SendTarget: FAILED Win32=" + std::to_wstring(e) + L" " + Win32Error(e));
        ShowError(msg.c_str(), L"Nvpwr");
        RefreshView(false);
        return false;
    }
    LogLine(L"SendTarget: IOCTL accepted by driver; refreshing readback");
    RefreshView(true);
    return true;
}

bool RestoreNvpwrOnlyRaw(bool showError)
{
    if (g_device == INVALID_HANDLE_VALUE) {
        if (showError) ShowError(L"Nvpwr driver is not open.", L"Nvpwr");
        return false;
    }

    NVPWR_STATUS before{};
    std::wstring qerr;
    if (!Query(before, qerr) || before.QueryException) {
        if (showError) ShowError((qerr.empty() ? OperationDiagnostics(before) : qerr).c_str(), L"Nvpwr");
        return false;
    }
    if (before.State == NvpwrStateStockBaseline && before.LastOperation.Rollback < NVPWR_ROLLBACK_FAILED) {
        LogLine(L"RestoreNvpwrOnlyRaw: already OEM stock");
        return true;
    }

    DWORD got = 0;
    if (!DeviceIoControl(g_device, IOCTL_NVPWR_RESTORE, nullptr, 0, nullptr, 0, &got, nullptr)) {
        DWORD e = GetLastError();
        if (showError) {
            std::wstring msg = L"Nvpwr restore failed (" + std::to_wstring(e) + L"): " + Win32Error(e) +
                ReadFailureDetails();
            ShowError(msg.c_str(), L"Nvpwr");
        }
        LogLine(L"RestoreNvpwrOnlyRaw: FAILED Win32=" + std::to_wstring(e) + L" " + Win32Error(e));
        return false;
    }
    LogLine(L"RestoreNvpwrOnlyRaw: completed successfully");
    return true;
}

bool RestoreStockRaw(bool showError)
{
    LogLine(L"RestoreStockRaw: coherent restore request");

    // Never let the narrow Nvpwr restore write over an active XMG FULL_TARGET.
    // Entry13/Entry14 must be rolled back by the same coherent backend that
    // owns the 19-target contract.
    XmgRuntimeSummary xr{};
    const bool xmgQueryOk = XmgQueryRuntime(xr);
    if (!xmgQueryOk && g_coherent250KnownApplied) {
        if (showError) ShowError(
            L"The coherent 250 W state was previously verified, but XMGPowerPatch is no longer queryable.\r\n"
            L"Fail-closed: Nvpwr restore is blocked. Re-enable the XMG runtime or reboot Windows.",
            L"Nvpwr");
        return false;
    }
    if (xmgQueryOk && xr.ProtocolOk) {
        g_xmg = xr;
        if (g_coherent250KnownApplied && XmgHasCoherent250Capability(xr) &&
            !(XmgIsFullStock(xr) || XmgIsFullTarget(xr) || XmgIsLegacyCoreTarget(xr))) {
            if (showError) ShowError(
                L"A previously verified coherent state is now INVALID/MIXED.\r\n"
                L"Fail-closed: narrow Nvpwr restore is blocked; use the coherent backend or reboot.",
                L"Nvpwr");
            return false;
        }
        if (XmgHasValidated250WContract(xr)) {
            if (XmgIsFullTarget(xr) || XmgIsLegacyCoreTarget(xr)) {
                SetState(L"Rolling back coherent 250 W contract...");
                TouchWindow();
                XmgRuntimeSummary post{};
                XmgTransactionSummary tx{};
                const bool ok = XmgRollbackCoherent250W(tx, post);
                g_lastXmgTx = tx;
                LogLine(XmgFormatTransaction(tx));
                if (!ok) {
                    if (showError) {
                        std::wstring msg = L"Coherent XMG rollback failed.\r\n\r\n" + tx.Error +
                            L"\r\nNo Nvpwr write will be attempted over this state.";
                        ShowError(msg.c_str(), L"Nvpwr");
                    }
                    return false;
                }
                g_xmg = post;
                g_coherent250KnownApplied = false;
            } else if (!XmgIsFullStock(xr)) {
                if (showError) ShowError(
                    L"XMG resolver reports an INVALID/MIXED power state.\r\n"
                    L"Fail-closed: Nvpwr restore is blocked to avoid a partial Core/Entry13/Entry14 state.",
                    L"Nvpwr");
                LogLine(L"RestoreStockRaw: blocked by XMG mixed/partial state");
                return false;
            }
        }
    }

    return RestoreNvpwrOnlyRaw(showError);
}

bool RestoreStock()
{
    SetState(L"Restoring OEM stock...");
    TouchWindow();
    bool ok = RestoreStockRaw(true);
    RefreshView(ok);
    return ok;
}

bool ApplyCoherent250()
{
    LogLine(L"ApplyCoherent250: requested");
    RefreshProbes();

    if (!Xmg250MatchesSelectedProfile()) {
        ShowError(
            L"The XMG v8 coherent 250 W capability is not available for this exact GPU/platform/runtime.\r\n"
            L"No fallback 250 W MAX/UPPER/F7 write will be attempted.",
            L"Nvpwr");
        LogLine(L"ApplyCoherent250: capability/profile match failed");
        return false;
    }

    if (XmgIsFullTarget(g_xmg)) {
        g_coherent250KnownApplied = true;
        LogLine(L"ApplyCoherent250: already FULL_TARGET");
        RefreshView(false);
        return true;
    }

    // A legacy XMG core-target state is owned by the coherent backend. Bring
    // it back to FULL_STOCK before a new complete 19-target Apply.
    if (XmgIsLegacyCoreTarget(g_xmg)) {
        XmgTransactionSummary rtx{};
        XmgRuntimeSummary rpost{};
        if (!XmgRollbackCoherent250W(rtx, rpost)) {
            g_lastXmgTx = rtx;
            LogLine(XmgFormatTransaction(rtx));
            ShowError(L"Legacy coherent state could not be rolled back to FULL_STOCK.", L"Nvpwr");
            return false;
        }
        g_lastXmgTx = rtx;
        g_xmg = rpost;
        g_coherent250KnownApplied = false;
    }

    // If XMG sees an invalid envelope while our own Nvpwr helper reports a
    // known active/staged state, the invalidity can be caused by the narrow
    // Nvpwr target itself. Restore only Nvpwr first, then require XMG to resolve
    // a clean FULL_STOCK contract before any coherent writer is called.
    NVPWR_STATUS ns{};
    std::wstring err;
    const bool nvpwrReadable = Query(ns, err);
    if (!XmgIsFullStock(g_xmg)) {
        const bool knownNvpwrOwnedState = nvpwrReadable &&
            (ns.State == NvpwrStateApplied || ns.State == NvpwrStateArmed || ns.State == NvpwrStateMixed);
        if (!knownNvpwrOwnedState) {
            ShowError(
                L"XMG resolver reports an INVALID/MIXED state that cannot be attributed to the active Nvpwr helper.\r\n"
                L"Coherent Apply is blocked with zero new writes.",
                L"Nvpwr");
            return false;
        }
        SetState(L"Restoring Nvpwr OEM state before coherent transaction...");
        TouchWindow();
        if (!RestoreNvpwrOnlyRaw(true)) return false;
        RefreshProbes();
        if (!Xmg250MatchesSelectedProfile() || !XmgIsFullStock(g_xmg)) {
            ShowError(
                L"After Nvpwr normalization the XMG resolver did not establish FULL_STOCK.\r\n"
                L"Coherent Apply remains blocked.",
                L"Nvpwr");
            return false;
        }
    }

    SetState(L"Applying coherent 250 W / 19-target contract...");
    TouchWindow();

    XmgTransactionSummary tx{};
    XmgRuntimeSummary post{};
    const bool ok = XmgApplyCoherent250W(tx, post);
    g_lastXmgTx = tx;
    LogLine(XmgFormatTransaction(tx));
    if (!ok) {
        std::wstring msg = L"Coherent 250 W transaction failed.\r\n\r\n" + tx.Error +
            L"\r\n\r\nThe XMG backend performs CAS/readback and reverse rollback on partial failure.";
        ShowError(msg.c_str(), L"Nvpwr");
        RefreshView(false);
        return false;
    }
    g_xmg = post;
    g_coherent250KnownApplied = true;
    RefreshView(false);
    return true;
}

bool ApplyDesired(ULONG watts)
{
    LogLine(L"ApplyDesired: selected " + std::to_wstring(watts) + L" W");
    SetState(watts == 0u ? L"Restoring OEM stock..." : L"Preparing power transition...");
    TouchWindow();

    if (watts == 0u) {
        bool ok = RestoreStockRaw(true);
        RefreshView(ok);
        return ok;
    }

    if (watts == kXmgCoherent250Sentinel &&
        (g_profile == NvpwrProfileRtx5080Laptop || g_profile == NvpwrProfileRtx5090Laptop)) {
        return ApplyCoherent250();
    }

    // A normal Nvpwr target must never be layered over XMG FULL_TARGET or the
    // legacy core-only state. Roll the coherent contract back first.
    RefreshProbes();
    if (g_coherent250KnownApplied && !g_xmg.ProtocolOk) {
        ShowError(
            L"A coherent 250 W state is known to be active, but the XMG runtime is unavailable.\r\n"
            L"Normal Nvpwr writes are blocked until coherent rollback or reboot.",
            L"Nvpwr");
        return false;
    }
    if (g_coherent250KnownApplied && XmgHasCoherent250Capability(g_xmg) &&
        !(XmgIsFullStock(g_xmg) || XmgIsFullTarget(g_xmg) || XmgIsLegacyCoreTarget(g_xmg))) {
        ShowError(
            L"The coherent power state is INVALID/MIXED. Normal Nvpwr writes are blocked.",
            L"Nvpwr");
        return false;
    }
    if (XmgHasValidated250WContract(g_xmg)) {
        if (XmgIsFullTarget(g_xmg) || XmgIsLegacyCoreTarget(g_xmg)) {
            if (!RestoreStockRaw(true)) {
                RefreshView(false);
                return false;
            }
        } else if (!XmgIsFullStock(g_xmg)) {
            ShowError(
                L"XMG resolver reports an INVALID/MIXED state. Normal Nvpwr writes are blocked.",
                L"Nvpwr");
            return false;
        }
    }

    NVPWR_STATUS s{};
    std::wstring error;
    if (!Query(s, error)) {
        LogLine(L"ApplyDesired: preflight status query failed: " + error);
        ShowError(error.c_str(), L"Nvpwr");
        RefreshView(false);
        return false;
    }

    LogStatusSnapshot(L"ApplyDesired preflight", s);
    if (s.QueryException || s.LastOperation.Rollback >= NVPWR_ROLLBACK_FAILED) {
        ShowError(OperationDiagnostics(s).c_str(), L"Nvpwr");
        return false;
    }
    const ULONG target = watts * 1000u;
    if (s.State == NvpwrStateApplied && s.AppliedTarget == target) {
        RefreshView(false);
        return true;
    }

    /* A newly loaded Nvpwr.sys has no saved baseline from older proof helpers.
       Normalize any recognized non-stock state first, then apply from the saved OEM baseline. */
    if (s.State != NvpwrStateStockBaseline) {
        LogLine(L"ApplyDesired: live state is not OEM baseline; normalizing first");
        SetState(L"Normalizing to OEM stock first...");
        TouchWindow();
        if (!RestoreStockRaw(true)) {
            RefreshView(false);
            return false;
        }
        ZeroMemory(&s, sizeof(s));
        error.clear();
        if (!Query(s, error) || s.State != NvpwrStateStockBaseline) {
            std::wstring msg = L"OEM stock state could not be verified after restore.";
            if (!error.empty()) msg += L"\r\n" + error;
            ShowError(msg.c_str(), L"Nvpwr");
            RefreshView(false);
            return false;
        }
    }

    std::wstring action = L"Applying " + std::to_wstring(watts) + L" W...";
    SetState(action.c_str());
    TouchWindow();
    return SendTarget(watts);
}
