#include <ntddk.h>
#include <ntimage.h>
#include <aux_klib.h>
#include <wdmsec.h>
#include "..\\shared\\nvpwr_ioctl.h"

/*
    NVPWR 3.0 — BUILD-AGNOSTIC POWER CONTROL — REVIEW / DEBUG NOTES

    WHERE:
      This driver never patches nvlddmkm.sys on disk and does not patch NVIDIA
      executable code. It resolves the loaded NVIDIA kernel image, locates
      NVIDIA's live power-policy objects, changes the policy data fields used by
      the native generator, and calls NVIDIA's existing native setters.

    WHICH BUILD:
      Code RVAs are resolved by runtime signature scan against a table of
      audited PE identities, and the compiled-in struct offsets are verified
      against immediates read back from the live image. See the
      "BUILD-AGNOSTIC RESOLUTION" block below.

    WHAT:
      root+3D14  = base / cTGP input
      root+3D18  = dynamic amount (our controlled model uses 25 W)
      root+3D24  = F7 saturation ceiling / UPPER
      selector2  = Board MAX (source FE)
      selector3  = CURRENT, including source F7 produced by NVIDIA's generator

    WHY TWO PHASES:
      Phase A changes base+amount while MAX/UPPER remain at the saved OEM
      ceiling. This proves that the real NVIDIA generator produces the expected
      staged state before the ceiling itself is raised.
      Phase B raises selector2/MAX and root+3D24/UPPER.
      Phase C re-runs NVIDIA's native generator and verifies that MAX, CURRENT,
      F7 and UPPER converge on the requested target.

    FAIL-CLOSED:
      Exact PE identity and machine-code signatures are checked before any
      mutation. On a failed transition we attempt to restore the exact baseline
      captured before the first write in this driver session.

    LOGGING:
      Kernel diagnostics use DbgPrintEx and are prefixed with [NVPWR].
      User-mode GUI activity is also written to
      C:\\ProgramData\\NvpwrControl\\nvpwr-control.log.
*/

#define NVPWR_LOG_INFO(...) \
    DbgPrintEx(DPFLTR_IHVDRIVER_ID, DPFLTR_INFO_LEVEL, "[NVPWR][INFO] " __VA_ARGS__)
#define NVPWR_LOG_WARN(...) \
    DbgPrintEx(DPFLTR_IHVDRIVER_ID, DPFLTR_WARNING_LEVEL, "[NVPWR][WARN] " __VA_ARGS__)
#define NVPWR_LOG_ERROR(...) \
    DbgPrintEx(DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "[NVPWR][ERROR] " __VA_ARGS__)

#define NVPWR_TAG 'RWPN'
/* nvlddmkm carries more than 32 sections (34 on the audited images). */
#define NVPWR_MAX_SECTIONS 64

/*
    BUILD-AGNOSTIC RESOLUTION
    -----------------------------------------------------------------------
    Earlier revisions pinned a single expected PE identity (616.92) and the RVA
    of every NVIDIA object. One driver update therefore made the whole power
    path fail closed forever, and every field offset was an unverifiable
    assumption baked into the source.

    Resolution is now layered:

      1. Known-build table -- only the PE identity (TimeDateStamp +
         SizeOfImage) is enumerated, one row per audited release.
      2. Runtime signature scanning -- code RVAs are located by searching the
         loaded image for audited byte patterns. A release that only shifts
         code (for example 617.14) needs a table row, not new offsets.
      3. Layout self-verification -- the struct offsets that appear as
         immediates inside those matched instructions are read back out of the
         live image and compared with the compiled-in OFF_* values. If NVIDIA
         ever changes a field offset, the signature stops matching or this
         check fails, and the driver fails closed instead of writing to the
         wrong field.

    Adding a future release = add one g_KnownBuilds row and re-verify that the
    signatures still resolve uniquely. No offset edits required.
*/
typedef struct _NVPWR_KNOWN_BUILD {
    ULONG TimeDateStamp;
    ULONG SizeOfImage;
    const wchar_t* Tag;
} NVPWR_KNOWN_BUILD;

#include "known_builds.h"
#include "layout_621.h"
#define NVPWR_KNOWN_BUILD_COUNT (sizeof(g_KnownBuilds) / sizeof(g_KnownBuilds[0]))
#define NVPWR_BUILD_INDEX_NONE  0xFFFFFFFFu

typedef struct _NVPWR_ANCHORS {
    ULONG GpuGlobalRva;      /* data pointer: NVIDIA global GPU state */
    ULONG GpuRegistryFnRva;  /* code: reads the global above */
    ULONG F7UpperLoadRva;    /* code: loads root+0x3D24 (UPPER) */
    ULONG F7RecordRva;       /* code: writes the F7 record */
    ULONG SetAmountRva;      /* code: native dynamic-amount setter */
    ULONG SetEligRva;        /* code: native eligibility setter + generator */
} NVPWR_ANCHORS;

#define OFF_GLOBAL_GPU_TABLE     0x0208u
#define OFF_TABLE_ENTRY_PTR      0x48A48u
#define OFF_TABLE_ENTRY_GPUID    0x48A50u
#define OFF_TABLE_COUNT          0x48C48u
#define GPU_ENTRY_STRIDE         0x10u
#define GPU_COUNT_MAX            32u

#define OFF_MAJOR_POWER_ROOT     0x25B0u
#define OFF_ROOT_REGISTRY        0x1CC0u
#define OFF_ROOT_LOOKUP_FN       0x1CF8u
#define OFF_ROOT_INIT            0x3D10u
#define OFF_ROOT_ELIG            0x3D11u
#define OFF_ROOT_AMOUNT_ACTIVE   0x3D12u
#define OFF_ROOT_CTGP            0x3D14u
#define OFF_ROOT_AMOUNT          0x3D18u
#define OFF_ROOT_POLICY_KEY      0x3D1Cu
#define OFF_ROOT_LOWER           0x3D20u
#define OFF_ROOT_UPPER           0x3D24u
#define OFF_ROOT_AUX28           0x3D28u
#define OFF_ROOT_AUX2C           0x3D2Cu

#define OFF_BOARD_SET_FN         0x2D0u
#define OFF_SELECTOR2            0x104u
#define OFF_SELECTOR3            0x1F4u

#define SLOT_MODE                0x00u
#define SLOT_COUNT               0x01u
#define SLOT_EFFECTIVE           0x04u
#define SLOT_SECONDARY           0x08u
#define SLOT_SOURCE_ID0          0x0Cu
#define SLOT_SOURCE_VALUE0       0x10u
#define SLOT_SOURCE_STRIDE       0x08u
#define SLOT_SOURCE_MAX          8u

#define SOURCE_FE                0xFEu
#define SOURCE_F7                0xF7u
#define SELECTOR_MAX             2u

#define POWER_LOW_STOCK           115000u
#define POWER_LOW_MIN             120000u
#define POWER_LOW_MAX             140000u
#define POWER_5070_STOCK          140000u
#define POWER_5070_MIN            145000u
#define POWER_5070_MAX            180000u
#define POWER_HIGH_MIN            175000u
#define POWER_HIGH_MAX            250000u
/* RTX 40 Series Laptop Power Constants */
#define POWER_4050_STOCK          115000u
#define POWER_4050_MIN            115000u
#define POWER_4050_MAX            140000u
#define POWER_4060_STOCK          140000u
#define POWER_4060_MIN            120000u
#define POWER_4060_MAX            150000u
#define POWER_4070_STOCK          140000u
#define POWER_4070_MIN            120000u
#define POWER_4070_MAX            150000u
#define POWER_4080_STOCK          175000u
#define POWER_4080_MIN            150000u
#define POWER_4080_MAX            225000u
#define POWER_4090_STOCK          175000u
#define POWER_4090_MIN            150000u
#define POWER_4090_MAX            250000u
#define POWER_ABSOLUTE_MIN        115000u
#define POWER_ABSOLUTE_MAX        250000u
#define POWER_STEP                5000u
#define PPAB_FIXED               25000u
#define INVALID_POWER            0xFFFFFFFFu

/*
    Signatures are matched against the loaded image and each must resolve
    uniquely, otherwise resolution fails closed.

    The GPU-registry pattern deliberately keeps only the audited tail. The bytes
    preceding it are a RIP-relative load whose displacement changes whenever the
    global moves, so the displacement is decoded from the live image instead of
    being compared against a baked-in constant.
*/
static const UCHAR g_SigGpuRegistryTail[] = {
    0x44,0x8B,0xD9,0x4C,0x8B,0x88,0x08,0x02,0x00,0x00
};
static const UCHAR g_SigUpperLoad[] = { 0x44,0x8B,0x8B,0x24,0x3D,0x00,0x00 };
static const UCHAR g_SigF7Record[] = { 0x66,0xC7,0x44,0x24,0x48,0xF7,0x03 };
/*
    The board type-0 setter prologue is NOT unique in the image, so it is never
    used as a locator. It only sanity-checks the function pointer that is read
    from the live board object.
*/
static const UCHAR g_SigBoardSetPrologue[] = {
    0x48,0x89,0x5C,0x24,0x08,0x48,0x89,0x6C,0x24,0x10,0x48,0x89,0x74,0x24,0x18
};
static const UCHAR g_SigSetAmount[] = {
    0x48,0x83,0xEC,0x38,0x48,0x8B,0x81,0xB0,0x25,0x00,0x00,0x44,0x8B,0xC2,0x80,0xB8,0x10,0x3D,0x00,0x00,0x00
};
static const UCHAR g_SigSetElig[] = {
    0x48,0x83,0xEC,0x28,0x48,0x8B,0x81,0xB0,0x25,0x00,0x00,0x80,0xB8,0x10,0x3D,0x00,0x00,0x00
};

static PDEVICE_OBJECT g_DeviceObject = NULL;
static UNICODE_STRING g_SymbolicLink;
static KMUTEX g_OperationMutex;
static volatile ULONG g_LastNvStatus = 0;
static volatile ULONG g_Stage;
static volatile BOOLEAN g_Writing, g_RollingBack;
static NVPWR_RESULT g_Result;
/* Tracks one controlled session. NVIDIA objects are not pinned; address equality
   is only a guard until explicit restore or reboot. */
static BOOLEAN g_MutationAttempted = FALSE;
static PVOID g_MutatedRoot = NULL;
static PVOID g_MutatedBoard = NULL;
static BOOLEAN g_SavedValid = FALSE;
static UCHAR g_SavedEligibility = 0;
static UCHAR g_SavedAmountActive = 0;
static ULONG g_SavedInput14 = 0;
static ULONG g_SavedAmount18 = 0;
static ULONG g_SavedUpper24 = 0;
static ULONG g_MutatedGpuId = 0;
static ULONG g_ActiveProfile = NvpwrProfileUnknown;
/*
    Identity of the resolved NVIDIA objects for a baseline recovered from an
    earlier driver session (see PersistBaseline). Kernel addresses are
    deliberately not persisted, so these non-pointer values stand in for the
    pointer comparison used by a same-session capture.
*/
static ULONG g_SavedTimeDateStamp = 0;
static ULONG g_SavedSizeOfImage = 0;
static ULONG g_SavedSelectedIndex = 0;

typedef PVOID (*PFN_POLICY_LOOKUP)(PVOID Registry, ULONG Key);
typedef ULONG (*PFN_BOARD_SET)(
    PVOID Major,
    PVOID Root,
    PVOID Board,
    ULONG Selector,
    ULONG Source,
    ULONG Value);
typedef ULONG (*PFN_SET_AMOUNT)(PVOID Major, ULONG Amount);
typedef ULONG (*PFN_SET_ELIG)(PVOID Major, ULONG Eligible);

typedef struct _NVPWR_CONTEXT {
    PUCHAR Base;
    ULONG ModuleSize;
    ULONG TimeDateStamp;
    ULONG SizeOfImage;
    NVPWR_ANCHORS Anchors;
    ULONG BuildIndex;
    const wchar_t* BuildTag;
    ULONG BoardSetRva;
    ULONG LayoutProbe[4];
    BOOLEAN Layout621;
    ULONG RegistryCount;
    ULONG SelectedIndex;
    ULONG GpuId;
    PVOID Major;
    PVOID Root;
    PVOID Board;
    PFN_BOARD_SET BoardSet;
    PFN_SET_AMOUNT SetAmount;
    PFN_SET_ELIG SetEligibility;
} NVPWR_CONTEXT;

/* Only the contiguous generator fields moved together. Root itself must stay
   unmodified for native calls and for checking the saved object's identity. */
#define POLICY_OFFSET(ctx, field) ((field) + ((ctx)->Layout621 ? (KMD621_INIT - OFF_ROOT_INIT) : 0u))
C_ASSERT(KMD621_UPPER - KMD621_INIT == OFF_ROOT_UPPER - OFF_ROOT_INIT);
C_ASSERT(KMD621_COUNT - KMD621_ENTRIES == GPU_COUNT_MAX * GPU_ENTRY_STRIDE);
C_ASSERT(sizeof(g_621UpperLoad) == sizeof(g_SigUpperLoad));
C_ASSERT(sizeof(g_621SetAmount) == sizeof(g_SigSetAmount));
C_ASSERT(sizeof(g_621SetEligibility) == sizeof(g_SigSetElig));

static BOOLEAN BytesEqual(const UCHAR* A, const UCHAR* B, SIZE_T N)
{
    SIZE_T i;
    for (i = 0; i < N; ++i) {
        if (A[i] != B[i]) return FALSE;
    }
    return TRUE;
}

static BOOLEAN IsKernelPointer(PVOID P)
{
    return P != NULL && (ULONG_PTR)P >= (ULONG_PTR)MmSystemRangeStart;
}

static BOOLEAN IsInsideImage(const NVPWR_CONTEXT* Ctx, PVOID P)
{
    ULONG_PTR p, b, e;
    if (!Ctx || !Ctx->Base || !P) return FALSE;
    p = (ULONG_PTR)P;
    b = (ULONG_PTR)Ctx->Base;
    e = b + Ctx->SizeOfImage;
    return p >= b && p < e;
}

