#pragma once

#ifdef _KERNEL_MODE
#include <ntddk.h>
#else
#include <Windows.h>
#include <winioctl.h>
#endif

#define NVPWR_DEVICE_WIN32 L"\\\\.\\Nvpwr"
#define NVPWR_STATUS_VERSION 10u
#define NVPWR_SET_VERSION 2u

/*
    Access bits
    -----------
    STATUS is a pure read of policy state, so FILE_READ_ACCESS is correct.
    SET_POWER and RESTORE mutate NVIDIA kernel policy, so they are declared
    FILE_WRITE_ACCESS. Previously both were declared FILE_READ_ACCESS, which
    meant a handle opened read-only could legitimately issue a power write.
*/
#define IOCTL_NVPWR_STATUS    CTL_CODE(FILE_DEVICE_UNKNOWN, 0x800, METHOD_BUFFERED, FILE_READ_ACCESS)
#define IOCTL_NVPWR_SET_POWER CTL_CODE(FILE_DEVICE_UNKNOWN, 0x801, METHOD_BUFFERED, FILE_WRITE_ACCESS)
#define IOCTL_NVPWR_RESTORE   CTL_CODE(FILE_DEVICE_UNKNOWN, 0x802, METHOD_BUFFERED, FILE_WRITE_ACCESS)

typedef enum _NVPWR_GPU_PROFILE {
    NvpwrProfileUnknown = 0,
    NvpwrProfileRtx5070TiLaptop = 1,
    NvpwrProfileRtx5080Laptop = 2,
    NvpwrProfileRtx5090Laptop = 3,
    NvpwrProfileRtx5050Laptop = 4,
    NvpwrProfileRtx5060Laptop = 5,
    NvpwrProfileRtx5070Laptop = 6,
    /* RTX 40 Series Laptop (Ada Lovelace). Appended at the end so the existing
       IOCTL ABI values above are never renumbered. */
    NvpwrProfileRtx4090Laptop = 7,
    NvpwrProfileRtx4080Laptop = 8,
    NvpwrProfileRtx4070Laptop = 9,
    NvpwrProfileRtx4060Laptop = 10,
    NvpwrProfileRtx4050Laptop = 11
} NVPWR_GPU_PROFILE;

typedef enum _NVPWR_STATE {
    NvpwrStateUnknown = 0,
    NvpwrStateArmed = 1,
    NvpwrStateApplied = 2,
    NvpwrStateMixed = 3,
    NvpwrStateWrongBuild = 4,
    NvpwrStateModuleNotFound = 5,
    NvpwrStateGpuNotFound = 6,
    NvpwrStateContextInvalid = 7,
    NvpwrStatePreconditionNotReady = 8,
    NvpwrStateStockBaseline = 9
} NVPWR_STATE;

typedef enum _NVPWR_DETAIL {
    NvpwrDetailOk = 0,
    NvpwrDetailPeIdentity = 1,
    NvpwrDetailCodeSignature = 2,
    NvpwrDetailGlobalPointer = 3,
    NvpwrDetailGpuTable = 4,
    NvpwrDetailMajorObject = 5,
    NvpwrDetailPowerRoot = 6,
    NvpwrDetailLookupFunction = 7,
    NvpwrDetailBoardObject = 8,
    NvpwrDetailBoardHandler = 9,
    NvpwrDetailSelector2Layout = 10,
    NvpwrDetailSelector3F7 = 11,
    NvpwrDetailTestState = 12,
    NvpwrDetailBoardSet = 13,
    NvpwrDetailVerify = 14,
    NvpwrDetailTargetRange = 15,
    NvpwrDetailLayoutImmediate = 16,
    NvpwrDetailUnsupportedBuild = 17
} NVPWR_DETAIL;

/* ABI 10: stages identify operations, never addresses. */
typedef enum _NVPWR_STAGE {
    NvpwrStageNone = 0,
    NvpwrStageSections = 1,
    NvpwrStageScan = 2,
    NvpwrStageRegistry = 3,
    NvpwrStageImageField = 4,
    NvpwrStagePE = 5,
    NvpwrStageSource = 6,
    NvpwrStagePrediction = 7,
    NvpwrStageGlobal = 8,
    NvpwrStageTable = 9,
    NvpwrStageCount = 10,
    NvpwrStageEntry = 11,
    NvpwrStageRoot = 12,
    NvpwrStagePolicy = 13,
    NvpwrStageLookup = 14,
    NvpwrStageBoard = 15,
    NvpwrStageHandler = 16,
    NvpwrStageSnapshot = 17,
    NvpwrStageBoardSet = 18,
    NvpwrStageAmount = 19,
    NvpwrStageEligibility = 20,
    NvpwrStageRootWrite = 21,
    NvpwrStageBaseline = 22
} NVPWR_STAGE;

#ifndef _KERNEL_MODE
static inline const wchar_t* NvpwrStageName(ULONG stage) {
    switch (stage) {
    case NvpwrStageNone: return L"None";
    case NvpwrStageSections: return L"Sections";
    case NvpwrStageScan: return L"Scan";
    case NvpwrStageRegistry: return L"Registry";
    case NvpwrStageImageField: return L"ImageField";
    case NvpwrStagePE: return L"PE";
    case NvpwrStageSource: return L"Source";
    case NvpwrStagePrediction: return L"Prediction";
    case NvpwrStageGlobal: return L"Global";
    case NvpwrStageTable: return L"Table";
    case NvpwrStageCount: return L"Count";
    case NvpwrStageEntry: return L"Entry";
    case NvpwrStageRoot: return L"Root";
    case NvpwrStagePolicy: return L"Policy";
    case NvpwrStageLookup: return L"Lookup";
    case NvpwrStageBoard: return L"Board";
    case NvpwrStageHandler: return L"Handler";
    case NvpwrStageSnapshot: return L"Snapshot";
    case NvpwrStageBoardSet: return L"BoardSet";
    case NvpwrStageAmount: return L"Amount";
    case NvpwrStageEligibility: return L"Eligibility";
    case NvpwrStageRootWrite: return L"RootWrite";
    case NvpwrStageBaseline: return L"Baseline";
    default: return L"Unknown";
    }
}
#endif

