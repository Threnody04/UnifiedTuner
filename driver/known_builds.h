#pragma once
/* One row per NVIDIA PE identity. Maintained by adapt-nvidia-driver.ps1. */
static const NVPWR_KNOWN_BUILD g_KnownBuilds[] = {
    { 0x6A9B4070u, 0x06D3E000u, L"616.92" }, /* original audited reference */
    { 0x6AAC7D90u, 0x06D45000u, L"617.14" }, /* offsets re-verified by signature */
    { 0x6ABD8060u, 0x06D45000u, L"617.42" }, /* auto-adapted by adapt-nvidia-driver.ps1 */
    { 0x6AE56D2Fu, 0x06D48000u, L"617.78" }, /* auto-adapted by adapt-nvidia-driver.ps1 */
    { 0x6B0A9697u, 0x0621F000u, L"621.47" } /* auto-adapted by adapt-nvidia-driver.ps1 */
};