/* --- build-agnostic image inspection ------------------------------------ */

typedef struct _NVPWR_SECTION_INFO {
    ULONG Rva;
    ULONG Size;
    BOOLEAN Executable;
} NVPWR_SECTION_INFO;

/*
    Walk the PE sections of the loaded image. Scanning is restricted to mapped
    section extents so no page outside the image is touched, and the executable
    flag lets callers tell code RVAs from data RVAs.
*/
static BOOLEAN ForEachSection(const NVPWR_CONTEXT* Ctx, NVPWR_SECTION_INFO* Sections,
    ULONG Max, PULONG Count)
{
    PIMAGE_DOS_HEADER dos;
    PIMAGE_NT_HEADERS64 nt;
    PIMAGE_SECTION_HEADER sec;
    ULONG i, n, out;

    if (!Ctx || !Ctx->Base || !Sections || !Count) return FALSE;
    *Count = 0;

    g_Stage = NvpwrStageSections;
    dos = (PIMAGE_DOS_HEADER)Ctx->Base;
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return FALSE;
    nt = (PIMAGE_NT_HEADERS64)(Ctx->Base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) return FALSE;
    sec = IMAGE_FIRST_SECTION(nt);
    n = nt->FileHeader.NumberOfSections;
    out = 0;
    for (i = 0; i < n && out < Max; ++i) {
        /*
            A mapped image occupies VirtualSize, not the on-disk raw size.
            The tail of a section frequently has no raw data and several
            sections are pure uninitialised space (SizeOfRawData == 0):
            on the audited 617.14 image .data has vsize 0x2D6F88 but
            rsize 0x25F000. Taking the smaller of the two put the NVIDIA
            global-state RVA outside its own section, which failed the
            anchor resolution closed. Use the virtual extent.
        */
        ULONG vsize = sec[i].Misc.VirtualSize;
        ULONG rsize = sec[i].SizeOfRawData;
        ULONG size = (vsize != 0) ? vsize : rsize;
        ULONG rva = sec[i].VirtualAddress;
        if (size == 0) continue;
        if (rva >= Ctx->SizeOfImage) continue;
        if (rva + size > Ctx->SizeOfImage) size = Ctx->SizeOfImage - rva;
        Sections[out].Rva = rva;
        Sections[out].Size = size;
        Sections[out].Executable =
            (sec[i].Characteristics & IMAGE_SCN_MEM_EXECUTE) ? TRUE : FALSE;
        ++out;
    }
    *Count = out;
    return TRUE;
}

static BOOLEAN IsRvaInImage(const NVPWR_CONTEXT* Ctx, ULONG Rva)
{
    NVPWR_SECTION_INFO sections[NVPWR_MAX_SECTIONS];
    ULONG count = 0, i;

    if (!ForEachSection(Ctx, sections, NVPWR_MAX_SECTIONS, &count)) return FALSE;
    for (i = 0; i < count; ++i) {
        if (Rva >= sections[i].Rva && Rva < sections[i].Rva + sections[i].Size) return TRUE;
    }
    return FALSE;
}

static BOOLEAN IsRvaInExecutableSection(const NVPWR_CONTEXT* Ctx, ULONG Rva)
{
    NVPWR_SECTION_INFO sections[NVPWR_MAX_SECTIONS];
    ULONG count = 0, i;

    if (!ForEachSection(Ctx, sections, NVPWR_MAX_SECTIONS, &count)) return FALSE;
    for (i = 0; i < count; ++i) {
        if (!sections[i].Executable) continue;
        if (Rva >= sections[i].Rva && Rva < sections[i].Rva + sections[i].Size) return TRUE;
    }
    return FALSE;
}

/*
    Search every executable section for exactly one occurrence of Pattern.
    Two or more matches are a failure: an ambiguous anchor must never be used to
    call into NVIDIA code.
*/
static BOOLEAN ScanImageForPattern(const NVPWR_CONTEXT* Ctx, const UCHAR* Pattern,
    SIZE_T Length, ULONG* FoundRva)
{
    NVPWR_SECTION_INFO sections[NVPWR_MAX_SECTIONS];
    ULONG count = 0, i;
    BOOLEAN found = FALSE;
    ULONG hit = 0;

    if (!Ctx || !Ctx->Base || !Pattern || Length == 0 || !FoundRva) return FALSE;
    if (!ForEachSection(Ctx, sections, NVPWR_MAX_SECTIONS, &count)) return FALSE;

    g_Stage = NvpwrStageScan;
    for (i = 0; i < count; ++i) {
        PUCHAR start;
        SIZE_T size, j;
        if (!sections[i].Executable) continue;
        if (Length > sections[i].Size) continue;
        start = Ctx->Base + sections[i].Rva;
        size = sections[i].Size;
        for (j = 0; j + Length <= size; ++j) {
            if (BytesEqual(start + j, Pattern, Length)) {
                if (found) return FALSE;
                found = TRUE;
                hit = sections[i].Rva + (ULONG)j;
            }
        }
    }

    if (!found) return FALSE;
    *FoundRva = hit;
    return TRUE;
}

/*
    Resolve the NVIDIA global GPU-state pointer.

    The function that owns the GPU table begins with "mov rax,[rip+disp32]"
    immediately followed by the audited tail. The displacement changes whenever
    the global moves, so it is decoded from the live image rather than compared
    against a baked-in constant: target RVA = tail RVA + disp32.
*/
static BOOLEAN ResolveGpuRegistry(const NVPWR_CONTEXT* Ctx, ULONG* FnRva, ULONG* GlobalRva)
{
    ULONG tailRva = 0;

    if (!FnRva || !GlobalRva) return FALSE;
    if (!ScanImageForPattern(Ctx, g_SigGpuRegistryTail, sizeof(g_SigGpuRegistryTail), &tailRva))
        return FALSE;
    if (tailRva < 7) return FALSE;

    g_Stage = NvpwrStageRegistry;
    {
        PUCHAR fn = Ctx->Base + tailRva - 7;
        LONG disp = 0;
        LONGLONG target;

        if (fn[0] != 0x48 || fn[1] != 0x8B || fn[2] != 0x05) return FALSE;
        RtlCopyMemory(&disp, fn + 3, sizeof(disp));
        target = (LONGLONG)tailRva + (LONGLONG)disp;
        if (target <= 0 || target > 0xFFFFFFFFll) return FALSE;
        if (!IsRvaInImage(Ctx, (ULONG)target)) return FALSE;
        *FnRva = tailRva - 7;
        *GlobalRva = (ULONG)target;
    }
    return TRUE;
}

static BOOLEAN ReadImageU32(const NVPWR_CONTEXT* Ctx, ULONG Rva, ULONG* Value)
{
    if (!Value) return FALSE;
    g_Stage = NvpwrStageImageField;
    *Value = *(volatile ULONG*)(Ctx->Base + Rva);
    return TRUE;
}

/*
    Layer 3 check: the compiled-in struct offsets must equal the offsets that
    are actually encoded as immediates inside the matched instructions. Every
    previously unverifiable offset assumption becomes a live check.
*/
static BOOLEAN ValidateLayoutImmediates(NVPWR_CONTEXT* Ctx)
{
    ULONG v = 0;
    const ULONG major = Ctx->Layout621 ? KMD621_MAJOR : OFF_MAJOR_POWER_ROOT;
    const ULONG init = POLICY_OFFSET(Ctx, OFF_ROOT_INIT);
    const ULONG upper = POLICY_OFFSET(Ctx, OFF_ROOT_UPPER);
    /* Start of g_SigGpuRegistryTail, i.e. the instruction after the load. */
    ULONG tailRva = Ctx->Anchors.GpuRegistryFnRva + 7;

    /*
        Immediate byte offsets, derived from the audited instruction encodings:
          SetAmount  48 83 EC 38 | 48 8B 81 <disp32> | 44 8B C2 | 80 B8 <disp32> 00
                     disp32 for 0x25B0 starts at +7, for 0x3D10 at +16
          UpperLoad  44 8B 8B <disp32>            disp32 starts at +3
          GpuRegistry tail  44 8B D9 4C 8B 88 <disp32>   disp32 starts at +6
    */
    Ctx->LayoutProbe[0] = ReadImageU32(Ctx, Ctx->Anchors.SetAmountRva + 7, &v) ? v : 0xFFFFFFFFu;
    Ctx->LayoutProbe[1] = ReadImageU32(Ctx, Ctx->Anchors.SetAmountRva + 16, &v) ? v : 0xFFFFFFFFu;
    Ctx->LayoutProbe[2] = ReadImageU32(Ctx, Ctx->Anchors.F7UpperLoadRva + 3, &v) ? v : 0xFFFFFFFFu;
    Ctx->LayoutProbe[3] = ReadImageU32(Ctx, tailRva + 6, &v) ? v : 0xFFFFFFFFu;

    if (Ctx->LayoutProbe[0] != major) {
        NVPWR_LOG_ERROR("ValidateLayoutImmediates: OFF_MAJOR_POWER_ROOT live=0x%lX built=0x%lX\n",
            Ctx->LayoutProbe[0], major);
        return FALSE;
    }
    if (Ctx->LayoutProbe[1] != init) {
        NVPWR_LOG_ERROR("ValidateLayoutImmediates: OFF_ROOT_INIT live=0x%lX built=0x%lX\n",
            Ctx->LayoutProbe[1], init);
        return FALSE;
    }
    if (Ctx->LayoutProbe[2] != upper) {
        NVPWR_LOG_ERROR("ValidateLayoutImmediates: OFF_ROOT_UPPER live=0x%lX built=0x%lX\n",
            Ctx->LayoutProbe[2], upper);
        return FALSE;
    }
    if (Ctx->LayoutProbe[3] != OFF_GLOBAL_GPU_TABLE) {
        NVPWR_LOG_ERROR("ValidateLayoutImmediates: OFF_GLOBAL_GPU_TABLE live=0x%lX built=0x%lX\n",
            Ctx->LayoutProbe[3], OFF_GLOBAL_GPU_TABLE);
        return FALSE;
    }
    return TRUE;
}

static NTSTATUS FindNvidiaModuleInList(
    _In_reads_(count) PAUX_MODULE_EXTENDED_INFO modules, ULONG count,
    PUCHAR* ImageBase, PULONG ImageSize)
{
    ULONG i;
    ANSI_STRING wanted;
    RtlInitAnsiString(&wanted, "nvlddmkm.sys");
    for (i = 0; i < count; ++i) {
        ANSI_STRING current;
        const USHORT offset = modules[i].FileNameOffset;
        if (offset >= sizeof(modules[i].FullPathName)) continue;
        current.Buffer = (PCHAR)&modules[i].FullPathName[offset];
        current.MaximumLength = (USHORT)(sizeof(modules[i].FullPathName) - offset);
        current.Length = 0;
        while (current.Length < current.MaximumLength && current.Buffer[current.Length]) ++current.Length;
        if (current.Length == current.MaximumLength) continue;
        if (RtlEqualString(&current, &wanted, TRUE)) {
            *ImageBase = (PUCHAR)modules[i].BasicInfo.ImageBase;
            *ImageSize = modules[i].ImageSize;
            NVPWR_LOG_INFO("FindNvlddmkm: base=%p moduleSize=0x%lX\n", *ImageBase, *ImageSize);
            return STATUS_SUCCESS;
        }
    }

    return STATUS_NOT_FOUND;
}

static NTSTATUS FindNvlddmkm(PUCHAR* ImageBase, PULONG ImageSize)
{
    NTSTATUS status;
    ULONG bytes = 0;
    PAUX_MODULE_EXTENDED_INFO modules = NULL;
    ULONG capacity;

    if (!ImageBase || !ImageSize) return STATUS_INVALID_PARAMETER;
    *ImageBase = NULL;
    *ImageSize = 0;

    status = AuxKlibInitialize();
    if (!NT_SUCCESS(status)) return status;

    status = AuxKlibQueryModuleInformation(&bytes, sizeof(AUX_MODULE_EXTENDED_INFO), NULL);
    if (!NT_SUCCESS(status) || bytes < sizeof(AUX_MODULE_EXTENDED_INFO))
        return NT_SUCCESS(status) ? STATUS_NOT_FOUND : status;

    capacity = bytes;
    modules = (PAUX_MODULE_EXTENDED_INFO)ExAllocatePool2(POOL_FLAG_NON_PAGED, capacity, NVPWR_TAG);
    if (!modules) return STATUS_INSUFFICIENT_RESOURCES;
    RtlZeroMemory(modules, bytes);

    status = AuxKlibQueryModuleInformation(&bytes, sizeof(AUX_MODULE_EXTENDED_INFO), modules);
    if (NT_SUCCESS(status) && bytes > capacity) status = STATUS_BUFFER_TOO_SMALL;
    if (!NT_SUCCESS(status)) {
        ExFreePoolWithTag(modules, NVPWR_TAG);
        return status;
    }

    status = FindNvidiaModuleInList(modules, bytes / sizeof(*modules), ImageBase, ImageSize);
    ExFreePoolWithTag(modules, NVPWR_TAG);
    if (!NT_SUCCESS(status)) {
        NVPWR_LOG_ERROR("FindNvlddmkm: nvlddmkm.sys not found in loaded module list\n");
    }
    return status;
}

static NTSTATUS ReadPeIdentity(PUCHAR ImageBase, PULONG TimeDateStamp, PULONG SizeOfImage)
{
    PIMAGE_DOS_HEADER dos;
    PIMAGE_NT_HEADERS64 nt;

    if (!ImageBase || !TimeDateStamp || !SizeOfImage) return STATUS_INVALID_PARAMETER;

    g_Stage = NvpwrStagePE;
    dos = (PIMAGE_DOS_HEADER)ImageBase;
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return STATUS_INVALID_IMAGE_FORMAT;
    nt = (PIMAGE_NT_HEADERS64)(ImageBase + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE || nt->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC)
        return STATUS_INVALID_IMAGE_FORMAT;
    *TimeDateStamp = nt->FileHeader.TimeDateStamp;
    *SizeOfImage = nt->OptionalHeader.SizeOfImage;

    return STATUS_SUCCESS;
}

