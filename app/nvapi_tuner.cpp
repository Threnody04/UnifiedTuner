#include "nvapi_tuner.h"
#include "nvapi_ids.h"
#include <vector>
#include <sstream>
#include <iomanip>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <climits>

namespace {
using QueryInterfaceFn = void* (__cdecl*)(ULONG);
using NvInitFn = LONG (__cdecl*)();
using EnumGpuFn = LONG (__cdecl*)(void**, ULONG*);
using GpuBufferFn = LONG (__cdecl*)(void*, void*);

// Interface IDs, versions, buffer sizes, seed masks and structural offsets all
// live in nvapi_ids.h so this reader and the capability probe (nvapi_probe.cpp)
// can never diverge.
using namespace nvapi_ids;

struct NvSession {
    HMODULE Module = nullptr;
    QueryInterfaceFn QI = nullptr;
    void* Gpu = nullptr;
    NvInitFn Unload = nullptr;

    ~NvSession() {
        if (Unload) Unload();
        if (Module) FreeLibrary(Module);
    }

    bool Open(std::wstring& error) {
        Module = LoadLibraryExW(L"nvapi64.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!Module) { error = L"nvapi64.dll could not be loaded"; return false; }
        QI = reinterpret_cast<QueryInterfaceFn>(GetProcAddress(Module, "nvapi_QueryInterface"));
        if (!QI) { error = L"nvapi_QueryInterface is missing"; return false; }
        auto init = reinterpret_cast<NvInitFn>(QI(NVAPI_INITIALIZE));
        auto enumGpu = reinterpret_cast<EnumGpuFn>(QI(NVAPI_ENUM_PHYSICAL_GPUS));
        Unload = reinterpret_cast<NvInitFn>(QI(NVAPI_UNLOAD));
        if (!init || !enumGpu) { error = L"NvAPI initialize/enumeration interfaces are missing"; return false; }
        if (init() != NVAPI_OK) { error = L"NvAPI_Initialize failed"; return false; }
        void* gpus[64]{}; ULONG count = 0;
        if (enumGpu(gpus, &count) != NVAPI_OK || count != 1 || !gpus[0]) { error = L"Tuning requires one NVIDIA GPU"; return false; }
        Gpu = gpus[0];
        return true;
    }

    GpuBufferFn Fn(ULONG id) const {
        return QI ? reinterpret_cast<GpuBufferFn>(QI(id)) : nullptr;
    }
};

static ULONG U32(const std::vector<unsigned char>& b, size_t off) {
    ULONG v = 0; if (off + 4 <= b.size()) std::memcpy(&v, b.data() + off, 4); return v;
}
static LONG I32(const std::vector<unsigned char>& b, size_t off) {
    LONG v = 0; if (off + 4 <= b.size()) std::memcpy(&v, b.data() + off, 4); return v;
}
static void PutU32(std::vector<unsigned char>& b, size_t off, ULONG v) {
    if (off + 4 <= b.size()) std::memcpy(b.data() + off, &v, 4);
}
static void PutI32(std::vector<unsigned char>& b, size_t off, LONG v) {
    if (off + 4 <= b.size()) std::memcpy(b.data() + off, &v, 4);
}

static LONG KHzToMHz(LONG khz) { return khz / 1000; }
static LONG MHzToKHz(LONG mhz) {
    const long long v = static_cast<long long>(mhz) * 1000ll;
    if (v > 0x7fffffffll) return 0x7fffffff;
    if (v < static_cast<long long>(INT_MIN)) return INT_MIN;
    return static_cast<LONG>(v);
}
static LONG UvToMv(LONG uv) { return uv / 1000; }
static LONG MvToUv(LONG mv) {
    const long long v = static_cast<long long>(mv) * 1000ll;
    if (v > 0x7fffffffll) return 0x7fffffff;
    if (v < static_cast<long long>(INT_MIN)) return INT_MIN;
    return static_cast<LONG>(v);
}

static std::wstring HexBytes(const std::vector<unsigned char>& b, size_t off, size_t n) {
    wchar_t t[8]{}; std::wstring out;
    for (size_t i = 0; i < n && off + i < b.size(); ++i) {
        swprintf_s(t, L"%02X", b[off + i]);
        if (i) out += L" ";
        out += t;
    }
    return out;
}

/*
    Read-only V/F curve evidence (P1).

    The 9248-byte control buffer is a private NVIDIA structure with no public
    layout.  This pass only gathers evidence: it never writes anything back.
    It reuses the buffer the probe already fetched for the readback check.

    Reported evidence:
      - non-zero span of the buffer (dword offsets),
      - count of dwords shaped like (index << 16) | MHz, which is the shape
        a V/F point table would use if each entry carries a point index in the
        high half and a frequency in the low half,
      - the best repeating stride over that span and how many points a uniform
        table under that stride would have,
      - a few samples decoded under the best candidate so a later stage can
        confirm or reject the hypothesis.

    Nothing here validates the actual frequency units; the MHz labels are
    provisional until a real capture confirms the layout.
*/
static void ParseVfCurve(const std::vector<unsigned char>& b, NvapiVfCurve& c) {
    if (b.size() < 36) { c.Error = L"control buffer too small"; return; }
    c.ControlBytes = b.size();

    ULONG mask[8]{}; std::memcpy(mask, b.data() + 4, 32);
    for (int i = 0; i < 256; ++i) if (mask[i / 32] & (1ul << (i % 32))) ++c.MaskBits;

    size_t first = SIZE_MAX, last = 0;
    for (size_t off = 36; off + 4 <= b.size(); off += 4) {
        const ULONG v = U32(b, off);
        if (v != 0) { if (first == SIZE_MAX) first = off; last = off; }
    }
    c.FirstNonZero = static_cast<ULONG>(first / 4);
    c.LastNonZero = static_cast<ULONG>(last / 4);
    if (first == SIZE_MAX || last <= first) { c.Error = L"control buffer has no non-zero payload"; return; }

    ULONG pairs = 0;
    for (size_t off = first; off + 4 <= last + 4; off += 4) {
        const ULONG v = U32(b, off);
        if (v != 0 && (v >> 16) != 0 && (v & 0xFFFFu) != 0 && (v & 0xFFFFu) < 2000u) ++pairs;
    }
    c.PlausiblePairs = pairs;

    std::vector<ULONG> nz;
    for (size_t off = first; off + 4 <= last + 4; off += 4)
        if (U32(b, off) != 0) nz.push_back(static_cast<ULONG>(off / 4));
    c.NonZeroCount = static_cast<ULONG>(nz.size());

    /* Value range and band classification. */
    LONG mn = INT_MAX, mx = INT_MIN;
    for (ULONG o : nz) {
        const LONG v = I32(b, static_cast<size_t>(o) * 4);
        if (v < mn) mn = v;
        if (v > mx) mx = v;
        if (v >= 100000 && v <= 6000000) ++c.KHzLike;
    }
    c.MinValue = (mn == INT_MAX) ? 0 : mn;
    c.MaxValue = (mx == INT_MIN) ? 0 : mx;

    /* First payload dwords, raw. */
    {
        std::wstringstream pd;
        const size_t words = 48;
        for (size_t i = 0; i < words; ++i) {
            const size_t off = first + i * 4;
            if (off + 4 > last + 4) break;
            pd << L"+" << (off / 4) << L"=" << I32(b, off);
            if (i + 1 < words) pd << ((i % 6 == 5) ? L"\r\n" : L"  ");
        }
        c.PayloadDump = pd.str();
    }

    /*
        Detect the slot stride from the data: the most frequent gap between
        consecutive non-zero dwords. Nothing is assumed about the layout.
    */
    ULONG hist[65]{};
    for (size_t i = 1; i < nz.size(); ++i) {
        const ULONG d = nz[i] - nz[i - 1];
        if (d <= 64u) ++hist[d];
    }
    for (ULONG d = 1; d <= 64u; ++d) {
        if (hist[d] > c.DominantDeltaHits) { c.DominantDeltaHits = hist[d]; c.DominantDeltaDwords = d; }
    }
    const ULONG stride = c.DominantDeltaDwords;
    if (stride >= 1u && stride <= 16u) {
        const size_t total = b.size() / 4;
        c.SlotCount = (total > nz[0]) ? static_cast<ULONG>((total - nz[0]) / stride) : 0u;

        /*
            Per-field statistics. If exactly one field carries data and every
            slot holds the same value there, this interface does not expose a
            per-point curve: it is a limits/control block, and a curve editor
            cannot be built on it.
        */
        std::wstringstream fs;
        for (ULONG j = 0; j < stride; ++j) {
            ULONG hits = 0; LONG fmn = INT_MAX, fmx = INT_MIN;
            for (size_t off = nz[0] + j; off < total; off += stride) {
                const LONG v = I32(b, off * 4);
                if (v != 0) { ++hits; if (v < fmn) fmn = v; if (v > fmx) fmx = v; }
            }
            fs << L"field[" << j << L"] nonzero=" << hits;
            if (hits) fs << L" min=" << fmn << L" max=" << fmx;
            fs << ((j + 1 < stride) ? L"  " : L"");
        }
        c.FieldStats = fs.str();

        /* Full contents of the first three populated slots and the last one. */
        std::wstringstream rs;
        const size_t lastSlotStart = nz.empty() ? 0 : (nz[nz.size() - 1] >= (stride - 1)
            ? ((nz[nz.size() - 1] - (stride - 1)) / stride) * stride + nz[0] : nz[0]);
        const size_t starts[4] = { nz[0], nz[0] + stride, nz[0] + 2 * stride, lastSlotStart };
        for (size_t si = 0; si < 4; ++si) {
            rs << L"slot@" << starts[si] << L":";
            for (ULONG j = 0; j < stride; ++j) {
                const size_t off = starts[si] + j;
                rs << L" " << ((off < total) ? I32(b, off * 4) : 0);
            }
            rs << ((si + 1 < 4) ? L"\r\n" : L"");
        }
        c.SlotSamples = rs.str();

        /* Full value list in slot order, for point-by-point alignment. */
        std::wstringstream cv;
        for (ULONG i = 0; i < c.SlotCount; ++i) {
            const size_t off = nz[0] + static_cast<size_t>(i) * stride;
            if (off * 4 + 4 > b.size()) break;
            const LONG v = I32(b, off * 4);
            if (v == 0) continue;
            cv << i << L":" << v;
            ++c.CurveCount;
            cv << (((c.CurveCount % 8) == 0) ? L"\r\n" : L"  ");
        }
        c.CurveValues = cv.str();
    }
    c.HeaderHex = HexBytes(b, 0, 36);
}

/*
    Read-only profile of the V/F INFO buffer, where the voltage axis is expected
    (the control buffer carries only zeroed per-point fields on 617.14 so far).
*/
static void ParseVfInfo(const std::vector<unsigned char>& b, NvapiVfCurve& c) {
    c.InfoBytes = static_cast<ULONG>(b.size());
    if (b.size() < 40) return;
    size_t first = SIZE_MAX, last = 0;
    for (size_t off = 32; off + 4 <= b.size(); off += 4) {
        if (U32(b, off) != 0) { if (first == SIZE_MAX) first = off; last = off; }
    }
    if (first == SIZE_MAX) return;
    c.InfoFirstNonZero = static_cast<ULONG>(first / 4);
    c.InfoLastNonZero = static_cast<ULONG>(last / 4);

    LONG mn = INT_MAX, mx = INT_MIN;
    std::vector<LONG> distinct;
    for (size_t off = first; off + 4 <= last + 4; off += 4) {
        const LONG v = I32(b, off);
        if (v == 0) continue;
        if (v < mn) mn = v;
        if (v > mx) mx = v;
        bool seen = false;
        for (LONG d : distinct) if (d == v) { seen = true; break; }
        if (!seen && distinct.size() < 4096) distinct.push_back(v);
    }
    c.InfoMin = (mn == INT_MAX) ? 0 : mn;
    c.InfoMax = (mx == INT_MIN) ? 0 : mx;
    c.InfoDistinct = static_cast<ULONG>(distinct.size());

    std::wstringstream d;
    const size_t words = 32;
    for (size_t i = 0; i < words; ++i) {
        const size_t off = first + i * 4;
        if (off + 4 > last + 4) break;
        d << L"+" << (off / 4) << L"=" << I32(b, off);
        if (i + 1 < words) d << ((i % 6 == 5) ? L"\r\n" : L"  ");
    }
    c.InfoDump = d.str();
}

struct PstatesFields {
    bool Core = false; size_t CoreDelta = 0; LONG CoreCur = 0, CoreMin = 0, CoreMax = 0;
    bool Memory = false; size_t MemDelta = 0; LONG MemCur = 0, MemMin = 0, MemMax = 0;
    bool Nvvdd = false; size_t VoltDelta = 0; LONG VoltCur = 0, VoltMin = 0, VoltMax = 0;
};

/* --------------------------------------------------------------------------
   Generic read-only structural profiler.

   Used for the buffers this tool reads but never parsed: ClockDomains info and
   control, and the raw Pstates20 buffer. It assumes no layout: it reports the
   non-zero span, value bands (so a frequency array can be spotted), the most
   frequent dword gap as a candidate stride, and per-field non-zero/min/max.
   Nothing is ever written back.
   -------------------------------------------------------------------------- */
static void AppendBufferProfile(std::wstring& dst, const std::vector<unsigned char>& b,
    const wchar_t* label, size_t headerBytes)
{
    dst += L"\r\n";
    dst += label;
    dst += L": ";
    if (b.size() <= headerBytes + 8) { dst += L"buffer too small\r\n"; return; }

    size_t first = SIZE_MAX, last = 0;
    for (size_t off = headerBytes; off + 4 <= b.size(); off += 4)
        if (U32(b, off) != 0) { if (first == SIZE_MAX) first = off; last = off; }
    if (first == SIZE_MAX) { dst += L"all zero\r\n"; return; }

    std::vector<ULONG> nz;
    LONG mn = INT_MAX, mx = INT_MIN;
    ULONG freqMHz = 0, freqKHz = 0, voltUv = 0, smallInt = 0;
    for (size_t off = first; off + 4 <= last + 4; off += 4) {
        const LONG v = I32(b, off);
        if (v == 0) continue;
        nz.push_back(static_cast<ULONG>(off / 4));
        if (v < mn) mn = v;
        if (v > mx) mx = v;
        if (v >= 300 && v <= 3500) ++freqMHz;
        if (v >= 300000 && v <= 3500000) ++freqKHz;
        if (v >= 300000 && v <= 1100000) ++voltUv;
        if (v >= 1 && v <= 256) ++smallInt;
    }

    std::wstringstream s;
    s << b.size() << L"B  span +" << (first / 4) << L"..+" << (last / 4)
      << L"  nonzero=" << nz.size() << L"  range " << mn << L".." << mx << L"\r\n"
      << L"  bands: freqMHz(300..3500)=" << freqMHz << L"  freqKHz(3e5..3.5e6)=" << freqKHz
      << L"  volt_uV(3e5..1.1e6)=" << voltUv << L"  small(1..256)=" << smallInt << L"\r\n";

    ULONG hist[129]{};
    for (size_t i = 1; i < nz.size(); ++i) {
        const ULONG d = nz[i] - nz[i - 1];
        if (d <= 128u) ++hist[d];
    }
    ULONG sd = 0, sh = 0;
    for (ULONG d = 1; d <= 128u; ++d) if (hist[d] > sh) { sh = hist[d]; sd = d; }
    s << L"  stride " << sd << L" dwords (" << (sd * 4) << L"B) hits=" << sh;
    if (sd >= 1u && sd <= 32u && nz.size() >= 4u) {
        s << L"  per-field:";
        for (ULONG j = 0; j < sd; ++j) {
            ULONG hits = 0; LONG fmn = INT_MAX, fmx = INT_MIN;
            for (size_t off = nz[0] + j; off * 4 + 4 <= b.size(); off += sd) {
                const LONG v = I32(b, off * 4);
                if (v != 0) { ++hits; if (v < fmn) fmn = v; if (v > fmx) fmx = v; }
            }
            s << L" f" << j << L"=" << hits;
            if (hits) s << L"(" << fmn << L".." << fmx << L")";
        }
    }
    s << L"\r\n  sample:";
    for (size_t i = 0; i < 16; ++i) {
        const size_t off = first + i * 4;
        if (off + 4 > last + 4) break;
        s << L" +" << (off / 4) << L"=" << I32(b, off);
    }
    s << L"\r\n";
    dst += s.str();
}

/*
    Read-only probe of the remaining clock-bearing buffers. The V/F pair was
    shown to carry only a voltage axis plus three flags, so if a per-point
    frequency table exists anywhere it must be here.
*/
static void ProbeClockBuffers(NvSession& s, const std::vector<unsigned char>& clkGet,
    const std::vector<unsigned char>& pstates, NvapiTunerState& out)
{
    if (!clkGet.empty()) AppendBufferProfile(out.ClockProfile, clkGet, L"ClockDomains control (GET)", 12);
    if (!pstates.empty()) AppendBufferProfile(out.ClockProfile, pstates, L"Pstates20 (GET)", PSTATES_HEADER);

    auto infoFn = s.Fn(ID_CLK_INFO);
    if (!infoFn) { out.ClockProfile += L"\r\nClockDomains info: interface not present\r\n"; return; }
    std::vector<unsigned char> ib(CLK_INFO_SIZE, 0);
    PutU32(ib, 0, CLK_INFO_VERSION);
    const LONG rc = infoFn(s.Gpu, ib.data());
    if (rc != NVAPI_OK || U32(ib, 0) != CLK_INFO_VERSION) {
        out.ClockProfile += L"\r\nClockDomains info: GET failed rc=" + std::to_wstring(rc) + L"\r\n";
        return;
    }
    AppendBufferProfile(out.ClockProfile, ib, L"ClockDomains info (GET)", 4);
}

static bool ReadPstates(NvSession& s, std::vector<unsigned char>& b, PstatesFields& f, std::wstring& error) {
    auto get = s.Fn(ID_PSTATES_GET);
    if (!get) { error = L"Pstates20 GET interface missing"; return false; }
    b.assign(PSTATES_SIZE, 0); PutU32(b, 0, PSTATES_VERSION);
    LONG rc = get(s.Gpu, b.data());
    if (rc != NVAPI_OK) { error = L"Pstates20 GET failed rc=" + std::to_wstring(rc); return false; }
    if (U32(b, 0) != PSTATES_VERSION) { error = L"Pstates20 version/layout mismatch"; return false; }
    const ULONG np = std::min<ULONG>(U32(b, 8), static_cast<ULONG>(PSTATES_COUNT));
    const ULONG nc = std::min<ULONG>(U32(b, 12), static_cast<ULONG>(PSTATE_CLOCKS));
    const ULONG nv = std::min<ULONG>(U32(b, 16), 4u);
    size_t p0 = SIZE_MAX;
    for (ULONG p = 0; p < np; ++p) {
        size_t po = PSTATES_HEADER + static_cast<size_t>(p) * PSTATE_SIZE;
        if (po + PSTATE_SIZE > b.size()) break;
        if (U32(b, po) == 0u) { p0 = po; break; }
    }
    if (p0 == SIZE_MAX) { error = L"Pstates20 P0 record was not found"; return false; }
    f = {};
    for (ULONG c = 0; c < nc; ++c) {
        const size_t co = p0 + CLOCKS_OFF + static_cast<size_t>(c) * CLOCK_SIZE;
        if (co + CLOCK_SIZE > b.size()) break;
        const ULONG domain = U32(b, co);
        const LONG cur = I32(b, co + 12), mn = I32(b, co + 16), mx = I32(b, co + 20);
        if (mn > mx) continue;
        if (domain == DOMAIN_GRAPHICS) {
            f.Core = true; f.CoreDelta = co + 12; f.CoreCur = cur; f.CoreMin = mn; f.CoreMax = mx;
        } else if (domain == DOMAIN_MEMORY) {
            f.Memory = true; f.MemDelta = co + 12; f.MemCur = cur; f.MemMin = mn; f.MemMax = mx;
        }
    }
    for (ULONG v = 0; v < nv; ++v) {
        const size_t vo = p0 + VOLTAGES_OFF + static_cast<size_t>(v) * VOLTAGE_SIZE;
        if (vo + VOLTAGE_SIZE > b.size()) break;
        const ULONG domain = U32(b, vo);
        const LONG cur = I32(b, vo + 12), mn = I32(b, vo + 16), mx = I32(b, vo + 20);
        if (domain == DOMAIN_CORE_VOLTAGE && mn <= mx && (mn != 0 || mx != 0)) {
            f.Nvvdd = true; f.VoltDelta = vo + 12; f.VoltCur = cur; f.VoltMin = mn; f.VoltMax = mx;
            break;
        }
    }
    return true;
}

static bool SetPstatesBuffer(NvSession& s, std::vector<unsigned char>& b, std::wstring& error, unsigned fields) {
    auto set = s.Fn(ID_PSTATES_SET);
    if (!set) { error = L"Pstates20 SET interface missing"; return false; }

    // NvAPI's SET path is intentionally built as a minimal V1 request rather
    // than replaying the entire GET/V2 status blob.  This mirrors the common
    // SetPstates20 contract: one P0 record, only the clock domains/voltage
    // delta that we intend to control, all reserved fields zero.
    PstatesFields f{};
    const ULONG np = std::min<ULONG>(U32(b, 8), static_cast<ULONG>(PSTATES_COUNT));
    const ULONG nc = std::min<ULONG>(U32(b, 12), static_cast<ULONG>(PSTATE_CLOCKS));
    const ULONG nv = std::min<ULONG>(U32(b, 16), 4u);
    size_t p0 = SIZE_MAX;
    for (ULONG p = 0; p < np; ++p) {
        size_t po = PSTATES_HEADER + static_cast<size_t>(p) * PSTATE_SIZE;
        if (po + PSTATE_SIZE <= b.size() && U32(b, po) == 0u) { p0 = po; break; }
    }
    if (p0 == SIZE_MAX) { error = L"Pstates20 SET: P0 record missing"; return false; }
    for (ULONG c = 0; c < nc; ++c) {
        size_t co = p0 + CLOCKS_OFF + static_cast<size_t>(c) * CLOCK_SIZE;
        if (co + CLOCK_SIZE > b.size()) break;
        ULONG d = U32(b, co);
        if (d == DOMAIN_GRAPHICS) { f.Core = true; f.CoreCur = I32(b, co + 12); }
        if (d == DOMAIN_MEMORY) { f.Memory = true; f.MemCur = I32(b, co + 12); }
    }
    for (ULONG v = 0; v < nv; ++v) {
        size_t vo = p0 + VOLTAGES_OFF + static_cast<size_t>(v) * VOLTAGE_SIZE;
        if (vo + VOLTAGE_SIZE > b.size()) break;
        if (U32(b, vo) == DOMAIN_CORE_VOLTAGE) { f.Nvvdd = true; f.VoltCur = I32(b, vo + 12); break; }
    }

    std::vector<unsigned char> setb(PSTATES_SET_V1_SIZE, 0);
    PutU32(setb, 0, PSTATES_SET_V1_VERSION);
    PutU32(setb, 8, 1); // one P-state: P0
    f.Core=f.Core && (fields&1);
    f.Memory=f.Memory && (fields&2);
    f.Nvvdd=f.Nvvdd && (fields&4);
    if(!fields || (f.Core?1u:0u)+(f.Memory?2u:0u)+(f.Nvvdd?4u:0u)!=fields){
        error=L"P0 domain missing";return false;
    }
    ULONG clockCount = 0;
    if (f.Core) {
        size_t co = PSTATES_HEADER + CLOCKS_OFF + static_cast<size_t>(clockCount++) * CLOCK_SIZE;
        PutU32(setb, co, DOMAIN_GRAPHICS); PutI32(setb, co + 12, f.CoreCur);
    }
    if (f.Memory) {
        size_t co = PSTATES_HEADER + CLOCKS_OFF + static_cast<size_t>(clockCount++) * CLOCK_SIZE;
        PutU32(setb, co, DOMAIN_MEMORY); PutI32(setb, co + 12, f.MemCur);
    }
    PutU32(setb, 12, clockCount);
    if (f.Nvvdd) {
        PutU32(setb, 16, 1);
        size_t vo = PSTATES_HEADER + VOLTAGES_OFF;
        PutU32(setb, vo, DOMAIN_CORE_VOLTAGE); PutI32(setb, vo + 12, f.VoltCur);
    }
    LONG rc = set(s.Gpu, setb.data());
    if (rc != NVAPI_OK) { error = L"Pstates20 SET failed rc=" + std::to_wstring(rc); return false; }
    return true;
}

static bool FindRepeatingDwordLayout(const std::vector<unsigned char>& b, ULONG marker, size_t& base, size_t& stride) {
    std::vector<size_t> hits;
    for (size_t off = 0x100; off + 4 <= b.size(); off += 4) if (U32(b, off) == marker) hits.push_back(off);
    // Prefer the audited Blackwell entry stride when it is visible in the
    // returned buffer. Resolve the *start* of a repeating run and require one
    // unique run; accepting the first incidental pair would not be fail-closed.
    std::vector<size_t> auditedRuns;
    for (size_t h : hits) {
        if (h >= 0x304 && U32(b, h - 0x304) == marker) continue; // not a run start
        size_t count = 1;
        for (size_t n = h + 0x304; n + 4 <= b.size(); n += 0x304) {
            if (U32(b, n) == marker) ++count; else break;
        }
        if (count >= 2) auditedRuns.push_back(h);
    }
    if (auditedRuns.size() == 1) { base = auditedRuns[0]; stride = 0x304; return true; }
    if (auditedRuns.size() > 1) return false;
    size_t bestCount = 0, bestBase = 0, bestStride = 0;
    for (size_t i = 0; i + 1 < hits.size(); ++i) {
        const size_t candidate = hits[i + 1] - hits[i];
        if (candidate < 0x40 || candidate > 0x1000) continue;
        size_t count = 0;
        for (size_t h : hits) if (h >= hits[i] && ((h - hits[i]) % candidate) == 0) ++count;
        if (count > bestCount) { bestCount = count; bestBase = hits[i]; bestStride = candidate; }
    }
    if (bestCount < 2) return false;
    base = bestBase; stride = bestStride; return true;
}

struct XbarFields { size_t Base = 0, Stride = 0; ULONG Index = 1; LONG FreqKHz = 0, MsvddUv = 0; };
static bool ReadXbar(NvSession& s, std::vector<unsigned char>& b, XbarFields& f, std::wstring& error) {
    auto get = s.Fn(ID_CLK_GET);
    auto set = s.Fn(ID_CLK_SET);
    if (!get || !set) { error = L"XBAR/MSVDD GET/SET interface missing"; return false; }
    b.assign(CLK_BUFSIZE, 0); PutU32(b, 0, CLK_VERSION); PutU32(b, CLK_SEED_OFFSET, CLK_MASK);
    LONG rc = get(s.Gpu, b.data());
    if (rc != NVAPI_OK) { error = L"ClockDomains GET failed rc=" + std::to_wstring(rc); return false; }
    if (U32(b, 0) != CLK_VERSION) { error = L"ClockDomains version mismatch"; return false; }
    size_t base = 0, stride = 0;
    if (!FindRepeatingDwordLayout(b, CLK_MARKER, base, stride)) { error = L"ClockDomains dynamic entry layout was not uniquely established"; return false; }
    // Field offsets were cross-validated in the audited Blackwell layout. Refuse
    // another record size rather than guessing where voltage/clock fields moved.
    if (stride != 0x304) { error = L"ClockDomains entry stride is not the audited 0x304 layout"; return false; }
    ULONG idx = 1; // NvAPI clock-domain enum: XBAR=1.
    std::vector<ULONG> nonzero;
    for (ULONG i = 0; i < 32; ++i) {
        size_t e = base + static_cast<size_t>(i) * stride;
        if (e + CLK_OFF_MSVDD + 4 > b.size()) break;
        if (I32(b, e + CLK_OFF_FREQ) != 0 || I32(b, e + CLK_OFF_MSVDD) != 0) nonzero.push_back(i);
    }
    if (nonzero.size() == 1) idx = nonzero[0];
    const size_t entry = base + static_cast<size_t>(idx) * stride;
    if (entry + CLK_OFF_MSVDD + 4 > b.size()) { error = L"XBAR entry lies outside ClockDomains control buffer"; return false; }
    if (U32(b, entry) != CLK_MARKER) { error = L"XBAR domain entry marker is not present at the resolved index"; return false; }
    f.Base = base; f.Stride = stride; f.Index = idx;
    f.FreqKHz = I32(b, entry + CLK_OFF_FREQ);
    f.MsvddUv = I32(b, entry + CLK_OFF_MSVDD);
    return true;
}

static bool MeasureXbar(NvSession& s, LONG& mhz) {
    auto fn = s.Fn(ID_CLK_MEASURE); if (!fn) return false;
    std::vector<unsigned char> b(12, 0); PutU32(b, 0, CLK_MEASURE_VERSION); PutU32(b, 4, XBAR_MEASURE_MASK);
    if (fn(s.Gpu, b.data()) != NVAPI_OK) return false;
    mhz = static_cast<LONG>(U32(b, 8) / 1000u); return true;
}

static bool SetXbarBuffer(NvSession& s, std::vector<unsigned char>& b, std::wstring& error) {
    auto set = s.Fn(ID_CLK_SET); if (!set) { error = L"ClockDomains SET interface missing"; return false; }
    LONG rc = set(s.Gpu, b.data());
    if (rc != NVAPI_OK) { error = L"ClockDomains SET failed rc=" + std::to_wstring(rc); return false; }
    return true;
}

struct PropFields { ULONG Raw = 0; size_t Offset = PROP_CONTROL_FALLBACK_RATIO; };
static bool ValidateAndReadProp(NvSession& s, std::vector<unsigned char>& ctrl, PropFields& f, std::wstring& error) {
    auto infoFn = s.Fn(ID_PROP_INFO), getFn = s.Fn(ID_PROP_GET), setFn = s.Fn(ID_PROP_SET);
    if (!infoFn || !getFn || !setFn) { error = L"GPC:XBAR propagation interfaces missing"; return false; }
    std::vector<unsigned char> info(PROP_BUFSIZE, 0); PutU32(info, 0, PROP_INFO_VERSION);
    if (infoFn(s.Gpu, info.data()) != NVAPI_OK || U32(info, 0) != PROP_INFO_VERSION) { error = L"Propagation GET_INFO validation failed"; return false; }
    unsigned relationCount = 0;
    for (size_t off = 0; off + 16 <= info.size(); off += 4) {
        if (U32(info, off) != 0u) continue;
        if (info[off + 4] != 0u || info[off + 5] != 1u || info[off + 6] != 1u) continue;
        if (U32(info, off + 8) != DEFAULT_RATIO_RAW) continue;
        ++relationCount;
    }
    if (relationCount != 1) { error = L"GPC->XBAR relationship was not resolved as exactly one semantic record"; return false; }
    ctrl.assign(PROP_BUFSIZE, 0); PutU32(ctrl, 0, PROP_CONTROL_VERSION); PutU32(ctrl, PROP_SEED_OFFSET, PROP_MASK);
    LONG rc = getFn(s.Gpu, ctrl.data());
    if (rc != NVAPI_OK || U32(ctrl, 0) != PROP_CONTROL_VERSION) { error = L"Propagation GET_CONTROL validation failed rc=" + std::to_wstring(rc); return false; }
    size_t off = PROP_CONTROL_FALLBACK_RATIO;
    ULONG raw = U32(ctrl, off);
    if (raw > 2u * 65536u) {
        size_t found = SIZE_MAX; unsigned count = 0;
        for (size_t p = 0; p + 4 <= ctrl.size(); p += 4) if (U32(ctrl, p) == DEFAULT_RATIO_RAW) { found = p; ++count; }
        if (count != 1) { error = L"Propagation ratio control field was not uniquely resolved"; return false; }
        off = found; raw = U32(ctrl, off);
    }
    if (raw > 2u * 65536u) { error = L"Propagation ratio readback is outside 0.0..2.0"; return false; }
    f.Raw = raw; f.Offset = off; return true;
}

static bool SetPropBuffer(NvSession& s, std::vector<unsigned char>& b, std::wstring& error) {
    auto fn = s.Fn(ID_PROP_SET); if (!fn) { error = L"Propagation SET interface missing"; return false; }
    LONG rc = fn(s.Gpu, b.data());
    if (rc != NVAPI_OK) { error = L"Propagation SET failed rc=" + std::to_wstring(rc); return false; }
    return true;
}

static ULONG RatioToRaw(double ratio) {
    if (std::fabs(ratio - 0.9) < 1e-8) return DEFAULT_RATIO_RAW;
    return static_cast<ULONG>(std::llround(ratio * 65536.0));
}

struct Baseline {
    bool Captured = false;
    unsigned fields=0;
    bool Pstates = false; LONG CoreKHz = 0, MemKHz = 0, NvvddUv = 0; bool NvvddPresent = false;
    bool Xbar = false; std::vector<unsigned char> XbarBuffer;
    bool Prop = false; std::vector<unsigned char> PropBuffer;
} g_baseline;

static void CaptureBaselineIfNeeded(NvSession& s, bool needPstates, bool needXbar, bool needProp) {
    // Capture each subsystem independently on its first mutation.  A user can
    // apply Core/Memory first and XBAR later in the same GUI session; a single
    // one-shot "Captured" flag would otherwise lose the later subsystem's
    // true pre-tuning state and make Reset incomplete.
    if (needPstates && !g_baseline.Pstates) {
        std::vector<unsigned char> b; PstatesFields f{}; std::wstring e;
        if (ReadPstates(s, b, f, e) && f.Core && f.Memory) {
            g_baseline.Pstates = true; g_baseline.CoreKHz = f.CoreCur; g_baseline.MemKHz = f.MemCur;
            g_baseline.NvvddPresent = f.Nvvdd; if (f.Nvvdd) g_baseline.NvvddUv = f.VoltCur;
        }
    }
    if (needXbar && !g_baseline.Xbar) {
        XbarFields f{}; std::wstring e; std::vector<unsigned char> b;
        if (ReadXbar(s, b, f, e)) { g_baseline.Xbar = true; g_baseline.XbarBuffer = b; }
    }
    if (needProp && !g_baseline.Prop) {
        PropFields f{}; std::wstring e; std::vector<unsigned char> b;
        if (ValidateAndReadProp(s, b, f, e)) { g_baseline.Prop = true; g_baseline.PropBuffer = b; }
    }
    g_baseline.Captured = g_baseline.Pstates || g_baseline.Xbar || g_baseline.Prop;
}

static bool RestoreBaselineWithSession(NvSession& s, std::wstring& error) {
    bool ok = true; std::wstring all;
    if (g_baseline.Prop && !g_baseline.PropBuffer.empty()) {
        std::wstring e; auto b = g_baseline.PropBuffer;
        if (!SetPropBuffer(s, b, e)) { ok = false; all += L"Propagation restore: " + e + L"; "; }
    }
    if (g_baseline.Xbar && !g_baseline.XbarBuffer.empty()) {
        std::wstring e; auto b = g_baseline.XbarBuffer;
        if (!SetXbarBuffer(s, b, e)) { ok = false; all += L"XBAR/MSVDD restore: " + e + L"; "; }
    }
    if (g_baseline.Pstates && g_baseline.fields) {
        std::vector<unsigned char> b; PstatesFields f{}; std::wstring e;
        if (ReadPstates(s, b, f, e)) {
            if (f.Core) PutI32(b, f.CoreDelta, g_baseline.CoreKHz);
            if (f.Memory) PutI32(b, f.MemDelta, g_baseline.MemKHz);
            if (f.Nvvdd && g_baseline.NvvddPresent) PutI32(b, f.VoltDelta, g_baseline.NvvddUv);
            PstatesFields verify{};const auto fields=g_baseline.fields;
            if (!SetPstatesBuffer(s,b,e,fields) || !ReadPstates(s,b,verify,e) ||
                ((fields&1) && (!verify.Core || verify.CoreCur!=g_baseline.CoreKHz)) ||
                ((fields&2) && (!verify.Memory || verify.MemCur!=g_baseline.MemKHz)) ||
                ((fields&4) && (!verify.Nvvdd || verify.VoltCur!=g_baseline.NvvddUv))) { ok = false; all += L"Pstates restore: " + e + L"; "; }
        } else { ok = false; all += L"Pstates restore GET: " + e + L"; "; }
    }
    if (!ok) error = all;
    else g_baseline = {};
    return ok;
}

static void ProbeExtraReadOnly(NvSession& s, NvapiTunerState& out) {
    std::vector<unsigned char> vfMask;
    if (auto infoFn = s.Fn(ID_VF_INFO)) {
        std::vector<unsigned char> b(VF_INFO_SIZE, 0); PutU32(b, 0, VF_INFO_VERSION);
        if (infoFn(s.Gpu, b.data()) == NVAPI_OK && U32(b, 0) == VF_INFO_VERSION) {
            out.VfInfoAvailable = true; out.VfInfoVersion = U32(b, 0);
            if (b.size() >= 36) vfMask.assign(b.begin() + 4, b.begin() + 36);
            out.Vf.InfoAvailable = true;
            out.Vf.InfoVersion = out.VfInfoVersion;
            ParseVfInfo(b, out.Vf);
        }
    }
    if (!vfMask.empty()) {
        if (auto ctrlFn = s.Fn(ID_VF_CONTROL_GET)) {
            std::vector<unsigned char> b(VF_CONTROL_SIZE, 0); PutU32(b, 0, VF_CONTROL_VERSION);
            std::memcpy(b.data() + 4, vfMask.data(), std::min<size_t>(vfMask.size(), 32));
            if (ctrlFn(s.Gpu, b.data()) == NVAPI_OK && U32(b, 0) == VF_CONTROL_VERSION) {
                out.VfControlReadable = true; out.VfControlVersion = U32(b, 0);
                /*
                    P1 evidence pass: read-only analysis of the buffer the probe
                    already fetched. Nothing is written back to the driver.
                */
                out.Vf.ControlReadable = true;
                out.Vf.ControlVersion = out.VfControlVersion;
                ParseVfCurve(b, out.Vf);
            }
        }
    }
    ULONG adcMask = 0;
    if (auto infoFn = s.Fn(ID_ADC_INFO)) {
        std::vector<unsigned char> b(ADC_INFO_SIZE, 0); PutU32(b, 0, ADC_INFO_VERSION);
        if (infoFn(s.Gpu, b.data()) == NVAPI_OK && U32(b, 0) == ADC_INFO_VERSION) {
            out.AdcInfoAvailable = true; adcMask = U32(b, 4); out.AdcDeviceMask = adcMask;
        }
    }
    if (adcMask != 0) {
        if (auto statusFn = s.Fn(ID_ADC_STATUS)) {
            std::vector<unsigned char> b(ADC_STATUS_SIZE, 0); PutU32(b, 0, ADC_STATUS_VERSION); PutU32(b, 4, adcMask);
            if (statusFn(s.Gpu, b.data()) == NVAPI_OK && U32(b, 0) == ADC_STATUS_VERSION) out.AdcStatusAvailable = true;
        }
    }
}
static bool ProbeWithSession(NvSession& s, NvapiTunerState& out, bool allowMsvdd) {
    out.NvapiReady = true;
    std::wstring pe;
    std::vector<unsigned char> pb; PstatesFields pf{};
    if (ReadPstates(s, pb, pf, pe)) {
        if (pf.Core) { out.CoreMHz = {true, KHzToMHz(pf.CoreCur), KHzToMHz(pf.CoreMin), KHzToMHz(pf.CoreMax)}; }
        if (pf.Memory) { out.MemoryMHz = {true, KHzToMHz(pf.MemCur), KHzToMHz(pf.MemMin), KHzToMHz(pf.MemMax)}; }
        if (pf.Nvvdd) { out.NvvddMv = {true, UvToMv(pf.VoltCur), UvToMv(pf.VoltMin), UvToMv(pf.VoltMax)}; }
    } else out.Error += pe + L"; ";

    std::vector<unsigned char> xb; XbarFields xf{}; std::wstring xe;
    if (ReadXbar(s, xb, xf, xe)) {
        out.XbarWritable = true; out.XbarMHz = KHzToMHz(xf.FreqKHz); out.XbarEntryBase = static_cast<ULONG>(xf.Base);
        out.XbarEntryStride = static_cast<ULONG>(xf.Stride); out.XbarDomainIndex = xf.Index;
        out.MsvddWritable = allowMsvdd; out.MsvddMv = UvToMv(xf.MsvddUv);
        LONG physical = 0; if (MeasureXbar(s, physical)) out.XbarPhysicalMHz = physical;
    } else out.Error += xe + L"; ";

    ProbeClockBuffers(s, xb, pb, out);

    std::vector<unsigned char> rb; PropFields rf{}; std::wstring re;
    if (ValidateAndReadProp(s, rb, rf, re)) {
        out.RatioWritable = true; out.GpcXbarRatioRaw = rf.Raw; out.GpcXbarRatio = rf.Raw / 65536.0;
    } else out.Error += re + L"; ";
    ProbeExtraReadOnly(s, out);
    return out.CoreMHz.Supported || out.MemoryMHz.Supported || out.XbarWritable || out.RatioWritable || out.VfInfoAvailable || out.AdcInfoAvailable;
}
}

bool ProbeNvapiTuner(NvapiTunerState& out, bool allowMsvdd) {
    out = {};
    NvSession s; std::wstring e;
    if (!s.Open(e)) { out.Error = e; return false; }
    return ProbeWithSession(s, out, allowMsvdd);
}

bool ApplyNvapiTuning(const NvapiTuneRequest& request, bool allowMsvdd,
    NvapiTunerState& post, std::wstring& error) {
    error.clear(); post = {};
    NvSession s; if (!s.Open(error)) return false;

    const bool needP = request.SetCore || request.SetMemory || request.SetNvvdd;
    const bool needX = request.SetXbar || request.SetMsvdd;
    const bool needR = request.SetRatio;
    bool attempted=false;
    const Baseline prior=g_baseline;
    CaptureBaselineIfNeeded(s, needP, needX, needR);
    if ((needP && !g_baseline.Pstates) || (needX && !g_baseline.Xbar) ||
        (needR && !g_baseline.Prop) || (request.SetNvvdd && !g_baseline.NvvddPresent)) {
        g_baseline=prior;
        error=L"Missing recovery snapshot. No changes applied.";
        return false;
    }

    if (needP) {
        std::vector<unsigned char> b; PstatesFields f{};
        if (!ReadPstates(s, b, f, error)) goto fail;
        if (request.SetCore) {
            if (!f.Core) { error = L"Core offset is not exposed by Pstates20"; goto fail; }
            const LONG khz = MHzToKHz(request.CoreMHz);
            if (khz < f.CoreMin || khz > f.CoreMax) { error = L"Core offset is outside the driver-reported range"; goto fail; }
            PutI32(b, f.CoreDelta, khz);
        }
        if (request.SetMemory) {
            if (!f.Memory) { error = L"Memory offset is not exposed by Pstates20"; goto fail; }
            const LONG khz = MHzToKHz(request.MemoryMHz);
            if (khz < f.MemMin || khz > f.MemMax) { error = L"Memory offset is outside the driver-reported range"; goto fail; }
            PutI32(b, f.MemDelta, khz);
        }
        if (request.SetNvvdd) {
            if (!f.Nvvdd) { error = L"NVVDD offset/range is not exposed by Pstates20 on this GPU/driver"; goto fail; }
            const LONG uv = MvToUv(request.NvvddMv);
            if (uv < f.VoltMin || uv > f.VoltMax) { error = L"NVVDD offset is outside the driver-reported range"; goto fail; }
            PutI32(b, f.VoltDelta, uv);
        }
        const unsigned fields=(request.SetCore?1u:0u)|(request.SetMemory?2u:0u)|(request.SetNvvdd?4u:0u);
        if(!(g_baseline.fields&1))g_baseline.CoreKHz=f.CoreCur;
        if(!(g_baseline.fields&2))g_baseline.MemKHz=f.MemCur;
        if(!(g_baseline.fields&4))g_baseline.NvvddUv=f.VoltCur;
        g_baseline.fields|=fields;attempted=true;
        if (!SetPstatesBuffer(s, b, error,fields)) goto fail;
        std::vector<unsigned char> rb; PstatesFields rf{}; std::wstring rerr;
        if (!ReadPstates(s, rb, rf, rerr)) { error = L"Pstates readback failed: " + rerr; goto fail; }
        if (request.SetCore && (!rf.Core || rf.CoreCur != MHzToKHz(request.CoreMHz))) { error = L"Core offset readback mismatch"; goto fail; }
        if (request.SetMemory && (!rf.Memory || rf.MemCur != MHzToKHz(request.MemoryMHz))) { error = L"Memory offset readback mismatch"; goto fail; }
        if (request.SetNvvdd && (!rf.Nvvdd || rf.VoltCur != MvToUv(request.NvvddMv))) { error = L"NVVDD offset readback mismatch"; goto fail; }
    }

    if (needX) {
        std::vector<unsigned char> b; XbarFields f{};
        if (!ReadXbar(s, b, f, error)) goto fail;
        const size_t entry = f.Base + static_cast<size_t>(f.Index) * f.Stride;
        if (request.SetXbar) {
            if (request.XbarMHz < -1000 || request.XbarMHz > 1000) { error = L"XBAR offset outside absolute -1000..+1000 MHz bound"; goto fail; }
            PutI32(b, entry + CLK_OFF_FREQ, MHzToKHz(request.XbarMHz));
        }
        if (request.SetMsvdd) {
            if (!allowMsvdd) { error = L"Separate MSVDD control is not enabled for this GPU profile"; goto fail; }
            if (request.MsvddMv < -100 || request.MsvddMv > 100) { error = L"MSVDD offset outside absolute -100..+100 mV bound"; goto fail; }
            PutI32(b, entry + CLK_OFF_MSVDD, MvToUv(request.MsvddMv));
        }
        attempted=true;
        if (!SetXbarBuffer(s, b, error)) goto fail;
        std::vector<unsigned char> rb; XbarFields rf{}; std::wstring rerr;
        if (!ReadXbar(s, rb, rf, rerr)) { error = L"XBAR/MSVDD readback failed: " + rerr; goto fail; }
        if (request.SetXbar && rf.FreqKHz != MHzToKHz(request.XbarMHz)) { error = L"XBAR offset readback mismatch"; goto fail; }
        if (request.SetMsvdd && rf.MsvddUv != MvToUv(request.MsvddMv)) { error = L"MSVDD offset readback mismatch"; goto fail; }
    }

    if (needR) {
        if (!std::isfinite(request.GpcXbarRatio) || request.GpcXbarRatio < 0.0 || request.GpcXbarRatio > 2.0) { error = L"GPC:XBAR ratio must be within 0.0..2.0"; goto fail; }
        std::vector<unsigned char> b; PropFields f{};
        if (!ValidateAndReadProp(s, b, f, error)) goto fail;
        const ULONG raw = RatioToRaw(request.GpcXbarRatio);
        PutU32(b, f.Offset, raw);
        attempted=true;
        if (!SetPropBuffer(s, b, error)) goto fail;
        std::vector<unsigned char> rb; PropFields rf{}; std::wstring rerr;
        if (!ValidateAndReadProp(s, rb, rf, rerr)) { error = L"GPC:XBAR ratio readback failed: " + rerr; goto fail; }
        if (rf.Raw != raw) { error = L"GPC:XBAR ratio readback mismatch"; goto fail; }
    }

    ProbeWithSession(s, post, allowMsvdd);
    return true;

fail:
    {
        if(!attempted){g_baseline=prior;ProbeWithSession(s,post,allowMsvdd);return false;}
        std::wstring original = error, rollback;
        if (!RestoreBaselineWithSession(s, rollback) && !rollback.empty()) error = original + L" | rollback: " + rollback;
        else error = original;
        ProbeWithSession(s, post, allowMsvdd);
        return false;
    }
}

bool ResetNvapiTuning(bool allowMsvdd, NvapiTunerState& post, std::wstring& error) {
    error.clear(); post = {};
    NvSession s; if (!s.Open(error)) return false;
    if (g_baseline.Captured && !RestoreBaselineWithSession(s, error)) { ProbeWithSession(s, post, allowMsvdd); return false; }
    ProbeWithSession(s, post, allowMsvdd);
    return true;
}

std::wstring FormatNvapiTuner(const NvapiTunerState& s) {
    std::wstringstream ss;
    ss << L"\r\n=== Unified RTX OC / telemetry ===\r\n";
    if (!s.NvapiReady) { ss << L"NvAPI tuner: unavailable"; if (!s.Error.empty()) ss << L" — " << s.Error; ss << L"\r\n"; return ss.str(); }
    auto range = [&](const wchar_t* name, const NvapiTuneRange& r, const wchar_t* unit) {
        ss << name << L": ";
        if (!r.Supported) ss << L"N/A\r\n";
        else ss << r.Current << unit << L"  range " << r.Min << L".." << r.Max << unit << L"\r\n";
    };
    range(L"Core offset", s.CoreMHz, L" MHz");
    range(L"Memory offset", s.MemoryMHz, L" MHz");
    range(L"NVVDD offset", s.NvvddMv, L" mV");
    ss << L"XBAR offset: " << (s.XbarWritable ? std::to_wstring(s.XbarMHz) + L" MHz" : L"N/A")
       << L" | physical: " << (s.XbarPhysicalMHz ? std::to_wstring(s.XbarPhysicalMHz) + L" MHz" : L"N/A") << L"\r\n";
    ss << L"MSVDD request offset: " << (s.MsvddWritable ? std::to_wstring(s.MsvddMv) + L" mV" : L"N/A") << L"\r\n";
    ss << L"GPC:XBAR ratio: ";
    if (s.RatioWritable) ss << std::fixed << std::setprecision(4) << s.GpcXbarRatio << L" (raw 0x" << std::hex << std::uppercase << s.GpcXbarRatioRaw << std::dec << L")\r\n";
    else ss << L"N/A\r\n";
    ss << L"V/F information: " << (s.VfInfoAvailable ? L"AVAILABLE" : L"N/A")
       << L" | control readback: " << (s.VfControlReadable ? L"AVAILABLE" : L"N/A") << L"\r\n";
    ss << L"ADC/rail information: " << (s.AdcInfoAvailable ? L"AVAILABLE" : L"N/A")
       << L" | status: " << (s.AdcStatusAvailable ? L"AVAILABLE" : L"N/A") << L"\r\n";
    if (!s.Error.empty()) ss << L"Probe notes: " << s.Error << L"\r\n";
    ss << FormatVfCurve(s.Vf);
    if (!s.ClockProfile.empty())
        ss << L"\r\n=== Clock buffers (read-only P1b) ===" << s.ClockProfile;
    return ss.str();
}

std::wstring FormatVfCurve(const NvapiVfCurve& c) {
    std::wstringstream ss;
    ss << L"\r\n=== V/F curve (read-only P1) ===\r\n";
    if (!c.InfoAvailable) {
        ss << L"V/F info: UNAVAILABLE";
        if (!c.Error.empty()) ss << L" - " << c.Error;
        ss << L"\r\n";
        return ss.str();
    }
    ss << L"info version 0x" << std::hex << std::uppercase << c.InfoVersion << std::dec
       << L" | point mask bits: " << c.MaskBits << L" / 256\r\n";
    if (!c.ControlReadable) {
        ss << L"control GET: NOT READABLE";
        if (!c.Error.empty()) ss << L" - " << c.Error;
        ss << L"\r\n";
        return ss.str();
    }
    ss << L"control version 0x" << std::hex << std::uppercase << c.ControlVersion << std::dec
       << L" | buffer " << c.ControlBytes << L" bytes\r\n"
       << L"header: " << c.HeaderHex << L"\r\n";
    if (c.Error.empty()) {
        ss << L"non-zero dwords: " << c.NonZeroCount
           << L" | span +" << c.FirstNonZero << L"..+" << c.LastNonZero
           << L" | value range " << c.MinValue << L".." << c.MaxValue
           << L" | kHz-like " << c.KHzLike << L"\r\n"
           << L"packed (index<<16)|freq: " << c.PlausiblePairs << L" (rejected)\r\n"
           << L"detected slot stride: " << c.DominantDeltaDwords << L" dwords ("
           << (c.DominantDeltaDwords * 4) << L" bytes), hits=" << c.DominantDeltaHits
           << L", slots=" << c.SlotCount << L"\r\n";
        if (!c.FieldStats.empty()) ss << L"per-field: " << c.FieldStats << L"\r\n";
        if (!c.SlotSamples.empty()) ss << L"slots:\r\n" << c.SlotSamples << L"\r\n";
        if (!c.CurveValues.empty())
            ss << L"curve values by slot index (" << c.CurveCount << L" entries):\r\n"
               << c.CurveValues << L"\r\n";
        if (!c.PayloadDump.empty()) ss << L"payload:\r\n" << c.PayloadDump << L"\r\n";
    }
    if (c.InfoBytes) {
        ss << L"info buffer " << c.InfoBytes << L" bytes | span +" << c.InfoFirstNonZero
           << L"..+" << c.InfoLastNonZero << L" | values " << c.InfoMin << L".." << c.InfoMax
           << L" | distinct " << c.InfoDistinct << L"\r\n";
        if (!c.InfoDump.empty()) ss << L"info payload:\r\n" << c.InfoDump << L"\r\n";
    } else {
        ss << L"info buffer: not profiled\r\n";
    }
    return ss.str();
}


// Wire layout verified on 621.47. Mask bits extend beyond the graphics domain.
// Preserve every byte except the signed kHz field of enabled graphics points.
#include "curve.h"
namespace Curve {
using Bytes=std::vector<unsigned char>;
static constexpr size_t first=68, stride=36, signedOffset=20;
static bool snapshot(NvSession& s,Table& t){
    t={};
    auto info=s.Fn(ID_VF_INFO), status=s.Fn(0x21537ad4), control=s.Fn(ID_VF_CONTROL_GET);
    if(!info || !status || !control)return false;
    Bytes m(VF_INFO_SIZE), v(7208), b(VF_CONTROL_SIZE);
    PutU32(m,0,VF_INFO_VERSION);
    if(info(s.Gpu,m.data()) || U32(m,0)!=VF_INFO_VERSION)return false;
    PutU32(v,0,0x11c28);
    PutU32(b,0,VF_CONTROL_VERSION);
    memcpy(v.data()+4,m.data()+4,32);memcpy(b.data()+4,m.data()+4,32);
    if(status(s.Gpu,v.data()) || control(s.Gpu,b.data()) ||
       U32(v,0)!=0x11c28 || U32(b,0)!=VF_CONTROL_VERSION ||
       memcmp(v.data()+4,m.data()+4,32) || memcmp(b.data()+4,m.data()+4,32))return false;
    Table result;
    Bytes pb;PstatesFields pf{};std::wstring e;
    if(!ReadPstates(s,pb,pf,e) || !pf.Core || pf.CoreMin>=pf.CoreMax)return false;
    result.low=(std::max)(-1000000L,pf.CoreMin);
    result.high=(std::min)(1000000L,pf.CoreMax);
    int previous=0;
    for(size_t i=0;i<255;++i){
        size_t a=first+24*i,x=first+28*i,y=first+stride*i;
        if(!(m[4+i/8]&(1u<<(i%8))))break;
        if(U32(m,a)!=U32(v,x) || U32(v,x)!=U32(b,y))return false;
        if(U32(m,a)!=0 || m[a+4]!=1)break;
        const int uv=I32(v,x+8),khz=I32(v,x+4),offset=I32(b,y+signedOffset);
        if(uv<300000 || uv>1600000 || uv<=previous || khz<0 || khz>5000000 || !result.valid(offset))return false;
        result.points.push_back({uv,khz,offset});previous=uv;
    }
    if(result.points.size()<8)return false;
    // Only enable this exact observed graphics / memory boundary.
    result.editable=result.points.size()==127 && result.grouped() &&
        result.group(0).end==1 && result.group(126).first==125 && (m[19]&0x80) &&
        U32(m,first+127*24)==1 && U32(v,first+127*28)==1 && U32(b,first+127*36)==1 &&
        result.points.front().uv==450000 && previous==1240000 && s.Fn(ID_VF_SET)!=nullptr;
    result.control=std::move(b);t=std::move(result);return true;
}
bool read(Table& t){
    t={};NvSession s;std::wstring e;
    return s.Open(e) && snapshot(s,t);
}
bool nativePending(){return g_baseline.Captured;}
bool conflicts(){return g_baseline.Prop || g_baseline.Xbar || (g_baseline.fields & ~2u)!=0;}
bool nonUniform(bool rejectUnknown){
    Table t;if(!read(t))return rejectUnknown;
    return std::any_of(t.points.begin(),t.points.end(),[&](Point p){return p.delta!=t.points.front().delta;});
}
static Bytes encode(const Table& t,const std::vector<int>& next){
    auto b=t.control;
    for(size_t i=0;i<next.size();++i)PutI32(b,first+i*stride+signedOffset,next[i]);
    return b;
}
bool apply(const Table& expected,const std::vector<int>& draft,std::wstring& error,Table& result){
    result={};
    NvSession s;Table before,after;
    if(!expected.editable || !expected.accepts(draft) || conflicts() ||
       !s.Open(error) || !snapshot(s,before) || !before.editable ||
       !expected.sameShape(before) || before.control!=expected.control || !before.accepts(draft)){
        error=L"Curve or device changed. Refresh before applying.";return false;
    }
    const auto desired=encode(before,draft);
    if(desired==before.control){result=before;return true;}
    auto payload=desired;
    auto set=s.Fn(ID_VF_SET);
    if(!set){error=L"SET unavailable";return false;}
    const auto rc=set(s.Gpu,payload.data());
    if(snapshot(s,after) && after.editable && before.sameShape(after)){
        if(!rc && after.control==desired){result=std::move(after);return true;}
        if(after.control==before.control){error=L"Not applied. Previous curve verified.";return false;}
        // A partial SET may be undone only when no unrelated bytes changed.
        auto observed=after.offsets();
        bool owned=after.control==encode(before,observed);
        for(size_t i=0;i<observed.size();++i)
            if(observed[i]!=before.points[i].delta && observed[i]!=draft[i])owned=false;
        Table check;
        if(owned && snapshot(s,check) && check.editable && check.control==after.control && before.sameShape(check)){
            auto restore=before.control;
            set(s.Gpu,restore.data());
            if(snapshot(s,check) && before.sameShape(check) && check.control==before.control){
                error=L"Readback failed. Restored the previous curve.";return false;
            }
        }
    }
    result=before;result.control=desired; // Reconcile only an exact snapshot on reload.
    error=L"Curve unverified. Stop load and inspect GPU settings. rc="+std::to_wstring(rc);
    return false;
}
}