#define NVPWR_ROLLBACK_NONE     0u
#define NVPWR_ROLLBACK_VERIFIED 1u
#define NVPWR_ROLLBACK_FAILED   2u
#define NVPWR_ROLLBACK_UNSAFE   3u

typedef struct _NVPWR_RESULT {
    ULONG Operation; /* 0 none, 1 set, 2 restore */
    LONG Status;
    ULONG Stage;
    ULONG ExceptionCode;
    ULONG NvidiaStatus;
    ULONG Rollback;
    LONG RollbackStatus;
    ULONG RollbackStage;
    ULONG RollbackException;
    ULONG RollbackNvStatus;
} NVPWR_RESULT;

#define NVPWR_BUILD_TAG_MAX 16

#pragma pack(push, 8)
typedef struct _NVPWR_SET_POWER {
    ULONG Version;
    ULONG TargetMilliwatts;
    ULONG Profile;
    ULONG Reserved;
} NVPWR_SET_POWER;

/*
    NVPWR_STATUS deliberately contains NO kernel pointers.

    An earlier revision returned ModuleBase, DriverGlobal, GpuTable,
    MajorObject, PowerRoot, LookupFunction, BoardObject and BoardSetFunction to
    user mode. That is a KASLR information leak: any process able to open the
    device could read live kernel addresses. Identity of the matched NVIDIA
    module is now reported as PE header values (TimeDateStamp / SizeOfImage)
    plus the matched build tag, and resolved code offsets are reported as RVAs
    (static, non-randomised) for audit purposes only.
*/
typedef struct _NVPWR_STATUS {
    ULONG Version;
    ULONG State;
    LONG LastNtStatus;
    ULONG Detail;

    ULONG TimeDateStamp;
    ULONG SizeOfImage;
    wchar_t BuildTag[NVPWR_BUILD_TAG_MAX];
    ULONG BuildIndex;
    ULONG GpuGlobalRva;
    ULONG BoardSetFuncRva;
    /*
        Layout self-check evidence: the four struct offsets read back out of the
        live NVIDIA image and compared against the values this build was compiled
        with. 0xFFFFFFFF means the immediate could not be read. Reporting them
        turns a failed layout guard into something diagnosable from user mode.
    */
    ULONG LayoutProbeMajorPowerRoot;
    ULONG LayoutProbeRootInit;
    ULONG LayoutProbeRootUpper;
    ULONG LayoutProbeGlobalGpuTable;

    ULONG RegistryCount;
    ULONG SelectedIndex;
    ULONG GpuId;
    ULONG Reserved0;

    UCHAR RootInitialized;
    UCHAR Eligibility;
    UCHAR AmountActive;
    UCHAR PolicyKey;
    ULONG CtgpTarget;
    ULONG PpabAmount;
    ULONG LowerBoundary;
    ULONG UpperBoundary;
    ULONG Aux28;
    ULONG Aux2C;

    UCHAR MaxMode;
    UCHAR MaxCount;
    UCHAR MaxSource0;
    UCHAR CurrentMode;
    UCHAR CurrentCount;
    UCHAR Reserved1[3];
    ULONG MaxEffective;
    ULONG MaxSecondary;
    ULONG MaxSource0Value;
    ULONG CurrentEffective;
    ULONG CurrentF7Value;
    ULONG PredictedF7;

    ULONG AppliedTarget;
    ULONG LastNvStatus;

    ULONG OemBaseline;
    ULONG ActiveProfile;
    ULONG SupportedMin;
    ULONG SupportedMax;
    ULONG QueryFaultStage;
    ULONG QueryException;
    NVPWR_RESULT LastOperation;
} NVPWR_STATUS;

/*
    Read-only NVPCF/ACPI namespace enumeration report.

    WHERE: IOCTL_NVPWR_ACPI_ENUM, issued by "NvpwrCtl acpienum".
    WHAT:  the ACPI namespace children declared under the NVIDIA platform
           controller device, as returned by IOCTL_ACPI_ENUM_CHILDREN.
    WHY:   the XMG 250 W contract manipulates NVPCF tables that this project has
           no access code for - that ability lives in the vendored XMG driver.
           Listing the declared objects is the only step that produces evidence
           without evaluating a firmware method, so it is the safe way to find
           out what surface actually exists on a given platform.
*/
#define NVPWR_ACPI_ENUM_VERSION 1u
#define NVPWR_ACPI_TEXT_MAX 8192

typedef struct _NVPWR_ACPI_ENUM_REPORT {
    ULONG Version;
    LONG Status;       /* NTSTATUS of the underlying enumeration */
    ULONG ChildCount;
    ULONG TextLength;  /* wchar_t units written, excluding the terminator */
    wchar_t Text[NVPWR_ACPI_TEXT_MAX];
} NVPWR_ACPI_ENUM_REPORT;

#define IOCTL_NVPWR_ACPI_ENUM CTL_CODE(FILE_DEVICE_UNKNOWN, 0x803, METHOD_BUFFERED, FILE_READ_ACCESS)
#pragma pack(pop)