static NTSTATUS ValidateBuild(NVPWR_CONTEXT* Ctx, PULONG Detail)
{
    NTSTATUS status;
    ULONG i;

    NVPWR_LOG_INFO("ValidateBuild: begin build-agnostic resolution\n");
    status = FindNvlddmkm(&Ctx->Base, &Ctx->ModuleSize);
    if (!NT_SUCCESS(status)) {
        NVPWR_LOG_ERROR("ValidateBuild: FindNvlddmkm failed NTSTATUS=0x%08X\n", status);
        return status;
    }

    status = ReadPeIdentity(Ctx->Base, &Ctx->TimeDateStamp, &Ctx->SizeOfImage);
    if (!NT_SUCCESS(status)) {
        if (Detail) *Detail = NvpwrDetailPeIdentity;
        return status;
    }

    NVPWR_LOG_INFO("ValidateBuild: timestamp=0x%08lX image=0x%08lX module=0x%08lX\n",
        Ctx->TimeDateStamp, Ctx->SizeOfImage, Ctx->ModuleSize);

    if (Ctx->ModuleSize < Ctx->SizeOfImage) {
        if (Detail) *Detail = NvpwrDetailPeIdentity;
        return STATUS_REVISION_MISMATCH;
    }

    /* Layer 1: the PE identity must match one audited build row. */
    Ctx->BuildIndex = NVPWR_BUILD_INDEX_NONE;
    Ctx->BuildTag = NULL;
    for (i = 0; i < NVPWR_KNOWN_BUILD_COUNT; ++i) {
        if (Ctx->TimeDateStamp == g_KnownBuilds[i].TimeDateStamp &&
            Ctx->SizeOfImage == g_KnownBuilds[i].SizeOfImage) {
            Ctx->BuildIndex = i;
            Ctx->BuildTag = g_KnownBuilds[i].Tag;
            break;
        }
    }
    if (Ctx->BuildIndex == NVPWR_BUILD_INDEX_NONE) {
        NVPWR_LOG_ERROR(
            "ValidateBuild: PE 0x%08lX/0x%08lX is not an audited build\n",
            Ctx->TimeDateStamp, Ctx->SizeOfImage);
        if (Detail) *Detail = NvpwrDetailUnsupportedBuild;
        return STATUS_REVISION_MISMATCH;
    }

    Ctx->Layout621 = Ctx->TimeDateStamp == KMD621_TIMESTAMP && Ctx->SizeOfImage == KMD621_SIZE;

    /* Layer 2: every anchor must resolve to exactly one signature match. */
    RtlZeroMemory(&Ctx->Anchors, sizeof(Ctx->Anchors));
    if (!ResolveGpuRegistry(Ctx, &Ctx->Anchors.GpuRegistryFnRva, &Ctx->Anchors.GpuGlobalRva) ||
        !ScanImageForPattern(Ctx, Ctx->Layout621 ? g_621UpperLoad : g_SigUpperLoad, sizeof(g_SigUpperLoad), &Ctx->Anchors.F7UpperLoadRva) ||
        !ScanImageForPattern(Ctx, g_SigF7Record, sizeof(g_SigF7Record), &Ctx->Anchors.F7RecordRva) ||
        !ScanImageForPattern(Ctx, Ctx->Layout621 ? g_621SetAmount : g_SigSetAmount, sizeof(g_SigSetAmount), &Ctx->Anchors.SetAmountRva) ||
        !ScanImageForPattern(Ctx, Ctx->Layout621 ? g_621SetEligibility : g_SigSetElig, sizeof(g_SigSetElig), &Ctx->Anchors.SetEligRva)) {
        NVPWR_LOG_ERROR("ValidateBuild: anchor resolution failed for build index %lu\n",
            Ctx->BuildIndex);
        if (Detail) *Detail = NvpwrDetailCodeSignature;
        return STATUS_REVISION_MISMATCH;
    }

    if (Ctx->Layout621) {
        ULONG tableRva, lookupRva;
        if (!ScanImageForPattern(Ctx, g_621TableAccess, sizeof(g_621TableAccess), &tableRva) ||
            !ScanImageForPattern(Ctx, g_621PolicyLookup, sizeof(g_621PolicyLookup), &lookupRva) ||
            tableRva != Ctx->Anchors.GpuRegistryFnRva + 17 ||
            lookupRva + 0x17A != Ctx->Anchors.F7RecordRva) {
            if (Detail) *Detail = NvpwrDetailCodeSignature;
            return STATUS_REVISION_MISMATCH;
        }
    }

    /* Layer 3: compiled-in offsets must match the live instruction immediates. */
    if (!ValidateLayoutImmediates(Ctx)) {
        if (Detail) *Detail = NvpwrDetailLayoutImmediate;
        return STATUS_REVISION_MISMATCH;
    }

    NVPWR_LOG_INFO(
        "ValidateBuild: PASSED buildIndex=%lu global=0x%lX setAmount=0x%lX setElig=0x%lX upper=0x%lX f7=0x%lX\n",
        Ctx->BuildIndex, Ctx->Anchors.GpuGlobalRva, Ctx->Anchors.SetAmountRva,
        Ctx->Anchors.SetEligRva, Ctx->Anchors.F7UpperLoadRva, Ctx->Anchors.F7RecordRva);
    return STATUS_SUCCESS;
}

static BOOLEAN FindSource(PUCHAR Slot, UCHAR Source, PULONG Value, PUCHAR Index)
{
    UCHAR count, i;
    if (!Slot || !Value) return FALSE;

    g_Stage = NvpwrStageSource;
    count = Slot[SLOT_COUNT];
    if (count > SLOT_SOURCE_MAX) return FALSE;
    for (i = 0; i < count; ++i) {
        PUCHAR e = Slot + SLOT_SOURCE_ID0 + ((ULONG)i * SLOT_SOURCE_STRIDE);
        if (e[0] == Source) {
            *Value = *(UNALIGNED ULONG*)(e + 4);
            if (Index) *Index = i;
            return TRUE;
        }
    }
    return FALSE;
}

static ULONG ComputeStrictActiveF7(const NVPWR_CONTEXT* Ctx)
{
    ULONG c, a, b, u, pre;
    UCHAR amountActive, eligible;

    g_Stage = NvpwrStagePrediction;
    amountActive = *(volatile UCHAR*)((PUCHAR)Ctx->Root + POLICY_OFFSET(Ctx, OFF_ROOT_AMOUNT_ACTIVE));
    eligible = *(volatile UCHAR*)((PUCHAR)Ctx->Root + POLICY_OFFSET(Ctx, OFF_ROOT_ELIG));
    c = *(volatile ULONG*)((PUCHAR)Ctx->Root + POLICY_OFFSET(Ctx, OFF_ROOT_CTGP));
    a = *(volatile ULONG*)((PUCHAR)Ctx->Root + POLICY_OFFSET(Ctx, OFF_ROOT_AMOUNT));
    b = *(volatile ULONG*)((PUCHAR)Ctx->Root + POLICY_OFFSET(Ctx, OFF_ROOT_LOWER));
    u = *(volatile ULONG*)((PUCHAR)Ctx->Root + POLICY_OFFSET(Ctx, OFF_ROOT_UPPER));

    /* This is the exact 4E3EF0 finite-cTGP branch used by the planned proof:
       amountActive=1, eligibility=1, U>B, A<=U-B.
       It reduces to min(C, U-A) + A == min(C+A, U). */
    if (!amountActive || !eligible || c == INVALID_POWER || u <= b || a > (u - b))
        return INVALID_POWER;

    pre = u - a;
    if (c < pre) pre = c;
    if (pre > (0xFFFFFFFFu - a)) return INVALID_POWER;
    return pre + a;
}

static NTSTATUS ResolveContext(NVPWR_CONTEXT* Ctx, PULONG Detail)
{
    NTSTATUS status;
    ULONG i, count;
    PVOID globalState, table;

    if (!Ctx) return STATUS_INVALID_PARAMETER;
    RtlZeroMemory(Ctx, sizeof(*Ctx));
    if (Detail) *Detail = NvpwrDetailOk;

    NVPWR_LOG_INFO("ResolveContext: begin\n");
    status = ValidateBuild(Ctx, Detail);
    if (!NT_SUCCESS(status)) {
        NVPWR_LOG_ERROR("ResolveContext: build validation failed NTSTATUS=0x%08X detail=%lu\n",
            status, Detail ? *Detail : 0u);
        return status;
    }

    g_Stage = NvpwrStageGlobal;
    globalState = *(PVOID*)(Ctx->Base + Ctx->Anchors.GpuGlobalRva);
    if (!IsKernelPointer(globalState)) {
        if (Detail) *Detail = NvpwrDetailGlobalPointer;
        return STATUS_DEVICE_NOT_READY;
    }
    g_Stage = NvpwrStageTable;
    table = *(PVOID*)((PUCHAR)globalState + OFF_GLOBAL_GPU_TABLE);
    if (!IsKernelPointer(table)) {
        if (Detail) *Detail = NvpwrDetailGpuTable;
        return STATUS_DEVICE_NOT_READY;
    }

    g_Stage = NvpwrStageCount;
    count = *(volatile ULONG*)((PUCHAR)table + (Ctx->Layout621 ? KMD621_COUNT : OFF_TABLE_COUNT));
    Ctx->RegistryCount = count;
    NVPWR_LOG_INFO("ResolveContext: NVIDIA GPU registry count=%lu\n", count);
    if (count == 0 || count > GPU_COUNT_MAX) {
        if (Detail) *Detail = NvpwrDetailGpuTable;
        return STATUS_DEVICE_NOT_READY;
    }

    for (i = 0; i < count; ++i) {
        PVOID major = NULL, root = NULL, board = NULL, lookupRaw = NULL, boardSetRaw = NULL;
        ULONG gpuId = 0;
        UCHAR init = 0, key = 0;
        PFN_POLICY_LOOKUP lookup;

        g_Stage = NvpwrStageEntry;
        major = *(PVOID*)((PUCHAR)table + (Ctx->Layout621 ? KMD621_ENTRIES : OFF_TABLE_ENTRY_PTR) + ((SIZE_T)i * GPU_ENTRY_STRIDE));
        gpuId = *(volatile ULONG*)((PUCHAR)table + (Ctx->Layout621 ? (KMD621_ENTRIES + 8u) : OFF_TABLE_ENTRY_GPUID) + ((SIZE_T)i * GPU_ENTRY_STRIDE));
        if (!IsKernelPointer(major)) continue;

        g_Stage = NvpwrStageRoot;
        root = *(PVOID*)((PUCHAR)major + (Ctx->Layout621 ? KMD621_MAJOR : OFF_MAJOR_POWER_ROOT));
        if (!IsKernelPointer(root)) continue;

        g_Stage = NvpwrStagePolicy;
        init = *(volatile UCHAR*)((PUCHAR)root + POLICY_OFFSET(Ctx, OFF_ROOT_INIT));
        key = *(volatile UCHAR*)((PUCHAR)root + POLICY_OFFSET(Ctx, OFF_ROOT_POLICY_KEY));
        lookupRaw = *(PVOID*)((PUCHAR)root + (Ctx->Layout621 ? KMD621_LOOKUP : OFF_ROOT_LOOKUP_FN));
        if (init != 1 || key >= 0x40 || !IsInsideImage(Ctx, lookupRaw)) continue;
        if (!IsRvaInExecutableSection(Ctx, (ULONG)((ULONG_PTR)lookupRaw - (ULONG_PTR)Ctx->Base))) continue;

        lookup = (PFN_POLICY_LOOKUP)lookupRaw;
        g_Stage = NvpwrStageLookup;
        board = lookup((PUCHAR)root + (Ctx->Layout621 ? KMD621_REGISTRY : OFF_ROOT_REGISTRY), (ULONG)key);
        if (!IsKernelPointer(board)) continue;

        g_Stage = NvpwrStageBoard;
        boardSetRaw = *(PVOID*)((PUCHAR)board + OFF_BOARD_SET_FN);
        /*
            The board setter is taken from the live board object rather than from
            a baked-in RVA, so it keeps working when NVIDIA only shifts code. It
            is still validated: kernel pointer, inside the loaded image, in an
            executable section, and carrying the audited prologue.
        */
        if (!IsInsideImage(Ctx, boardSetRaw)) continue;
        if (!IsRvaInExecutableSection(Ctx,
                (ULONG)((ULONG_PTR)boardSetRaw - (ULONG_PTR)Ctx->Base))) continue;
        g_Stage = NvpwrStageHandler;
        if (!BytesEqual((PUCHAR)boardSetRaw, g_SigBoardSetPrologue,
                sizeof(g_SigBoardSetPrologue))) continue;

        Ctx->SelectedIndex = i;
        Ctx->GpuId = gpuId;
        Ctx->Major = major;
        Ctx->Root = root;
        Ctx->Board = board;
        Ctx->BoardSet = (PFN_BOARD_SET)boardSetRaw;
        Ctx->BoardSetRva = (ULONG)((ULONG_PTR)boardSetRaw - (ULONG_PTR)Ctx->Base);
        Ctx->SetAmount = (PFN_SET_AMOUNT)(Ctx->Base + Ctx->Anchors.SetAmountRva);
        Ctx->SetEligibility = (PFN_SET_ELIG)(Ctx->Base + Ctx->Anchors.SetEligRva);
        NVPWR_LOG_INFO(
            "ResolveContext: selected index=%lu gpuId=0x%08lX build=%lu boardSetRva=0x%lX\n",
            Ctx->SelectedIndex, Ctx->GpuId, Ctx->BuildIndex, Ctx->BoardSetRva);
        return STATUS_SUCCESS;
    }

    NVPWR_LOG_ERROR("ResolveContext: no compatible NVIDIA power-policy object found\n");
    if (Detail) *Detail = NvpwrDetailGpuTable;
    return STATUS_NOT_FOUND;
}

