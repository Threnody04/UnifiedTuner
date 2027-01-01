#pragma once
#include <Windows.h>
#include <string>
#include <vector>
#include <cstddef>

struct NvapiTuneRange {
    bool Supported = false;
    LONG Current = 0;
    LONG Min = 0;
    LONG Max = 0;
};

/*
    ---- V/F curve, read-only (P1) ----------------------------------------

    WHERE: filled by the same read-only probe pass that already reads the
           9248-byte V/F control buffer, so this adds no new driver calls.
    WHY:   the V/F table is a private structure and no capture for 617.14 has
           been seen yet, so this stage only reports evidence (versions, mask,
           non-zero span, candidate layouts). Nothing here is written back and
           the decoded "Run" is a hypothesis, not a confirmed layout.
*/
struct NvapiVfCurve {
    bool InfoAvailable = false;
    bool ControlReadable = false;
    ULONG InfoVersion = 0;
    ULONG ControlVersion = 0;
    std::size_t ControlBytes = 0;
    ULONG MaskBits = 0;        /* set bits in the driver's 256-bit point mask */
    ULONG FirstNonZero = 0;    /* dword offsets of the non-zero span */
    ULONG LastNonZero = 0;
    ULONG PlausiblePairs = 0;  /* packed (index << 16) | MHz dwords: rejected */
    std::wstring HeaderHex;

    /*
        Structure analysis, derived from the data instead of assumed.

        Observed on 617.14: non-zero dwords sit at +22, +31, +40 ... +1201, a
        constant 9-dword (36-byte) gap, and 8 + 9*132 + 5 == 1201, which means
        the buffer is a 32-byte header followed by 256 slots of 36 bytes.
        FieldStats then shows whether any field actually varies per point, which
        is what decides if this interface carries a usable curve at all.
    */
    std::wstring PayloadDump;      /* first payload dwords, offset=value */
    ULONG NonZeroCount = 0;
    ULONG DominantDeltaDwords = 0; /* most frequent gap between non-zero dwords */
    ULONG DominantDeltaHits = 0;
    ULONG SlotCount = 0;           /* slots the buffer can hold at that stride */
    ULONG KHzLike = 0;
    LONG MinValue = 0;
    LONG MaxValue = 0;
    std::wstring FieldStats;       /* per-field nonzero/min/max inside a slot */
    std::wstring SlotSamples;      /* full contents of a few slots */

    /*
        All populated slot values in slot order. Confirmed experimentally: this
        array changes when an Afterburner curve is applied, so it is the field a
        curve editor writes. Dumping it in full allows aligning it point by point
        against the curve values Afterburner displays, which is what pins down
        the unit before any write is attempted.
    */
    std::wstring CurveValues;
    ULONG CurveCount = 0;

    /* INFO buffer profile: the voltage axis is expected here, not in control. */
    ULONG InfoBytes = 0;
    ULONG InfoFirstNonZero = 0;
    ULONG InfoLastNonZero = 0;
    ULONG InfoDistinct = 0;
    LONG InfoMin = 0;
    LONG InfoMax = 0;
    std::wstring InfoDump;

    std::wstring Error;
};

struct NvapiTunerState {
    bool NvapiReady = false;
    std::wstring Error;

    NvapiTuneRange CoreMHz{};
    NvapiTuneRange MemoryMHz{};
    NvapiTuneRange NvvddMv{};

    bool XbarWritable = false;
    LONG XbarMHz = 0;
    LONG XbarPhysicalMHz = 0;
    LONG XbarMinMHz = -1000;
    LONG XbarMaxMHz = 1000;
    ULONG XbarEntryBase = 0;
    ULONG XbarEntryStride = 0;
    ULONG XbarDomainIndex = 1;

    bool MsvddWritable = false;
    LONG MsvddMv = 0;
    LONG MsvddMinMv = -100;
    LONG MsvddMaxMv = 100;

    bool RatioWritable = false;
    double GpcXbarRatio = 0.0;
    ULONG GpcXbarRatioRaw = 0;

    bool VfInfoAvailable = false;
    bool VfControlReadable = false;
    ULONG VfInfoVersion = 0;
    ULONG VfControlVersion = 0;
    NvapiVfCurve Vf{};

    bool AdcInfoAvailable = false;
    bool AdcStatusAvailable = false;
    ULONG AdcDeviceMask = 0;

    /*
        Read-only structural profile of the clock buffers that this tool reads
        but never parsed: ClockDomains info/control and the raw Pstates20 buffer.
        The V/F buffers were shown to carry only a voltage axis plus three flags,
        so any per-point frequency table would have to live in one of these.
    */
    std::wstring ClockProfile;
};

struct NvapiTuneRequest {
    bool SetCore = false;
    LONG CoreMHz = 0;
    bool SetMemory = false;
    LONG MemoryMHz = 0;
    bool SetNvvdd = false;
    LONG NvvddMv = 0;

    bool SetXbar = false;
    LONG XbarMHz = 0;
    bool SetMsvdd = false;
    LONG MsvddMv = 0;

    bool SetRatio = false;
    double GpcXbarRatio = 0.9;
};

// Probe is read-only.  allowMsvdd should be true only for profiles where a
// separately controllable XBAR-domain MSVDD request is intended to be exposed.
bool ProbeNvapiTuner(NvapiTunerState& out, bool allowMsvdd);

// Applies only capabilities that were requested and re-validates every live
// structure before SET.  SET is followed by GET/readback; on failure this
// function attempts a session-baseline rollback.
bool ApplyNvapiTuning(const NvapiTuneRequest& request, bool allowMsvdd,
    NvapiTunerState& post, std::wstring& error);

// Restores the values captured before the first successful tuning mutation in
// this process.  If no mutation occurred it is a no-op followed by a probe.
bool ResetNvapiTuning(bool allowMsvdd, NvapiTunerState& post, std::wstring& error);

std::wstring FormatNvapiTuner(const NvapiTunerState& s);

/* Read-only V/F curve evidence report (P1). Never writes to the driver. */
std::wstring FormatVfCurve(const NvapiVfCurve& c);
