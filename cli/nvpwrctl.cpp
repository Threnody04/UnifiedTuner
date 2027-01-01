#include <Windows.h>
#include <cstdio>
#include <cwchar>
#include <vector>
#include "..\\shared\\nvpwr_ioctl.h"

static const char* StateName(ULONG s)
{
    switch (s) {
    case NvpwrStateArmed: return "ARMED";
    case NvpwrStateApplied: return "APPLIED";
    case NvpwrStateMixed: return "MIXED";
    case NvpwrStateWrongBuild: return "WRONG_BUILD";
    case NvpwrStateModuleNotFound: return "MODULE_NOT_FOUND";
    case NvpwrStateGpuNotFound: return "GPU_NOT_FOUND";
    case NvpwrStateContextInvalid: return "CONTEXT_INVALID";
    case NvpwrStatePreconditionNotReady: return "PRECONDITION_NOT_READY";
    case NvpwrStateStockBaseline: return "STOCK_BASELINE";
    default: return "UNKNOWN";
    }
}

static ULONG ParseProfile(const wchar_t* s)
{
    if (!s) return NvpwrProfileUnknown;
    if (_wcsicmp(s, L"5050") == 0) return NvpwrProfileRtx5050Laptop;
    if (_wcsicmp(s, L"5060") == 0) return NvpwrProfileRtx5060Laptop;
    if (_wcsicmp(s, L"5070") == 0) return NvpwrProfileRtx5070Laptop;
    if (_wcsicmp(s, L"5070ti") == 0) return NvpwrProfileRtx5070TiLaptop;
    if (_wcsicmp(s, L"5080") == 0) return NvpwrProfileRtx5080Laptop;
    if (_wcsicmp(s, L"5090") == 0) return NvpwrProfileRtx5090Laptop;
    if (_wcsicmp(s, L"4090") == 0) return NvpwrProfileRtx4090Laptop;
    if (_wcsicmp(s, L"4080") == 0) return NvpwrProfileRtx4080Laptop;
    if (_wcsicmp(s, L"4070") == 0) return NvpwrProfileRtx4070Laptop;
    if (_wcsicmp(s, L"4060") == 0) return NvpwrProfileRtx4060Laptop;
    if (_wcsicmp(s, L"4050") == 0) return NvpwrProfileRtx4050Laptop;
    return NvpwrProfileUnknown;
}

static void PrintPower(const char* label, ULONG v)
{
    if (v == 0xFFFFFFFFu) std::printf("%-20s : FFFFFFFF\n", label);
    else std::printf("%-20s : %lu (%.3f W)\n", label, v, v / 1000.0);
}