/*
    WHERE: both the success path and the diagnostic-failure path report which
           audited build was matched.
    WHAT:  bounded copy of the driver's build tag into the IOCTL structure.
    WHY:   the same loop was duplicated verbatim in FillStatusFromContext and
           QueryStatus; one copy keeps the bound identical on both paths.
*/
static VOID CopyBuildTag(WCHAR* Dst, const wchar_t* Src)
{
    SIZE_T n = 0;

    if (!Src) return;
    while (n < NVPWR_BUILD_TAG_MAX - 1 && Src[n] != 0) {
        Dst[n] = Src[n];
        ++n;
    }
    Dst[n] = 0;
}

static VOID FillStatusFromContext(const NVPWR_CONTEXT* Ctx, NVPWR_STATUS* Out)
{
    PUCHAR maxSlot, currentSlot;
    ULONG f7 = INVALID_POWER;

    Out->TimeDateStamp = Ctx->TimeDateStamp;
    Out->SizeOfImage = Ctx->SizeOfImage;
    Out->BuildIndex = Ctx->BuildIndex;
    Out->GpuGlobalRva = Ctx->Anchors.GpuGlobalRva;
    Out->BoardSetFuncRva = Ctx->BoardSetRva;
    Out->LayoutProbeMajorPowerRoot = Ctx->LayoutProbe[0];
    Out->LayoutProbeRootInit = Ctx->LayoutProbe[1];
    Out->LayoutProbeRootUpper = Ctx->LayoutProbe[2];
    Out->LayoutProbeGlobalGpuTable = Ctx->LayoutProbe[3];
    CopyBuildTag(Out->BuildTag, Ctx->BuildTag);
    Out->RegistryCount = Ctx->RegistryCount;
    Out->SelectedIndex = Ctx->SelectedIndex;
    Out->GpuId = Ctx->GpuId;

    maxSlot = (PUCHAR)Ctx->Board + OFF_SELECTOR2;
    currentSlot = (PUCHAR)Ctx->Board + OFF_SELECTOR3;

    g_Stage = NvpwrStageSnapshot;
    {
        Out->RootInitialized = *(volatile UCHAR*)((PUCHAR)Ctx->Root + POLICY_OFFSET(Ctx, OFF_ROOT_INIT));
        Out->Eligibility = *(volatile UCHAR*)((PUCHAR)Ctx->Root + POLICY_OFFSET(Ctx, OFF_ROOT_ELIG));
        Out->AmountActive = *(volatile UCHAR*)((PUCHAR)Ctx->Root + POLICY_OFFSET(Ctx, OFF_ROOT_AMOUNT_ACTIVE));
        Out->PolicyKey = *(volatile UCHAR*)((PUCHAR)Ctx->Root + POLICY_OFFSET(Ctx, OFF_ROOT_POLICY_KEY));
        Out->CtgpTarget = *(volatile ULONG*)((PUCHAR)Ctx->Root + POLICY_OFFSET(Ctx, OFF_ROOT_CTGP));
        Out->PpabAmount = *(volatile ULONG*)((PUCHAR)Ctx->Root + POLICY_OFFSET(Ctx, OFF_ROOT_AMOUNT));
        Out->LowerBoundary = *(volatile ULONG*)((PUCHAR)Ctx->Root + POLICY_OFFSET(Ctx, OFF_ROOT_LOWER));
        Out->UpperBoundary = *(volatile ULONG*)((PUCHAR)Ctx->Root + POLICY_OFFSET(Ctx, OFF_ROOT_UPPER));
        Out->Aux28 = *(volatile ULONG*)((PUCHAR)Ctx->Root + POLICY_OFFSET(Ctx, OFF_ROOT_AUX28));
        Out->Aux2C = *(volatile ULONG*)((PUCHAR)Ctx->Root + POLICY_OFFSET(Ctx, OFF_ROOT_AUX2C));

        Out->MaxMode = maxSlot[SLOT_MODE];
        Out->MaxCount = maxSlot[SLOT_COUNT];
        Out->MaxSource0 = maxSlot[SLOT_SOURCE_ID0];
        Out->MaxEffective = *(volatile ULONG*)(maxSlot + SLOT_EFFECTIVE);
        Out->MaxSecondary = *(volatile ULONG*)(maxSlot + SLOT_SECONDARY);
        Out->MaxSource0Value = *(volatile ULONG*)(maxSlot + SLOT_SOURCE_VALUE0);

        Out->CurrentMode = currentSlot[SLOT_MODE];
        Out->CurrentCount = currentSlot[SLOT_COUNT];
        Out->CurrentEffective = *(volatile ULONG*)(currentSlot + SLOT_EFFECTIVE);
    }

    if (FindSource(currentSlot, SOURCE_F7, &f7, NULL))
        Out->CurrentF7Value = f7;
    else
        Out->CurrentF7Value = INVALID_POWER;

    Out->PredictedF7 = ComputeStrictActiveF7(Ctx);
    Out->LastNvStatus = g_LastNvStatus;
    Out->ActiveProfile = g_ActiveProfile;
    if (g_SavedValid && Ctx->Root == g_MutatedRoot && Ctx->Board == g_MutatedBoard)
        Out->OemBaseline = g_SavedUpper24;
    if (g_ActiveProfile == NvpwrProfileRtx5050Laptop ||
        g_ActiveProfile == NvpwrProfileRtx5060Laptop || g_ActiveProfile == NvpwrProfileRtx5070Laptop) {
        Out->SupportedMin = POWER_LOW_MIN;
        Out->SupportedMax = POWER_LOW_MAX;
    } else if (g_ActiveProfile == NvpwrProfileRtx5070TiLaptop) {
        Out->SupportedMin = POWER_5070_MIN;
        Out->SupportedMax = POWER_5070_MAX;
    } else if (g_ActiveProfile == NvpwrProfileRtx5080Laptop || g_ActiveProfile == NvpwrProfileRtx5090Laptop) {
        Out->SupportedMin = POWER_HIGH_MIN;
        Out->SupportedMax = POWER_HIGH_MAX;
    } else if (g_ActiveProfile == NvpwrProfileRtx4090Laptop) {
        Out->SupportedMin = POWER_4090_MIN;
        Out->SupportedMax = POWER_4090_MAX;
    } else if (g_ActiveProfile == NvpwrProfileRtx4080Laptop) {
        Out->SupportedMin = POWER_4080_MIN;
        Out->SupportedMax = POWER_4080_MAX;
    } else if (g_ActiveProfile == NvpwrProfileRtx4070Laptop || g_ActiveProfile == NvpwrProfileRtx4060Laptop) {
        Out->SupportedMin = POWER_4060_MIN;
        Out->SupportedMax = POWER_4060_MAX;
    } else if (g_ActiveProfile == NvpwrProfileRtx4050Laptop) {
        Out->SupportedMin = POWER_4050_MIN;
        Out->SupportedMax = POWER_4050_MAX;
    }

    if (Out->MaxMode != 0 || Out->MaxCount != 1 || Out->MaxSource0 != SOURCE_FE) {
        Out->State = NvpwrStateContextInvalid;
        Out->Detail = NvpwrDetailSelector2Layout;
        Out->LastNtStatus = STATUS_DATA_ERROR;
        return;
    }
    if (Out->CurrentF7Value == INVALID_POWER) {
        Out->State = NvpwrStateContextInvalid;
        Out->Detail = NvpwrDetailSelector3F7;
        Out->LastNtStatus = STATUS_NOT_FOUND;
        return;
    }

    /* General applied state: base=(target-25 W), amount=25 W, and the
       generator/board/current paths all agree on the same target. */
    if (Out->UpperBoundary >= POWER_ABSOLUTE_MIN && Out->UpperBoundary <= POWER_ABSOLUTE_MAX &&
        (Out->UpperBoundary % POWER_STEP) == 0 &&
        Out->MaxEffective == Out->UpperBoundary &&
        Out->MaxSource0Value == Out->UpperBoundary &&
        Out->RootInitialized == 1 &&
        Out->Eligibility == 1 &&
        Out->AmountActive == 1 &&
        Out->PpabAmount == PPAB_FIXED &&
        Out->CtgpTarget == (Out->UpperBoundary - PPAB_FIXED) &&
        Out->CurrentF7Value == Out->UpperBoundary &&
        Out->CurrentEffective == Out->UpperBoundary &&
        Out->PredictedF7 == Out->UpperBoundary) {
        Out->State = NvpwrStateApplied;
        Out->AppliedTarget = Out->UpperBoundary;
        Out->OemBaseline = g_SavedValid ? g_SavedUpper24 : 0;
        Out->ActiveProfile = g_ActiveProfile;
        Out->LastNtStatus = STATUS_SUCCESS;
        return;
    }

    /* Internal staging state: keep the saved OEM ceiling while changing
       generator inputs. This is dynamic so the same 616.92 code path can be
       evaluated on higher-power Blackwell Laptop GPUs without assuming 140 W. */
    if (g_SavedValid && Ctx->Root == g_MutatedRoot && Ctx->Board == g_MutatedBoard &&
        Out->UpperBoundary == g_SavedUpper24 &&
        Out->MaxEffective == g_SavedUpper24 &&
        Out->MaxSource0Value == g_SavedUpper24 &&
        Out->RootInitialized == 1 &&
        Out->Eligibility == 1 &&
        Out->AmountActive == 1 &&
        Out->PpabAmount == PPAB_FIXED &&
        Out->CtgpTarget >= (POWER_ABSOLUTE_MIN - PPAB_FIXED) &&
        Out->CtgpTarget <= (POWER_ABSOLUTE_MAX - PPAB_FIXED) &&
        Out->CurrentF7Value == g_SavedUpper24 &&
        Out->CurrentEffective == g_SavedUpper24 &&
        Out->PredictedF7 == g_SavedUpper24) {
        Out->State = NvpwrStateArmed;
        Out->AppliedTarget = Out->CtgpTarget + PPAB_FIXED;
        Out->OemBaseline = g_SavedUpper24;
        Out->ActiveProfile = g_ActiveProfile;
        Out->LastNtStatus = STATUS_SUCCESS;
        return;
    }

    /* Generic coherent OEM baseline for this exact 616.92 KMD layout.
       No hard-coded 140 W assumption: all Board/F7 paths must agree and the
       generator's dynamic amount must be inactive. */
    if (Out->UpperBoundary >= 100000u && Out->UpperBoundary <= 200000u &&
        Out->MaxEffective == Out->UpperBoundary &&
        Out->MaxSource0Value == Out->UpperBoundary &&
        Out->RootInitialized == 1 &&
        Out->Eligibility == 0 &&
        Out->AmountActive == 0 &&
        Out->CtgpTarget == Out->UpperBoundary &&
        Out->PpabAmount == 0 &&
        Out->LowerBoundary < Out->UpperBoundary &&
        Out->CurrentF7Value == Out->UpperBoundary &&
        Out->CurrentEffective == Out->UpperBoundary) {
        Out->State = NvpwrStateStockBaseline;
        Out->AppliedTarget = Out->UpperBoundary;
        Out->OemBaseline = Out->UpperBoundary;
        Out->ActiveProfile = g_ActiveProfile;
        Out->LastNtStatus = STATUS_SUCCESS;
        return;
    }

    if (g_SavedValid &&
        Out->UpperBoundary == g_SavedUpper24 &&
        Out->MaxEffective == g_SavedUpper24 &&
        Out->MaxSource0Value == g_SavedUpper24) {
        Out->State = NvpwrStatePreconditionNotReady;
        Out->Detail = NvpwrDetailTestState;
        Out->LastNtStatus = STATUS_SUCCESS;
        return;
    }

    Out->State = NvpwrStateMixed;
    Out->LastNtStatus = STATUS_SUCCESS;
}

static NTSTATUS QueryStatus(NVPWR_STATUS* Out)
{
    NVPWR_CONTEXT ctx;
    NTSTATUS status;
    ULONG detail = NvpwrDetailOk;

    if (!Out) return STATUS_INVALID_PARAMETER;
    RtlZeroMemory(Out, sizeof(*Out));
    Out->Version = NVPWR_STATUS_VERSION;
    Out->CurrentF7Value = INVALID_POWER;
    Out->PredictedF7 = INVALID_POWER;

    status = ResolveContext(&ctx, &detail);
    if (!NT_SUCCESS(status)) {
        Out->Detail = detail;
        Out->LastNtStatus = status;
        if (status == STATUS_NOT_FOUND && ctx.Base == NULL)
            Out->State = NvpwrStateModuleNotFound;
        else if (status == STATUS_REVISION_MISMATCH)
            Out->State = NvpwrStateWrongBuild;
        else if (status == STATUS_NOT_FOUND)
            Out->State = NvpwrStateGpuNotFound;
        else
            Out->State = NvpwrStateContextInvalid;
        Out->TimeDateStamp = ctx.TimeDateStamp;
        Out->SizeOfImage = ctx.SizeOfImage;
        Out->BuildIndex = ctx.BuildIndex;
        Out->RegistryCount = ctx.RegistryCount;
        /*
            Report whatever resolved before the failure. Without a kernel
            debugger this is the only channel that shows which build matched and
            which anchor stopped resolving, so a failure is diagnosable from
            user mode.
        */
        Out->GpuGlobalRva = ctx.Anchors.GpuGlobalRva;
        Out->BoardSetFuncRva = ctx.BoardSetRva;
        Out->LayoutProbeMajorPowerRoot = ctx.LayoutProbe[0];
        Out->LayoutProbeRootInit = ctx.LayoutProbe[1];
        Out->LayoutProbeRootUpper = ctx.LayoutProbe[2];
        Out->LayoutProbeGlobalGpuTable = ctx.LayoutProbe[3];
        CopyBuildTag(Out->BuildTag, ctx.BuildTag);
        return STATUS_SUCCESS; /* return diagnostics to user mode */
    }

    FillStatusFromContext(&ctx, Out);
    return STATUS_SUCCESS;
}

