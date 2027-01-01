#pragma once

// Single source of truth for the private NVIDIA NvAPI interfaces used by the
// power/overclock tuner.  Both the read-only capability probe (nvapi_probe.cpp)
// and the writer (nvapi_tuner.cpp) include this header so their interface IDs,
// versions, buffer sizes, seed masks and structural offsets cannot drift apart
// again.
//
// This header is deliberately free of <Windows.h>: it only uses plain integer
// types (unsigned long / std::size_t) so it can be included from anywhere.

#include <cstddef>

namespace nvapi_ids {

// nvapi_QueryInterface entry points shared by every caller.
constexpr unsigned long NVAPI_INITIALIZE = 0x0150E828ul;
constexpr unsigned long NVAPI_ENUM_PHYSICAL_GPUS = 0xE5AC921Ful;
constexpr unsigned long NVAPI_UNLOAD = 0xD22BDD7Eul;
constexpr long NVAPI_OK = 0;

// Pstates20: core / memory / NVVDD offsets (GET status, SET V1 request).
constexpr unsigned long ID_PSTATES_GET = 0x6FF81213ul;
constexpr unsigned long ID_PSTATES_SET = 0x0F4DAE6Bul;
constexpr unsigned long PSTATES_VERSION = 0x00021CF8ul;
constexpr std::size_t PSTATES_SIZE = 7416;
constexpr unsigned long PSTATES_SET_V1_VERSION = 0x00011C94ul;
constexpr std::size_t PSTATES_SET_V1_SIZE = 7316;
constexpr std::size_t PSTATES_HEADER = 20;
constexpr std::size_t PSTATES_COUNT = 16;
constexpr std::size_t PSTATE_SIZE = 456;
constexpr std::size_t PSTATE_CLOCKS = 8;
constexpr std::size_t CLOCK_SIZE = 44;
constexpr std::size_t CLOCKS_OFF = 8;
constexpr std::size_t VOLTAGES_OFF = 8 + PSTATE_CLOCKS * CLOCK_SIZE;
constexpr std::size_t VOLTAGE_SIZE = 24;
constexpr unsigned long DOMAIN_GRAPHICS = 0;
constexpr unsigned long DOMAIN_MEMORY = 4;
constexpr unsigned long DOMAIN_CORE_VOLTAGE = 0;

// ClockDomains: XBAR / MSVDD control (info, GET status, SET request, measure).
constexpr unsigned long ID_CLK_INFO = 0x57B5A5DFul;
constexpr unsigned long CLK_INFO_VERSION = 0x000486ACul;
constexpr std::size_t CLK_INFO_SIZE = 34476;
constexpr unsigned long ID_CLK_GET = 0xF58938F5ul;
constexpr unsigned long ID_CLK_SET = 0xD14B69CFul;
constexpr unsigned long CLK_VERSION = 0x000261A4ul;
constexpr std::size_t CLK_BUFSIZE = 0x13000;
constexpr unsigned long CLK_MASK = 0xFFul;
constexpr std::size_t CLK_SEED_OFFSET = 8;
constexpr unsigned long CLK_MARKER = 0x0Ful;
constexpr std::size_t CLK_OFF_FREQ = 0x114;
constexpr std::size_t CLK_OFF_MSVDD = 0x11C;
constexpr unsigned long ID_CLK_MEASURE = 0x527FC458ul;
constexpr unsigned long CLK_MEASURE_VERSION = 0x0001000Cul;
constexpr unsigned long XBAR_MEASURE_MASK = 0x2ul;

// GPC:XBAR propagation control (info, GET status, SET request).
constexpr unsigned long ID_PROP_INFO = 0xE826E4F0ul;
constexpr unsigned long ID_PROP_GET = 0xCBFF71D0ul;
constexpr unsigned long ID_PROP_SET = 0xEF3D20EAul;
constexpr unsigned long PROP_INFO_VERSION = 0x00015798ul;
constexpr std::size_t PROP_INFO_SIZE = 24576;
constexpr unsigned long PROP_CONTROL_VERSION = 0x0001075Cul;
constexpr std::size_t PROP_BUFSIZE = 0x20000;
constexpr unsigned long PROP_MASK = 0xFFul;
constexpr std::size_t PROP_SEED_OFFSET = 4;
constexpr std::size_t PROP_CONTROL_FALLBACK_RATIO = 0x68; // base 0x64 + ratio +0x04
constexpr unsigned long DEFAULT_RATIO_RAW = 0xE660ul;

// V/F points (info, control GET, control SET).
constexpr unsigned long ID_VF_INFO = 0x507B4B59ul;
constexpr unsigned long ID_VF_CONTROL_GET = 0x23F1B133ul;
constexpr unsigned long ID_VF_SET = 0x0733E009ul;
constexpr unsigned long VF_INFO_VERSION = 0x0001182Cul;
constexpr unsigned long VF_CONTROL_VERSION = 0x00012420ul;
constexpr std::size_t VF_INFO_SIZE = 6188;
constexpr std::size_t VF_CONTROL_SIZE = 9248;

// ADC / rail telemetry (info, status).
constexpr unsigned long ID_ADC_INFO = 0x68789E2Aul;
constexpr unsigned long ID_ADC_STATUS = 0x43D9B26Aul;
constexpr unsigned long ADC_INFO_VERSION = 0x000209F0ul;
constexpr unsigned long ADC_STATUS_VERSION = 0x000109C8ul;
constexpr std::size_t ADC_INFO_SIZE = 2544;
constexpr std::size_t ADC_STATUS_SIZE = 2504;

} // namespace nvapi_ids