static bool ShowStatus(HANDLE h)
{
    NVPWR_STATUS s{};
    DWORD got = 0;
    if (!DeviceIoControl(h, IOCTL_NVPWR_STATUS, nullptr, 0, &s, sizeof(s), &got, nullptr) || got < sizeof(s.Version)) {
        std::printf("STATUS failed: Win32=%lu bytes=%lu\n", GetLastError(), got);
        return false;
    }

    /* Never interpret a structure we do not recognise. */
    if (s.Version != NVPWR_STATUS_VERSION || got < sizeof(s)) {
        std::printf("ABI mismatch: driver status version %lu, this tool expects %u. Rebuild/reload Nvpwr.sys.\n",
            s.Version, NVPWR_STATUS_VERSION);
        return false;
    }

    std::printf("State                : %s (%lu)\n", StateName(s.State), s.State);
    std::printf("Detail               : %lu\n", s.Detail);
    std::printf("Last NTSTATUS        : 0x%08lX\n", (unsigned long)s.LastNtStatus);
    std::printf("Last NVIDIA status   : 0x%08lX\n", s.LastNvStatus);
    if (s.QueryException) std::printf("Read fault           : %ls SEH=0x%08lX\n", NvpwrStageName(s.QueryFaultStage), s.QueryException);
    const auto& result = s.LastOperation;
    if (result.Operation) {
        std::printf("Last %s: %ls NT=0x%08lX NV=0x%08lX SEH=0x%08lX\n",
            result.Operation == 1 ? "apply" : "restore", NvpwrStageName(result.Stage),
            (ULONG)result.Status, result.NvidiaStatus, result.ExceptionCode);
        const char* rollback = result.Rollback == NVPWR_ROLLBACK_VERIFIED ? "verified" :
            result.Rollback == NVPWR_ROLLBACK_FAILED ? "FAILED" :
            result.Rollback == NVPWR_ROLLBACK_UNSAFE ? "unsafe / unverified" : "not attempted";
        std::printf("Rollback: %s / %ls NT=0x%08lX NV=0x%08lX SEH=0x%08lX\n",
            rollback, NvpwrStageName(result.RollbackStage), (ULONG)result.RollbackStatus,
            result.RollbackNvStatus, result.RollbackException);
    }
    std::printf("TimeDateStamp        : 0x%08lX\n", s.TimeDateStamp);
    std::printf("SizeOfImage          : 0x%08lX\n", s.SizeOfImage);
    /*
        Read-only validation evidence: which audited build was matched and which
        code offsets the runtime signature scan derived. Confirming these is the
        safe first check on a new driver build, before any write.
    */
    std::printf("Matched build        : %ls (index %lu)\n",
        s.BuildTag[0] ? s.BuildTag : L"unknown", (unsigned long)s.BuildIndex);
    std::printf("Resolved RVAs        : global=0x%08lX boardSet=0x%08lX\n",
        (unsigned long)s.GpuGlobalRva, (unsigned long)s.BoardSetFuncRva);
    /* Expected values depend on the matched PE layout. */
    std::printf("Layout self-check    : majorRoot=0x%08lX rootInit=0x%08lX rootUpper=0x%08lX gpuTable=0x%08lX\n",
        (unsigned long)s.LayoutProbeMajorPowerRoot, (unsigned long)s.LayoutProbeRootInit,
        (unsigned long)s.LayoutProbeRootUpper, (unsigned long)s.LayoutProbeGlobalGpuTable);
    std::printf("Flags init/elig/amt  : %u / %u / %u\n", s.RootInitialized, s.Eligibility, s.AmountActive);
    std::printf("Active profile       : %lu\n", s.ActiveProfile);
    PrintPower("OEM baseline", s.OemBaseline);
    PrintPower("F7 input (+3D14)", s.CtgpTarget);
    PrintPower("amount (+3D18)", s.PpabAmount);
    PrintPower("UPPER (+3D24)", s.UpperBoundary);
    PrintPower("predicted F7", s.PredictedF7);
    PrintPower("MAX effective", s.MaxEffective);
    PrintPower("Current effective", s.CurrentEffective);
    PrintPower("Current F7", s.CurrentF7Value);
    PrintPower("Applied target", s.AppliedTarget);

    /*
        Extended read-only policy fields.

        WHERE: printed by "status" only; nothing in this tool writes them.
        WHY:   the driver has always transmitted these, but no consumer ever
               displayed them. LowerBoundary, MaxSecondary, MaxSource0Value and
               the Aux dwords describe the shape of the live NVIDIA power-policy
               entries. They are the cheapest evidence available before deciding
               whether anything beyond the audited 175-225 W window is even
               expressible on this platform.
    */
    std::printf("--- extended policy fields (read-only) ---\n");
    std::printf("RegistryCount        : %lu\n", s.RegistryCount);
    std::printf("SelectedIndex        : %lu\n", s.SelectedIndex);
    std::printf("GpuId                : 0x%08lX\n", (unsigned long)s.GpuId);
    std::printf("PolicyKey            : 0x%02X\n", (unsigned)s.PolicyKey);
    std::printf("Aux28 / Aux2C        : 0x%08lX / 0x%08lX\n",
        (unsigned long)s.Aux28, (unsigned long)s.Aux2C);
    std::printf("MaxMode/Count/Src0   : %u / %u / 0x%02X\n",
        (unsigned)s.MaxMode, (unsigned)s.MaxCount, (unsigned)s.MaxSource0);
    std::printf("CurrentMode/Count    : %u / %u\n",
        (unsigned)s.CurrentMode, (unsigned)s.CurrentCount);
    PrintPower("LowerBoundary", s.LowerBoundary);
    PrintPower("MaxSecondary", s.MaxSecondary);
    PrintPower("MaxSource0Value", s.MaxSource0Value);
    PrintPower("SupportedMin", s.SupportedMin);
    PrintPower("SupportedMax", s.SupportedMax);
    return true;
}

/*
    Read-only NVPCF/ACPI namespace enumeration.

    WHERE: "NvpwrCtl acpienum", driven by the IOCTL of the same name.
    WHAT:  prints the ACPI objects the platform declares under its NVIDIA
           platform controller device.
    WHY:   this is evidence gathering for the question "can this platform
           express more than the 225 W single ceiling?" - it evaluates no
           firmware method, so it cannot change platform state.
*/
static bool ShowAcpiEnum(HANDLE h)
{
    std::vector<unsigned char> buffer(sizeof(NVPWR_ACPI_ENUM_REPORT), 0);
    NVPWR_ACPI_ENUM_REPORT* r = reinterpret_cast<NVPWR_ACPI_ENUM_REPORT*>(buffer.data());
    DWORD got = 0;

    if (!DeviceIoControl(h, IOCTL_NVPWR_ACPI_ENUM, nullptr, 0,
            r, (DWORD)buffer.size(), &got, nullptr)) {
        std::printf("acpienum failed: Win32=%lu\n", GetLastError());
        return false;
    }

    std::printf("=== NVPCF / ACPI namespace (read-only) ===\n");
    std::printf("Report version : %lu\n", r->Version);
    std::printf("Driver status  : 0x%08lX\n", (unsigned long)r->Status);
    std::printf("Children found : %lu\n", r->ChildCount);
    std::printf("%ls", r->Text);
    return true;
}