/*
    All Board writes go through NVIDIA's own type-0 Board setter.
    Logging both the request and NVIDIA's return code lets reviewers distinguish
    "we attempted a write" from "the vendor path accepted the write".
*/
static ULONG CallBoardSet(NVPWR_CONTEXT* Ctx, ULONG Selector, ULONG Source, ULONG Value)
{
    ULONG nv = 0xFFFFFFFFu;
    if (!Ctx || !Ctx->BoardSet) {
        NVPWR_LOG_ERROR("BoardSet: missing context/handler selector=%lu source=0x%02lX value=%lu\n",
            Selector, Source, Value);
        return nv;
    }
    NVPWR_LOG_INFO("BoardSet: selector=%lu source=0x%02lX value=%lu mW\n",
        Selector, Source, Value);
    g_Stage = NvpwrStageBoardSet;
    g_Writing = TRUE;
    nv = Ctx->BoardSet(Ctx->Major, Ctx->Root, Ctx->Board, Selector, Source, Value);
    InterlockedExchange((volatile LONG*)&g_LastNvStatus, (LONG)nv);
    if (nv == 0)
        NVPWR_LOG_INFO("BoardSet: accepted nvStatus=0x%08lX\n", nv);
    else
        NVPWR_LOG_ERROR("BoardSet: rejected/failed nvStatus=0x%08lX\n", nv);
    return nv;
}

static ULONG CallSetAmount(NVPWR_CONTEXT* Ctx, ULONG Amount)
{
    ULONG nv = 0xFFFFFFFFu;
    if (!Ctx || !Ctx->SetAmount) {
        NVPWR_LOG_ERROR("SetAmount: missing context/handler amount=%lu\n", Amount);
        return nv;
    }
    NVPWR_LOG_INFO("SetAmount: request amount=%lu mW\n", Amount);
    g_Stage = NvpwrStageAmount;
    g_Writing = TRUE;
    nv = Ctx->SetAmount(Ctx->Major, Amount);
    InterlockedExchange((volatile LONG*)&g_LastNvStatus, (LONG)nv);
    if (nv != 0) NVPWR_LOG_ERROR("SetAmount: nvStatus=0x%08lX\n", nv);
    else NVPWR_LOG_INFO("SetAmount: accepted\n");
    return nv;
}

static ULONG CallSetEligibility(NVPWR_CONTEXT* Ctx, ULONG Eligible)
{
    ULONG nv = 0xFFFFFFFFu;
    if (!Ctx || !Ctx->SetEligibility) {
        NVPWR_LOG_ERROR("SetEligibility: missing context/handler eligible=%lu\n", Eligible);
        return nv;
    }
    NVPWR_LOG_INFO("SetEligibility: request eligible=%lu (also re-runs NVIDIA F7 generator)\n", Eligible);
    g_Stage = NvpwrStageEligibility;
    g_Writing = TRUE;
    nv = Ctx->SetEligibility(Ctx->Major, Eligible);
    InterlockedExchange((volatile LONG*)&g_LastNvStatus, (LONG)nv);
    if (nv != 0) NVPWR_LOG_ERROR("SetEligibility: nvStatus=0x%08lX\n", nv);
    else NVPWR_LOG_INFO("SetEligibility: accepted\n");
    return nv;
}

/*
    Capture the exact live OEM state before the first mutation.
    WHY: rollback must restore what this machine actually had, not a guessed
    universal wattage. Root/Board identity is remembered too, so we refuse to
    restore into a different NVIDIA object after an unexpected rebuild.
*/
/* ---- Persisted baseline (survives a driver reload) --------------------- */

/*
    WHERE: written when a baseline is first captured, read at DriverEntry,
           deleted when the live policy returns to OEM.
    WHAT:  the captured OEM values plus a non-pointer identity of the resolved
           NVIDIA objects.
    WHY:   the baseline used to exist only in RAM. A raised policy lives in
           nvlddmkm and therefore survives unloading Nvpwr.sys, so a driver
           reload left the raised state with no way back except a reboot. Kernel
           addresses are deliberately NOT persisted: storing them in a registry
           value would be a KASLR leak, and they are meaningless after a reload,
           so identity is proven with values that user mode already receives.

    The key is created REG_OPTION_VOLATILE: it survives a driver reload within
    one boot - exactly the window this fix exists for - and disappears at reboot
    together with the live policy it describes.
*/
#define NVPWR_BASELINE_MAGIC     0x4E505742u /* 'NVPWB' */
#define NVPWR_BASELINE_KEY       L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\Nvpwr\\Parameters"
#define NVPWR_BASELINE_VALUE     L"SavedBaseline"

typedef struct _NVPWR_SAVED_BASELINE {
    ULONG Magic;
    ULONG Size;
    ULONG TimeDateStamp;
    ULONG SizeOfImage;
    ULONG GpuId;
    ULONG SelectedIndex;
    ULONG SavedUpper24;
    ULONG SavedInput14;
    ULONG SavedAmount18;
    UCHAR SavedEligibility;
    UCHAR SavedAmountActive;
    UCHAR Reserved[2];
} NVPWR_SAVED_BASELINE;

