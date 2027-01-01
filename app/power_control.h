#pragma once
/*
    Power-state orchestration (TGP / coherent 250 W).

    WHERE: extracted from main.cpp so the UI layer owns only widgets and the
           power layer owns the transition rules.
    WHY:   these routines decide whether a write is allowed at all (XMG coherence
           preflight, OEM normalization, fail-closed refusal). Mixing that policy
           into a 1000-line WndProc made it unreviewable.

    The power layer never touches a widget: it reports through PowerUiHooks,
    which main.cpp installs once at startup.
*/
#include <Windows.h>
#include <string>
#include "..\\shared\\nvpwr_ioctl.h"

struct PowerUiHooks {
    HWND Window = nullptr;
    void (*SetStateText)(const wchar_t* text) = nullptr;
    void (*ShowError)(const wchar_t* text, const wchar_t* caption) = nullptr;
    void (*RefreshView)(bool showError) = nullptr;
    void (*RefreshProbes)() = nullptr;
};

/* Must be called during WM_CREATE, before any power operation. */
void PowerSetUiHooks(const PowerUiHooks& hooks);

/*
    Status query with ABI-version validation.

    WHERE: used by the UI refresh path and by the power layer's preflight.
    WHY:   the version field was previously ignored, so a newer GUI talking to an
           older driver would read a differently-sized structure as valid.
*/
bool Query(NVPWR_STATUS& status, std::wstring& error);

/* One-line audit snapshot of a reported status. */
void LogStatusSnapshot(const wchar_t* tag, const NVPWR_STATUS& status);

/*
    Power transitions. Every one of these verifies its own result and refuses
    (fail-closed) rather than layering a write over an unknown state.
*/
bool RestoreNvpwrOnlyRaw(bool showError);
bool RestoreStockRaw(bool showError);
bool RestoreStock();
bool ApplyCoherent250();
bool ApplyDesired(ULONG watts);