int wmain(int argc, wchar_t** argv)
{
    if (argc < 2 || argc > 4) {
        std::printf("Usage: NvpwrCtl status | set <4050|4060|4070|4080|4090|5050|5060|5070|5070ti|5080|5090> <watts> | restore | acpienum\n");
        return 2;
    }

    HANDLE h = CreateFileW(NVPWR_DEVICE_WIN32, GENERIC_READ | GENERIC_WRITE,
        0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        std::printf("Cannot open \\\\.\\Nvpwr: Win32=%lu\n", GetLastError());
        return 3;
    }

    int rc = 0;
    if (_wcsicmp(argv[1], L"status") == 0 && argc == 2) {
        rc = ShowStatus(h) ? 0 : 4;
    } else if (_wcsicmp(argv[1], L"restore") == 0 && argc == 2) {
        DWORD got = 0;
        if (!DeviceIoControl(h, IOCTL_NVPWR_RESTORE, nullptr, 0, nullptr, 0, &got, nullptr)) {
            std::printf("Restore failed: Win32=%lu\n", GetLastError());
            rc = 5;
        }
        ShowStatus(h);
    } else if (_wcsicmp(argv[1], L"set") == 0 && argc == 4) {
        ULONG profile = ParseProfile(argv[2]);
        wchar_t* end = nullptr;
        unsigned long watts = wcstoul(argv[3], &end, 10);
        bool valid = end && *end == L'\0' && profile != NvpwrProfileUnknown;
        if (profile == NvpwrProfileRtx5050Laptop || profile == NvpwrProfileRtx5060Laptop || profile == NvpwrProfileRtx5070Laptop)
            valid = valid && watts >= 120 && watts <= 140 && (watts % 5) == 0;
        else if (profile == NvpwrProfileRtx5070TiLaptop)
            valid = valid && watts >= 145 && watts <= 180 && (watts % 5) == 0;
        else if (profile == NvpwrProfileRtx5080Laptop || profile == NvpwrProfileRtx5090Laptop)
            valid = valid && watts >= 175 && watts <= 250 && (watts % 5) == 0;
        else if (profile == NvpwrProfileRtx4090Laptop)
            valid = valid && watts >= 150 && watts <= 250 && (watts % 5) == 0;
        else if (profile == NvpwrProfileRtx4080Laptop)
            valid = valid && watts >= 150 && watts <= 225 && (watts % 5) == 0;
        else if (profile == NvpwrProfileRtx4060Laptop || profile == NvpwrProfileRtx4070Laptop)
            valid = valid && watts >= 120 && watts <= 150 && (watts % 5) == 0;
        else if (profile == NvpwrProfileRtx4050Laptop)
            valid = valid && watts >= 115 && watts <= 140 && (watts % 5) == 0;
        if (!valid) {
            std::printf("4090: 150..250 W; 4080: 150..225 W; 4060/4070: 120..150 W; 4050: 115..140 W;\n"
                        "5050/5060/5070: OEM 115 W + experimental 120..140 W step 5; 5070ti: 145..180 W step 5; 5080/5090: 175..250 W step 5 (250 W unvalidated).\n");
            CloseHandle(h);
            return 2;
        }
        NVPWR_SET_POWER req{};
        req.Version = NVPWR_SET_VERSION;
        req.TargetMilliwatts = (ULONG)watts * 1000u;
        req.Profile = profile;
        DWORD got = 0;
        if (!DeviceIoControl(h, IOCTL_NVPWR_SET_POWER, &req, sizeof(req), nullptr, 0, &got, nullptr)) {
            std::printf("Set failed: Win32=%lu\n", GetLastError());
            rc = 6;
        }
        ShowStatus(h);
    } else if (_wcsicmp(argv[1], L"acpienum") == 0 && argc == 2) {
        rc = ShowAcpiEnum(h) ? 0 : 7;
    } else {
        std::printf("Usage: NvpwrCtl status | set <4050|4060|4070|4080|4090|5050|5060|5070|5070ti|5080|5090> <watts> | restore | acpienum\n");
        rc = 2;
    }

    CloseHandle(h);
    return rc;
}