static VOID DeletePersistedBaseline(VOID)
{
    UNICODE_STRING keyName, valueName;
    OBJECT_ATTRIBUTES attributes;
    HANDLE key = NULL;

    RtlInitUnicodeString(&keyName, NVPWR_BASELINE_KEY);
    RtlInitUnicodeString(&valueName, NVPWR_BASELINE_VALUE);
    InitializeObjectAttributes(&attributes, &keyName,
        OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    if (NT_SUCCESS(ZwOpenKey(&key, KEY_SET_VALUE, &attributes))) {
        ZwDeleteValueKey(key, &valueName);
        ZwClose(key);
    }
}

static VOID PersistBaseline(const NVPWR_CONTEXT* Ctx)
{
    NVPWR_SAVED_BASELINE blob;
    UNICODE_STRING keyName, valueName;
    OBJECT_ATTRIBUTES attributes;
    HANDLE key = NULL;
    ULONG disposition = 0;
    NTSTATUS status;

    RtlZeroMemory(&blob, sizeof(blob));
    blob.Magic = NVPWR_BASELINE_MAGIC;
    blob.Size = sizeof(blob);
    blob.TimeDateStamp = Ctx->TimeDateStamp;
    blob.SizeOfImage = Ctx->SizeOfImage;
    blob.GpuId = Ctx->GpuId;
    blob.SelectedIndex = Ctx->SelectedIndex;
    blob.SavedUpper24 = g_SavedUpper24;
    blob.SavedInput14 = g_SavedInput14;
    blob.SavedAmount18 = g_SavedAmount18;
    blob.SavedEligibility = g_SavedEligibility;
    blob.SavedAmountActive = g_SavedAmountActive;

    RtlInitUnicodeString(&keyName, NVPWR_BASELINE_KEY);
    RtlInitUnicodeString(&valueName, NVPWR_BASELINE_VALUE);
    InitializeObjectAttributes(&attributes, &keyName,
        OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);

    status = ZwCreateKey(&key, KEY_SET_VALUE, &attributes, 0, NULL,
        REG_OPTION_VOLATILE, &disposition);
    if (!NT_SUCCESS(status)) {
        NVPWR_LOG_WARN("PersistBaseline: cannot open Parameters key (0x%08X); baseline stays session-only\n", status);
        return;
    }
    status = ZwSetValueKey(key, &valueName, 0, REG_BINARY, &blob, sizeof(blob));
    ZwClose(key);
    if (!NT_SUCCESS(status))
        NVPWR_LOG_WARN("PersistBaseline: write failed (0x%08X); baseline stays session-only\n", status);
    else
        NVPWR_LOG_INFO("PersistBaseline: stored upper=%lu base=%lu amount=%lu\n",
            blob.SavedUpper24, blob.SavedInput14, blob.SavedAmount18);
}

static VOID LoadPersistedBaseline(VOID)
{
    UNICODE_STRING keyName, valueName;
    OBJECT_ATTRIBUTES attributes;
    HANDLE key = NULL;
    UCHAR buffer[sizeof(KEY_VALUE_PARTIAL_INFORMATION) + sizeof(NVPWR_SAVED_BASELINE)];
    PKEY_VALUE_PARTIAL_INFORMATION info = (PKEY_VALUE_PARTIAL_INFORMATION)buffer;
    NVPWR_SAVED_BASELINE blob;
    ULONG resultLength = 0;
    NTSTATUS status;

    RtlInitUnicodeString(&keyName, NVPWR_BASELINE_KEY);
    RtlInitUnicodeString(&valueName, NVPWR_BASELINE_VALUE);
    InitializeObjectAttributes(&attributes, &keyName,
        OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);

    status = ZwOpenKey(&key, KEY_READ, &attributes);
    if (!NT_SUCCESS(status)) return; /* nothing persisted in this boot */

    status = ZwQueryValueKey(key, &valueName, KeyValuePartialInformation,
        info, sizeof(buffer), &resultLength);
    ZwClose(key);
    if (!NT_SUCCESS(status) || info->Type != REG_BINARY ||
        info->DataLength != sizeof(NVPWR_SAVED_BASELINE)) {
        NVPWR_LOG_WARN("LoadPersistedBaseline: unusable entry status=0x%08X length=%lu; ignoring\n",
            status, resultLength);
        return;
    }

    RtlCopyMemory(&blob, info->Data, sizeof(blob));
    if (blob.Magic != NVPWR_BASELINE_MAGIC || blob.Size != sizeof(blob) ||
        blob.SavedUpper24 == 0 || (blob.SavedUpper24 % POWER_STEP) != 0) {
        NVPWR_LOG_WARN("LoadPersistedBaseline: rejected blob magic=0x%08X upper=%lu; ignoring\n",
            blob.Magic, blob.SavedUpper24);
        return;
    }

    g_SavedUpper24 = blob.SavedUpper24;
    g_SavedInput14 = blob.SavedInput14;
    g_SavedAmount18 = blob.SavedAmount18;
    g_SavedEligibility = blob.SavedEligibility;
    g_SavedAmountActive = blob.SavedAmountActive;
    g_SavedTimeDateStamp = blob.TimeDateStamp;
    g_SavedSizeOfImage = blob.SizeOfImage;
    g_MutatedGpuId = blob.GpuId;
    g_SavedSelectedIndex = blob.SelectedIndex;
    g_MutationAttempted = TRUE;
    g_SavedValid = TRUE;
    /* g_MutatedRoot / g_MutatedBoard intentionally stay NULL. */
    NVPWR_LOG_WARN("LoadPersistedBaseline: recovered upper=%lu base=%lu amount=%lu from an earlier session\n",
        g_SavedUpper24, g_SavedInput14, g_SavedAmount18);
}

/*
    WHERE: guards both restore paths against acting on a stale capture.
    WHAT:  same-session captures are protected by the live object pointers; a
           baseline recovered from an earlier session cannot use them, so it
           falls back to the NVIDIA build identity plus the registry entry that
           was resolved.
    WHY:   restoring into the wrong objects would write OEM values over a
           different policy owner, so anything that cannot be proven fails
           closed.
*/
static BOOLEAN SavedIdentityMatches(const NVPWR_CONTEXT* Ctx)
{
    if (!Ctx) return FALSE;

    if ((g_MutatedRoot || g_MutatedBoard) &&
        (Ctx->Root != g_MutatedRoot || Ctx->Board != g_MutatedBoard)) return FALSE;

    return (Ctx->TimeDateStamp == g_SavedTimeDateStamp) &&
           (Ctx->SizeOfImage == g_SavedSizeOfImage) &&
           (Ctx->GpuId == g_MutatedGpuId) &&
           (Ctx->SelectedIndex == g_SavedSelectedIndex);
}

static VOID SaveBaseline(const NVPWR_CONTEXT* Ctx, const NVPWR_STATUS* S)
{
    /* Kernel addresses are not logged: the same leak fix that removed them from
       the IOCTL also applies to the debug channel. */
    NVPWR_LOG_INFO(
        "SaveBaseline: build=%lu elig=%u amountActive=%u base=%lu amount=%lu upper=%lu\n",
        Ctx->BuildIndex, S->Eligibility, S->AmountActive,
        S->CtgpTarget, S->PpabAmount, S->UpperBoundary);
    g_MutationAttempted = TRUE;
    g_MutatedRoot = Ctx->Root;
    g_MutatedBoard = Ctx->Board;
    g_MutatedGpuId = Ctx->GpuId;
    g_SavedEligibility = S->Eligibility;
    g_SavedAmountActive = S->AmountActive;
    g_SavedInput14 = S->CtgpTarget;
    g_SavedAmount18 = S->PpabAmount;
    g_SavedUpper24 = S->UpperBoundary;
    g_SavedTimeDateStamp = Ctx->TimeDateStamp;
    g_SavedSizeOfImage = Ctx->SizeOfImage;
    g_SavedSelectedIndex = Ctx->SelectedIndex;
    g_SavedValid = TRUE;
    PersistBaseline(Ctx);
}

static NTSTATUS RestoreSavedRoot(NVPWR_CONTEXT* Ctx)
{
    ULONG nv;
    if (!g_SavedValid || !SavedIdentityMatches(Ctx)) {
        NVPWR_LOG_ERROR("RestoreSavedRoot: saved context invalid or NVIDIA object identity changed\n");
        return STATUS_INVALID_DEVICE_STATE;
    }

    NVPWR_LOG_WARN(
        "RestoreSavedRoot: restoring base=%lu amount=%lu upper=%lu elig=%u amountActive=%u\n",
        g_SavedInput14, g_SavedAmount18, g_SavedUpper24,
        g_SavedEligibility, g_SavedAmountActive);

    g_Stage = NvpwrStageRootWrite;
    g_Writing = TRUE;
    InterlockedExchange((volatile LONG*)((PUCHAR)Ctx->Root + POLICY_OFFSET(Ctx, OFF_ROOT_UPPER)), (LONG)g_SavedUpper24);
    InterlockedExchange((volatile LONG*)((PUCHAR)Ctx->Root + POLICY_OFFSET(Ctx, OFF_ROOT_CTGP)), (LONG)g_SavedInput14);
    InterlockedExchange((volatile LONG*)((PUCHAR)Ctx->Root + POLICY_OFFSET(Ctx, OFF_ROOT_AMOUNT)), (LONG)g_SavedAmount18);
    *(volatile UCHAR*)((PUCHAR)Ctx->Root + POLICY_OFFSET(Ctx, OFF_ROOT_AMOUNT_ACTIVE)) = g_SavedAmountActive;
    KeMemoryBarrier();

    /* Native eligibility setter also invokes the real 4E3EF0 generator. */
    nv = CallSetEligibility(Ctx, g_SavedEligibility);
    return (nv == 0) ? STATUS_SUCCESS : STATUS_UNSUCCESSFUL;
}

static NTSTATUS RestoreStock(VOID);

static BOOLEAN IsSupportedTarget(ULONG Profile, ULONG Target, ULONG OemBaseline)
{
    if ((Target % POWER_STEP) != 0) return FALSE;

    if (Profile == NvpwrProfileRtx5050Laptop ||
        Profile == NvpwrProfileRtx5060Laptop || Profile == NvpwrProfileRtx5070Laptop) {
        /*
            LOW-POWER PROFILE SAFETY GATE
            WHERE: 5050/5060/5070 Laptop requests.
            WHAT: authorize 120..140 W only when the live coherent OEM ceiling
                  is exactly 115 W on this audited NVIDIA runtime layout.
            WHY: model-name matching is not permission to raise power.  An OEM
                 configured for a lower ceiling may have a different VRM/EC/
                 thermal design, so it fails closed instead of being treated as
                 an equivalent 115 W platform.
        */
        if (OemBaseline != POWER_LOW_STOCK) return FALSE;
        return Target >= POWER_LOW_MIN && Target <= POWER_LOW_MAX;
    }

    if (Profile == NvpwrProfileRtx5070TiLaptop) {
        if (OemBaseline != POWER_5070_STOCK) return FALSE;
        return Target >= POWER_5070_MIN && Target <= POWER_5070_MAX;
    }

    if (Profile == NvpwrProfileRtx5080Laptop || Profile == NvpwrProfileRtx5090Laptop) {
        /* High-power profiles are intentionally accepted only when the live OEM
           baseline is already in the 150-175 W class. This prevents selecting a
           5080/5090 profile on the verified 140 W 5070 Ti machine. */
        if (OemBaseline < 150000u || OemBaseline > 175000u) return FALSE;
        return Target >= POWER_HIGH_MIN && Target <= POWER_HIGH_MAX;
    }

    if (Profile == NvpwrProfileRtx4090Laptop) {
        /* RTX 4090 Laptop GPU: OEM baseline typically 115..175 W depending on OEM mode (e.g. Balanced 130 W / Extreme 175 W).
           Unlock target: 150..250 W. */
        if (OemBaseline < 115000u || OemBaseline > 175000u) return FALSE;
        return Target >= POWER_4090_MIN && Target <= POWER_4090_MAX;
    }

    if (Profile == NvpwrProfileRtx4080Laptop) {
        /* RTX 4080 Laptop GPU: OEM baseline typically 115..175 W. Unlock target: 150..225 W. */
        if (OemBaseline < 115000u || OemBaseline > 175000u) return FALSE;
        return Target >= POWER_4080_MIN && Target <= POWER_4080_MAX;
    }

    if (Profile == NvpwrProfileRtx4070Laptop || Profile == NvpwrProfileRtx4060Laptop) {
        /* RTX 4060 / 4070 Laptop GPU: OEM baseline typically 95..140 W. Target: 120..150 W. */
        if (OemBaseline < 95000u || OemBaseline > 140000u) return FALSE;
        return Target >= POWER_4060_MIN && Target <= POWER_4060_MAX;
    }

    if (Profile == NvpwrProfileRtx4050Laptop) {
        /* RTX 4050 Laptop GPU: OEM baseline typically 75..140 W. Target: 115..140 W. */
        if (OemBaseline < 75000u || OemBaseline > 140000u) return FALSE;
        return Target >= POWER_4050_MIN && Target <= POWER_4050_MAX;
    }

    return FALSE;
}

static NTSTATUS RestoreContextToBaseline(NVPWR_CONTEXT* Ctx)
{
    NVPWR_STATUS s;
    NTSTATUS status;
    ULONG nv;

    if (!Ctx || !g_SavedValid) return STATUS_INVALID_DEVICE_STATE;
    NVPWR_LOG_WARN("Rollback: begin restore to captured OEM baseline=%lu mW\n", g_SavedUpper24);
    status = RestoreSavedRoot(Ctx);
    if (!NT_SUCCESS(status)) return status;

    nv = CallBoardSet(Ctx, SELECTOR_MAX, SOURCE_FE, g_SavedUpper24);
    if (nv != 0) return STATUS_UNSUCCESSFUL;

    RtlZeroMemory(&s, sizeof(s));
    s.Version = NVPWR_STATUS_VERSION;
    FillStatusFromContext(Ctx, &s);
    if (s.State == NvpwrStateStockBaseline && s.UpperBoundary == g_SavedUpper24) {
        NVPWR_LOG_INFO("Rollback: VERIFIED OEM baseline restored upper=%lu current=%lu\n",
            s.UpperBoundary, s.CurrentEffective);
        return STATUS_SUCCESS;
    }
    NVPWR_LOG_ERROR("Rollback: verification FAILED state=%lu upper=%lu max=%lu current=%lu f7=%lu\n",
        s.State, s.UpperBoundary, s.MaxEffective, s.CurrentEffective, s.CurrentF7Value);
    return STATUS_DATA_ERROR;
}

static NTSTATUS StageTargetAtStockCeiling(NVPWR_CONTEXT* Ctx, ULONG Target, ULONG Stock)
{
    NVPWR_STATUS s;
    ULONG nv;
    ULONG base;

    if (!Ctx || Target < POWER_ABSOLUTE_MIN || Target > POWER_ABSOLUTE_MAX || Stock == 0)
        return STATUS_INVALID_PARAMETER;

    base = Target - PPAB_FIXED;

    /*
        PHASE A — STAGE UNDER OEM CEILING
        WHAT: base=(target-25 W), amount=25 W, eligibility=1.
        WHY: MAX/UPPER stay at the saved OEM ceiling first so NVIDIA's own F7
             generator must prove the split is coherent before the ceiling moves.
    */
    NVPWR_LOG_INFO(
        "Phase A: target=%lu base=%lu amount=%lu savedOemCeiling=%lu\n",
        Target, base, PPAB_FIXED, Stock);

    /* Keep the saved OEM ceiling while changing generator inputs. */
    nv = CallBoardSet(Ctx, SELECTOR_MAX, SOURCE_FE, Stock);
    if (nv != 0) return STATUS_UNSUCCESSFUL;
    g_Stage = NvpwrStageRootWrite;
    g_Writing = TRUE;
    InterlockedExchange((volatile LONG*)((PUCHAR)Ctx->Root + POLICY_OFFSET(Ctx, OFF_ROOT_UPPER)), (LONG)Stock);
    KeMemoryBarrier();

    InterlockedExchange((volatile LONG*)((PUCHAR)Ctx->Root + POLICY_OFFSET(Ctx, OFF_ROOT_CTGP)), (LONG)base);
    KeMemoryBarrier();

    nv = CallSetAmount(Ctx, PPAB_FIXED);
    if (nv != 0) return STATUS_UNSUCCESSFUL;

    nv = CallSetEligibility(Ctx, 1);
    if (nv != 0) return STATUS_UNSUCCESSFUL;

    RtlZeroMemory(&s, sizeof(s));
    s.Version = NVPWR_STATUS_VERSION;
    FillStatusFromContext(Ctx, &s);
    NVPWR_LOG_INFO(
        "Phase A verify: state=%lu stagedTarget=%lu upper=%lu max=%lu current=%lu f7=%lu predicted=%lu\n",
        s.State, s.AppliedTarget, s.UpperBoundary, s.MaxEffective,
        s.CurrentEffective, s.CurrentF7Value, s.PredictedF7);
    if (s.State != NvpwrStateArmed || s.AppliedTarget != Target) {
        NVPWR_LOG_ERROR("Phase A: verification FAILED\n");
        return STATUS_DATA_ERROR;
    }

    NVPWR_LOG_INFO("Phase A: PASSED\n");
    return STATUS_SUCCESS;
}

/*
    WHERE: every failure point of the three-phase SetPowerTarget sequence.
    WHAT:  preserves the original failure and returns the rollback status.
    WHY:   the same four-line rollback block appeared at four failure points;
           one helper keeps the rollback and its log paired so a new failure
           point cannot silently skip the rollback.
*/
static NTSTATUS FailAndRollback(NVPWR_CONTEXT* Ctx, NTSTATUS Status)
{
    NVPWR_CONTEXT fresh;
    ULONG detail = NvpwrDetailOk;
    NTSTATUS rollback;
    g_Result.Status = Status;
    g_Result.Stage = g_Stage;
    g_Result.NvidiaStatus = g_LastNvStatus;
    g_LastNvStatus = 0;
    g_RollingBack = TRUE;
    rollback = ResolveContext(&fresh, &detail);
    if (NT_SUCCESS(rollback)) {
        if (fresh.Base != Ctx->Base || fresh.Major != Ctx->Major ||
            fresh.Root != Ctx->Root || fresh.Board != Ctx->Board ||
            !SavedIdentityMatches(&fresh)) rollback = STATUS_INVALID_DEVICE_STATE;
        else rollback = RestoreContextToBaseline(&fresh);
    }
    NVPWR_LOG_WARN("SetPowerTarget: original=0x%08X rollback=0x%08X\n", Status, rollback);
    /* RunPolicyRequest records this result and returns the original failure. */
    return rollback;
}

static NTSTATUS SetPowerTarget(ULONG Profile, ULONG Target)
{
    NVPWR_CONTEXT ctx;
    NVPWR_STATUS s;
    NTSTATUS status;
    ULONG detail = NvpwrDetailOk;
    ULONG nv;

    if (KeGetCurrentIrql() != PASSIVE_LEVEL) return STATUS_INVALID_DEVICE_STATE;

    NVPWR_LOG_INFO("SetPowerTarget: request profile=%lu target=%lu mW\n", Profile, Target);
    status = ResolveContext(&ctx, &detail);
    if (!NT_SUCCESS(status)) return status;

    RtlZeroMemory(&s, sizeof(s));
    s.Version = NVPWR_STATUS_VERSION;
    FillStatusFromContext(&ctx, &s);

    {
        ULONG baseline = g_SavedValid ? g_SavedUpper24 :
            ((s.State == NvpwrStateStockBaseline) ? s.UpperBoundary : 0);
        NVPWR_LOG_INFO("SetPowerTarget: liveState=%lu baseline=%lu mW activeProfile=%lu savedValid=%u\n",
            s.State, baseline, g_ActiveProfile, g_SavedValid);
        if (!IsSupportedTarget(Profile, Target, baseline)) {
            NVPWR_LOG_ERROR(
                "SetPowerTarget: target/profile rejected profile=%lu target=%lu baseline=%lu\n",
                Profile, Target, baseline);
            return STATUS_INVALID_PARAMETER;
        }
    }

    if (s.State == NvpwrStateApplied && s.AppliedTarget == Target)
        return STATUS_SUCCESS;

    if (!g_SavedValid) {
        if (s.State != NvpwrStateStockBaseline)
            return STATUS_INVALID_DEVICE_STATE;
        g_Stage = NvpwrStageBaseline;
        SaveBaseline(&ctx, &s);
        g_ActiveProfile = Profile;
    } else {
        if (g_ActiveProfile != Profile) return STATUS_INVALID_DEVICE_STATE;
        if (!SavedIdentityMatches(&ctx) || ctx.Root != g_MutatedRoot || ctx.Board != g_MutatedBoard)
            return STATUS_INVALID_DEVICE_STATE;
        if (s.State != NvpwrStateStockBaseline &&
            s.State != NvpwrStateArmed &&
            s.State != NvpwrStateApplied)
            return STATUS_INVALID_DEVICE_STATE;
    }

    /* Phase A: prove the requested split under the saved OEM ceiling. */
    NVPWR_LOG_INFO("SetPowerTarget: entering PHASE A (stage under OEM ceiling)\n");
    status = StageTargetAtStockCeiling(&ctx, Target, g_SavedUpper24);
    if (!NT_SUCCESS(status)) {
        NVPWR_LOG_ERROR("SetPowerTarget: PHASE A failed NTSTATUS=0x%08X; rolling back\n", status);
        return FailAndRollback(&ctx, status);
    }

    /*
        PHASE B — RAISE THE TWO CEILINGS
        selector2/source FE is Board MAX; root+3D24 is the saturation ceiling
        consumed by F7. Raising only one is not enough for the proven path.
    */
    NVPWR_LOG_INFO("SetPowerTarget: entering PHASE B target=%lu\n", Target);
    nv = CallBoardSet(&ctx, SELECTOR_MAX, SOURCE_FE, Target);
    if (nv != 0) {
        NVPWR_LOG_ERROR("SetPowerTarget: PHASE B Board MAX failed nvStatus=0x%08lX; rolling back\n", nv);
        return FailAndRollback(&ctx, STATUS_UNSUCCESSFUL);
    }

    NVPWR_LOG_INFO("Phase B: writing policy UPPER=%lu mW\n", Target);
    g_Stage = NvpwrStageRootWrite;
    g_Writing = TRUE;
    InterlockedExchange((volatile LONG*)((PUCHAR)ctx.Root + POLICY_OFFSET(&ctx, OFF_ROOT_UPPER)), (LONG)Target);
    KeMemoryBarrier();

    /*
        PHASE C — REGENERATE + VERIFY
        Calling the native eligibility setter with 1 re-enters NVIDIA's real
        generator. selector3/CURRENT is not fabricated by Nvpwr here.
    */
    NVPWR_LOG_INFO("SetPowerTarget: entering PHASE C (native generator + final readback)\n");
    nv = CallSetEligibility(&ctx, 1);
    if (nv != 0) {
        NVPWR_LOG_ERROR("SetPowerTarget: PHASE C generator failed nvStatus=0x%08lX; rolling back\n", nv);
        return FailAndRollback(&ctx, STATUS_UNSUCCESSFUL);
    }

    RtlZeroMemory(&s, sizeof(s));
    s.Version = NVPWR_STATUS_VERSION;
    FillStatusFromContext(&ctx, &s);
    NVPWR_LOG_INFO(
        "Final verify: state=%lu target=%lu base=%lu amount=%lu upper=%lu max=%lu current=%lu f7=%lu predicted=%lu\n",
        s.State, s.AppliedTarget, s.CtgpTarget, s.PpabAmount, s.UpperBoundary,
        s.MaxEffective, s.CurrentEffective, s.CurrentF7Value, s.PredictedF7);
    if (s.State != NvpwrStateApplied || s.AppliedTarget != Target) {
        NVPWR_LOG_ERROR("SetPowerTarget: FINAL verification FAILED; rolling back\n");
        return FailAndRollback(&ctx, STATUS_DATA_ERROR);
    }

    NVPWR_LOG_INFO("SetPowerTarget: SUCCESS target=%lu mW\n", Target);
    return STATUS_SUCCESS;
}

static BOOLEAN IsRecoverableExternalModifiedState(const NVPWR_STATUS* S)
{
    if (!S) return FALSE;

    /* Recognize only the exact family produced by our earlier 616.92 proofs:
       known 145..160 W ceiling, FE MAX agreeing with current/F7, initialized
       generator, eligibility+amount active, and the verified 25 W amount.
       CtgpTarget is intentionally not constrained to target-25 because an
       NVIDIA/Lenovo policy refresh can update the base while leaving the
       raised ceiling live; that is the MIXED state v1.2 exposed. */
    if (S->UpperBoundary < 145000u || S->UpperBoundary > 160000u)
        return FALSE;
    if ((S->UpperBoundary % POWER_STEP) != 0)
        return FALSE;
    if (S->MaxMode != 0 || S->MaxCount != 1 || S->MaxSource0 != SOURCE_FE)
        return FALSE;
    if (S->MaxEffective != S->UpperBoundary ||
        S->MaxSource0Value != S->UpperBoundary ||
        S->CurrentEffective != S->UpperBoundary ||
        S->CurrentF7Value != S->UpperBoundary ||
        S->PredictedF7 != S->UpperBoundary)
        return FALSE;
    if (S->RootInitialized != 1 || S->Eligibility != 1 || S->AmountActive != 1)
        return FALSE;
    /* Accept the current 25 W model and the two earlier proof splits that were
       actually verified on this machine: 150=120+30 and 160=120+40. */
    if (S->PpabAmount != PPAB_FIXED &&
        !(S->UpperBoundary == 150000u && S->PpabAmount == 30000u) &&
        !(S->UpperBoundary == 160000u && S->PpabAmount == 40000u))
        return FALSE;
    return TRUE;
}

/*
    WHERE: every path that returns the runtime policy to its captured OEM state.
    WHAT:  clears the same-session mutation record.
    WHY:   ForceKnownStockBaseline and RestoreStock carried these ten
           assignments duplicated verbatim; one copy prevents the two recovery
           paths from drifting apart.
*/
static VOID ResetSessionGlobals(VOID)
{
    g_MutationAttempted = FALSE;
    g_MutatedRoot = NULL;
    g_MutatedBoard = NULL;
    g_MutatedGpuId = 0;
    g_SavedValid = FALSE;
    g_SavedEligibility = 0;
    g_SavedAmountActive = 0;
    g_SavedInput14 = 0;
    g_SavedAmount18 = 0;
    g_SavedUpper24 = 0;
    g_SavedTimeDateStamp = 0;
    g_SavedSizeOfImage = 0;
    g_SavedSelectedIndex = 0;
    g_ActiveProfile = NvpwrProfileUnknown;
    /* The live policy is back at OEM, so a persisted baseline is stale now and
       must not be reused even within this boot. */
    DeletePersistedBaseline();
}

static NTSTATUS ForceKnownStockBaseline(NVPWR_CONTEXT* Ctx)
{
    NVPWR_STATUS s;
    ULONG nv;

    if (!Ctx) return STATUS_INVALID_PARAMETER;

    /* Reconstruct the exact stock baseline observed and repeatedly verified on
       this 616.92 machine. Order mirrors the successful saved-state rollback:
       restore generator inputs/ceiling, regenerate through NVIDIA's native
       eligibility setter, then restore the board MAX source FE. */
    g_Stage = NvpwrStageRootWrite;
    g_Writing = TRUE;
    InterlockedExchange((volatile LONG*)((PUCHAR)Ctx->Root + POLICY_OFFSET(Ctx, OFF_ROOT_UPPER)), (LONG)POWER_5070_STOCK);
    InterlockedExchange((volatile LONG*)((PUCHAR)Ctx->Root + POLICY_OFFSET(Ctx, OFF_ROOT_CTGP)), (LONG)POWER_5070_STOCK);
    InterlockedExchange((volatile LONG*)((PUCHAR)Ctx->Root + POLICY_OFFSET(Ctx, OFF_ROOT_AMOUNT)), 0);
    *(volatile UCHAR*)((PUCHAR)Ctx->Root + POLICY_OFFSET(Ctx, OFF_ROOT_AMOUNT_ACTIVE)) = 0;
    KeMemoryBarrier();

    nv = CallSetEligibility(Ctx, 0);
    if (nv != 0) return STATUS_UNSUCCESSFUL;

    nv = CallBoardSet(Ctx, SELECTOR_MAX, SOURCE_FE, POWER_5070_STOCK);
    if (nv != 0) return STATUS_UNSUCCESSFUL;

    RtlZeroMemory(&s, sizeof(s));
    s.Version = NVPWR_STATUS_VERSION;
    FillStatusFromContext(Ctx, &s);
    if (s.State != NvpwrStateStockBaseline)
        return STATUS_DATA_ERROR;

    ResetSessionGlobals();
    return STATUS_SUCCESS;
}

static NTSTATUS RestoreStock(VOID)
{
    NVPWR_CONTEXT ctx;
    NVPWR_STATUS s;
    NTSTATUS status;
    ULONG detail = NvpwrDetailOk;
    ULONG nv;

    if (KeGetCurrentIrql() != PASSIVE_LEVEL) return STATUS_INVALID_DEVICE_STATE;

    NVPWR_LOG_WARN("RestoreStock: request received\n");
    status = ResolveContext(&ctx, &detail);
    if (!NT_SUCCESS(status)) return status;

    RtlZeroMemory(&s, sizeof(s));
    s.Version = NVPWR_STATUS_VERSION;
    FillStatusFromContext(&ctx, &s);

    if (s.State == NvpwrStateStockBaseline) {
        if (g_SavedValid && (!SavedIdentityMatches(&ctx) || s.UpperBoundary != g_SavedUpper24))
            return STATUS_INVALID_DEVICE_STATE;
        if (g_SavedValid) ResetSessionGlobals();
        NVPWR_LOG_INFO("RestoreStock: already at coherent OEM baseline=%lu mW\n", s.UpperBoundary);
        return STATUS_SUCCESS;
    }

    if (s.State == NvpwrStateContextInvalid) return STATUS_INVALID_DEVICE_STATE;

    /* Normal same-session restore: use the state captured before our write. */
    if (g_MutationAttempted && g_SavedValid) {
        NVPWR_LOG_WARN("RestoreStock: using same-session captured baseline=%lu mW\n", g_SavedUpper24);
        if (!SavedIdentityMatches(&ctx)) {
            NVPWR_LOG_ERROR("RestoreStock: NVIDIA object identity changed; refusing blind restore\n");
            return STATUS_INVALID_DEVICE_STATE;
        }

        status = RestoreSavedRoot(&ctx);
        if (!NT_SUCCESS(status)) return status;

        nv = CallBoardSet(&ctx, SELECTOR_MAX, SOURCE_FE, g_SavedUpper24);
        if (nv != 0) return STATUS_UNSUCCESSFUL;

        RtlZeroMemory(&s, sizeof(s));
        s.Version = NVPWR_STATUS_VERSION;
        FillStatusFromContext(&ctx, &s);
        if (s.State != NvpwrStateStockBaseline || s.UpperBoundary != g_SavedUpper24)
            return STATUS_DATA_ERROR;

        ResetSessionGlobals();
        NVPWR_LOG_INFO("RestoreStock: SUCCESS captured OEM baseline restored\n");
        return STATUS_SUCCESS;
    }

    /* Driver was loaded after an older proof helper had already changed the
       616.92 runtime policy. Recover only if the live state matches that very
       narrow verified family; arbitrary MIXED states are still rejected. */
    if (!ctx.Layout621 && IsRecoverableExternalModifiedState(&s)) {
        NVPWR_LOG_WARN("RestoreStock: recognized legacy 5070 Ti proof state; using narrow known-stock recovery\n");
        return ForceKnownStockBaseline(&ctx);
    }

    NVPWR_LOG_ERROR("RestoreStock: live state is not a known safe restore family; refusing mutation\n");
    return STATUS_INVALID_DEVICE_STATE;
}

/*
    ---- Read-only NVPCF / ACPI enumeration ---------------------------------

    WHERE: IOCTL_NVPWR_ACPI_ENUM, handled by DispatchDeviceControl.
    WHAT:  lists the ACPI namespace objects declared under the NVIDIA platform
           controller device (ACPI\NVDA0820\NPCF) with IOCTL_ACPI_ENUM_CHILDREN.
    WHY:   the XMG 250 W contract drives NVPCF tables through a vendored driver
           this project cannot redistribute, so there is no existing code to
           reuse. Enumerating declared objects is the only step that yields
           evidence while evaluating no firmware method at all.

    Unlike the NVIDIA NvAPI ids, these are documented WDK interfaces: the IOCTL
    and the structures below are copied verbatim from the WDK's
    shared\acpiioct.h (Windows Kits 10.0.28000.0). They are spelled out here
    instead of including acpiioct.h so the kernel build does not depend on a
    user-mode oriented header.
*/
#ifndef FILE_DEVICE_ACPI
#define FILE_DEVICE_ACPI 0x00000032
#endif
#define NVPWR_IOCTL_ACPI_ENUM_CHILDREN  CTL_CODE(FILE_DEVICE_ACPI, 8, METHOD_BUFFERED, FILE_READ_ACCESS | FILE_WRITE_ACCESS)
#define ACPI_ENUM_CHILDREN_INPUT_SIGNATURE  'HieA'
#define ACPI_ENUM_CHILDREN_OUTPUT_SIGNATURE 'GieA'
#define ENUM_CHILDREN_IMMEDIATE_ONLY        0x1
#define ENUM_CHILDREN_MULTILEVEL            0x2
#define ENUM_CHILDREN_NAME_IS_FILTER        0x4
#define ACPI_OBJECT_HAS_CHILDREN            0x1
#define NVPWR_ACPI_RAW_MAX 16384

#pragma pack(push, 1)
typedef struct _NVPWR_ACPI_ENUM_INPUT {
    ULONG Signature;
    ULONG Flags;
    ULONG NameLength;
    CHAR  Name[1];
} NVPWR_ACPI_ENUM_INPUT;

typedef struct _NVPWR_ACPI_ENUM_CHILD {
    ULONG Flags;
    ULONG NameLength;
    CHAR  Name[1];
} NVPWR_ACPI_ENUM_CHILD;

typedef struct _NVPWR_ACPI_ENUM_OUTPUT {
    ULONG Signature;
    ULONG NumberOfChildren;
    NVPWR_ACPI_ENUM_CHILD Children[1];
} NVPWR_ACPI_ENUM_OUTPUT;
#pragma pack(pop)

/*
    NVPCF publishes this device interface on ACPI\NVDA0820\NPCF. The value was
    read out of this machine's own DeviceClasses registry rather than assumed,
    and the interface is public - it is not one of the private NvAPI ids.
*/
static const GUID g_NvpcfInterfaceGuid =
    { 0x29d92575, 0x4cb9, 0x489e, { 0xa9, 0xae, 0xd1, 0x8e, 0xfe, 0xca, 0x76, 0x91 } };

static VOID AcpiReportAppendAscii(NVPWR_ACPI_ENUM_REPORT* R, const CHAR* Text, ULONG Length)
{
    ULONG i;
    for (i = 0; i < Length && *Text != 0; ++i, ++Text) {
        if (R->TextLength + 1 >= NVPWR_ACPI_TEXT_MAX) break;
        R->Text[R->TextLength++] = (wchar_t)(UCHAR)*Text;
    }
    R->Text[R->TextLength] = 0;
}

static VOID AcpiReportAppendWide(NVPWR_ACPI_ENUM_REPORT* R, const wchar_t* Text)
{
    while (*Text != 0) {
        if (R->TextLength + 1 >= NVPWR_ACPI_TEXT_MAX) break;
        R->Text[R->TextLength++] = *Text++;
    }
    R->Text[R->TextLength] = 0;
}

static VOID AcpiReportAppendLiteral(NVPWR_ACPI_ENUM_REPORT* R, const char* Text)
{
    AcpiReportAppendAscii(R, Text, 0xFFFFFFFFu);
}

static VOID AcpiReportAppendUnsigned(NVPWR_ACPI_ENUM_REPORT* R, ULONG Value, BOOLEAN Hex)
{
    CHAR buf[16];
    const CHAR digits[] = "0123456789ABCDEF";
    ULONG n = 0, i;

    if (Value == 0) buf[n++] = '0';
    while (Value != 0 && n < sizeof(buf)) {
        buf[n++] = digits[Hex ? (Value & 0xF) : (Value % 10)];
        Value = Hex ? (Value >> 4) : (Value / 10);
    }
    for (i = 0; i < n; ++i) {
        if (R->TextLength + 1 >= NVPWR_ACPI_TEXT_MAX) break;
        R->Text[R->TextLength++] = (wchar_t)(UCHAR)buf[n - 1 - i];
    }
    R->Text[R->TextLength] = 0;
}

static VOID AcpiEnumerateChildren(NVPWR_ACPI_ENUM_REPORT* Report)
{
    PWSTR links = NULL;
    UNICODE_STRING link;
    KEVENT event;
    IO_STATUS_BLOCK iosb;
    PFILE_OBJECT fileObject = NULL;
    PDEVICE_OBJECT deviceObject = NULL;
    PUCHAR raw;
    NTSTATUS status;
    ULONG length = 0;

    RtlZeroMemory(Report, sizeof(*Report));
    Report->Version = NVPWR_ACPI_ENUM_VERSION;
    Report->Status = STATUS_NOT_SUPPORTED;

    if (KeGetCurrentIrql() != PASSIVE_LEVEL) {
        AcpiReportAppendLiteral(Report, "acpienum: requires PASSIVE_LEVEL\r\n");
        return;
    }

    status = IoGetDeviceInterfaces(&g_NvpcfInterfaceGuid, NULL, 0, &links);
    if (!NT_SUCCESS(status) || links == NULL) {
        AcpiReportAppendLiteral(Report, "acpienum: IoGetDeviceInterfaces failed status=0x");
        AcpiReportAppendUnsigned(Report, (ULONG)status, TRUE);
        AcpiReportAppendLiteral(Report, "\r\n");
        return;
    }

    AcpiReportAppendLiteral(Report, "interface: ");
    while (links[length] != 0) ++length;
    AcpiReportAppendWide(Report, links);
    AcpiReportAppendLiteral(Report, "\r\n");

    RtlInitUnicodeString(&link, links);
    status = IoGetDeviceObjectPointer(&link, FILE_READ_ATTRIBUTES, &fileObject, &deviceObject);
    ExFreePool(links);
    links = NULL;
    if (!NT_SUCCESS(status)) {
        AcpiReportAppendLiteral(Report, "acpienum: IoGetDeviceObjectPointer failed status=0x");
        AcpiReportAppendUnsigned(Report, (ULONG)status, TRUE);
        AcpiReportAppendLiteral(Report, "\r\n");
        return;
    }

    raw = (PUCHAR)ExAllocatePool2(POOL_FLAG_NON_PAGED, NVPWR_ACPI_RAW_MAX, NVPWR_TAG);
    if (raw == NULL) {
        AcpiReportAppendLiteral(Report, "acpienum: allocation failed\r\n");
        ObDereferenceObject(fileObject);
        return;
    }
    RtlZeroMemory(raw, NVPWR_ACPI_RAW_MAX);

    {
        UCHAR input[sizeof(NVPWR_ACPI_ENUM_INPUT) + 4];
        PIRP irp;

        RtlZeroMemory(input, sizeof(input));
        ((NVPWR_ACPI_ENUM_INPUT*)input)->Signature = ACPI_ENUM_CHILDREN_INPUT_SIGNATURE;
        ((NVPWR_ACPI_ENUM_INPUT*)input)->Flags = ENUM_CHILDREN_MULTILEVEL;
        ((NVPWR_ACPI_ENUM_INPUT*)input)->NameLength = 0;

        KeInitializeEvent(&event, NotificationEvent, FALSE);
        irp = IoBuildDeviceIoControlRequest(NVPWR_IOCTL_ACPI_ENUM_CHILDREN, deviceObject,
            input, sizeof(input), raw, NVPWR_ACPI_RAW_MAX, FALSE, &event, &iosb);
        if (irp == NULL) {
            status = STATUS_INSUFFICIENT_RESOURCES;
        } else {
            status = IoCallDriver(deviceObject, irp);
            if (status == STATUS_PENDING) {
                KeWaitForSingleObject(&event, Executive, KernelMode, FALSE, NULL);
                status = iosb.Status;
            }
        }
    }
    Report->Status = status;

    if (!NT_SUCCESS(status)) {
        AcpiReportAppendLiteral(Report, "acpienum: enumeration failed status=0x");
        AcpiReportAppendUnsigned(Report, (ULONG)status, TRUE);
        AcpiReportAppendLiteral(Report, "  (the device stack may not forward ACPI IOCTLs)\r\n");
        ExFreePoolWithTag(raw, NVPWR_TAG);
        ObDereferenceObject(fileObject);
        return;
    }

    {
        NVPWR_ACPI_ENUM_OUTPUT* out = (NVPWR_ACPI_ENUM_OUTPUT*)raw;

        if (out->Signature != ACPI_ENUM_CHILDREN_OUTPUT_SIGNATURE) {
            AcpiReportAppendLiteral(Report, "acpienum: unexpected output signature 0x");
            AcpiReportAppendUnsigned(Report, out->Signature, TRUE);
            AcpiReportAppendLiteral(Report, "\r\n");
        } else {
            PUCHAR cursor = (PUCHAR)&out->Children[0];
            ULONG i;

            AcpiReportAppendLiteral(Report, "children: ");
            AcpiReportAppendUnsigned(Report, out->NumberOfChildren, FALSE);
            AcpiReportAppendLiteral(Report, "\r\n");

            /* Every step is bounds checked against the buffer we own: the
               layout comes from firmware, so it is never trusted. */
            for (i = 0; i < out->NumberOfChildren && i < 4096; ++i) {
                NVPWR_ACPI_ENUM_CHILD* child = (NVPWR_ACPI_ENUM_CHILD*)cursor;
                ULONG need;

                if ((PUCHAR)child + (2 * sizeof(ULONG)) > raw + NVPWR_ACPI_RAW_MAX) break;
                need = (2 * sizeof(ULONG)) + child->NameLength;
                if (child->NameLength == 0 || child->NameLength > 256 ||
                    (PUCHAR)child + need > raw + NVPWR_ACPI_RAW_MAX)
                    break;

                AcpiReportAppendLiteral(Report, "  ");
                AcpiReportAppendAscii(Report, child->Name, child->NameLength);
                AcpiReportAppendLiteral(Report, "  flags=0x");
                AcpiReportAppendUnsigned(Report, child->Flags, TRUE);
                AcpiReportAppendLiteral(Report, "\r\n");

                ++Report->ChildCount;
                cursor = (PUCHAR)child + need;
            }
        }
    }

    ExFreePoolWithTag(raw, NVPWR_TAG);
    ObDereferenceObject(fileObject);
}

#include "policy_request.h"

static DRIVER_DISPATCH DispatchCreateClose;
static DRIVER_DISPATCH DispatchDeviceControl;
static DRIVER_UNLOAD DriverUnload;
DRIVER_INITIALIZE DriverEntry;

static NTSTATUS DispatchCreateClose(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    UNREFERENCED_PARAMETER(DeviceObject);
    Irp->IoStatus.Status = STATUS_SUCCESS;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return STATUS_SUCCESS;
}

static NTSTATUS DispatchDeviceControl(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PIO_STACK_LOCATION stack;
    ULONG code;
    NTSTATUS status = STATUS_INVALID_DEVICE_REQUEST;
    ULONG_PTR information = 0;

    UNREFERENCED_PARAMETER(DeviceObject);
    stack = IoGetCurrentIrpStackLocation(Irp);
    code = stack->Parameters.DeviceIoControl.IoControlCode;

    switch (code) {
    case IOCTL_NVPWR_STATUS:
        if (stack->Parameters.DeviceIoControl.OutputBufferLength < sizeof(NVPWR_STATUS)) {
            status = STATUS_BUFFER_TOO_SMALL;
            break;
        }
        status = RunPolicyRequest(0, (NVPWR_STATUS*)Irp->AssociatedIrp.SystemBuffer, 0, 0);
        if (NT_SUCCESS(status)) information = sizeof(NVPWR_STATUS);
        break;

    case IOCTL_NVPWR_ACPI_ENUM:
        if (stack->Parameters.DeviceIoControl.OutputBufferLength < sizeof(NVPWR_ACPI_ENUM_REPORT)) {
            status = STATUS_BUFFER_TOO_SMALL;
            break;
        }
        AcpiEnumerateChildren((NVPWR_ACPI_ENUM_REPORT*)Irp->AssociatedIrp.SystemBuffer);
        information = sizeof(NVPWR_ACPI_ENUM_REPORT);
        status = STATUS_SUCCESS;
        break;

    case IOCTL_NVPWR_SET_POWER:
        if (stack->Parameters.DeviceIoControl.InputBufferLength < sizeof(NVPWR_SET_POWER)) {
            status = STATUS_BUFFER_TOO_SMALL;
            break;
        }
        {
            NVPWR_SET_POWER* request = (NVPWR_SET_POWER*)Irp->AssociatedIrp.SystemBuffer;
            if (request->Version != NVPWR_SET_VERSION) {
                status = STATUS_INVALID_PARAMETER;
                break;
            }
            NVPWR_LOG_INFO("IOCTL_SET_POWER: profile=%lu target=%lu mW\n",
                request->Profile, request->TargetMilliwatts);
            status = RunPolicyRequest(1, NULL, request->Profile, request->TargetMilliwatts);
            if (NT_SUCCESS(status))
                NVPWR_LOG_INFO("IOCTL_SET_POWER: completed NTSTATUS=0x%08X\n", status);
            else
                NVPWR_LOG_ERROR("IOCTL_SET_POWER: failed NTSTATUS=0x%08X\n", status);
        }
        break;

    case IOCTL_NVPWR_RESTORE:
        NVPWR_LOG_WARN("IOCTL_RESTORE: requested\n");
        status = RunPolicyRequest(2, NULL, 0, 0);
        if (NT_SUCCESS(status))
            NVPWR_LOG_INFO("IOCTL_RESTORE: completed NTSTATUS=0x%08X\n", status);
        else
            NVPWR_LOG_ERROR("IOCTL_RESTORE: failed NTSTATUS=0x%08X\n", status);
        break;

    default:
        status = STATUS_INVALID_DEVICE_REQUEST;
        break;
    }

    Irp->IoStatus.Status = status;
    Irp->IoStatus.Information = information;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return status;
}

static VOID DriverUnload(PDRIVER_OBJECT DriverObject)
{
    UNREFERENCED_PARAMETER(DriverObject);

    NVPWR_LOG_WARN("DriverUnload: unloading. No implicit NVIDIA restore is performed.\n");

    /* No implicit calls into NVIDIA on unload. Explicit restore is separate.
       If restore has not succeeded, reboot to reconstruct stock state. */

    IoDeleteSymbolicLink(&g_SymbolicLink);
    if (g_DeviceObject) {
        IoDeleteDevice(g_DeviceObject);
        g_DeviceObject = NULL;
    }
}

/*
    Access control
    --------------
    The device is created with an explicit SDDL: only LocalSystem and Builtin
    Administrators get access. Previously IoCreateDevice applied the default
    DACL, so any caller the default DACL happened to allow could submit power
    writes to the NVIDIA policy.
*/
static const GUID g_NvpwrDeviceClassGuid =
{ 0xB0C1D2E3, 0x4F56, 0x789A, { 0xBC, 0xDE, 0xF0, 0x12, 0x34, 0x56, 0x78, 0x90 } };

NTSTATUS DriverEntry(PDRIVER_OBJECT DriverObject, PUNICODE_STRING RegistryPath)
{
    NTSTATUS status;
    UNICODE_STRING deviceName;
    UNICODE_STRING sddl;
    ULONG i;

    UNREFERENCED_PARAMETER(RegistryPath);

    NVPWR_LOG_INFO("DriverEntry: Nvpwr 3.0 unified build loading\n");
    KeInitializeMutex(&g_OperationMutex, 0);
    RtlInitUnicodeString(&deviceName, L"\\Device\\Nvpwr");
    RtlInitUnicodeString(&g_SymbolicLink, L"\\DosDevices\\Nvpwr");
    RtlInitUnicodeString(&sddl, L"D:P(A;;GA;;;SY)(A;;GA;;;BA)");

    status = IoCreateDeviceSecure(
        DriverObject,
        0,
        &deviceName,
        FILE_DEVICE_UNKNOWN,
        FILE_DEVICE_SECURE_OPEN,
        FALSE,
        &sddl,
        &g_NvpwrDeviceClassGuid,
        &g_DeviceObject);
    if (!NT_SUCCESS(status)) {
        NVPWR_LOG_ERROR("DriverEntry: IoCreateDeviceSecure failed NTSTATUS=0x%08X\n", status);
        return status;
    }

    status = IoCreateSymbolicLink(&g_SymbolicLink, &deviceName);
    if (!NT_SUCCESS(status)) {
        IoDeleteDevice(g_DeviceObject);
        g_DeviceObject = NULL;
        return status;
    }

    for (i = 0; i <= IRP_MJ_MAXIMUM_FUNCTION; ++i)
        DriverObject->MajorFunction[i] = DispatchCreateClose;

    DriverObject->MajorFunction[IRP_MJ_DEVICE_CONTROL] = DispatchDeviceControl;
    DriverObject->DriverUnload = DriverUnload;
    g_DeviceObject->Flags &= ~DO_DEVICE_INITIALIZING;
    /*
        Recover a baseline captured by an earlier Nvpwr.sys session in this same
        boot. A raised policy lives in nvlddmkm and therefore survives our
        unload, while the captured baseline used to live only in RAM - which left
        restore impossible without a reboot.
    */
    LoadPersistedBaseline();

    NVPWR_LOG_INFO("DriverEntry: device \\Device\\Nvpwr and \\DosDevices\\Nvpwr ready\n");
    return STATUS_SUCCESS;
}
