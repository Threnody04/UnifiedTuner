# Unified Tuner 4.6.3

**Windows x64 · NVIDIA RTX Laptop GPU · 图形界面与命令行工具**

查看 GPU 执行上限、实际功耗和限频原因，在经过适配的设备上管理功耗。程序默认启动用户态界面。启动时不会申请新的功耗目标，也不会启动 Nvpwr 或 XMG 服务。

按 Ctrl + 3 进入「实时监控」，切换功耗、温度、频率、利用率、全部读数或配置快照。按 Ctrl + 5 进入「系统诊断」，再点「CPU 调节」。HP 8E9A F.06 / 290HX Plus 可选「SDK 直连」。PL1、PL2 和核心 IccMax 由本机 Intel XTU 10.0.1.248 提供，PL4 为单独的 HP 实验请求。只读已验证，实际写入与恢复待验证。也可以继续使用 OMEN 大师模式联动。请停用 4.6.0 的 CPU 写入与默认请求。详见 [CPU 调节](docs/TUNING.zh-CN.md#cpu-调节)。

[调节与曲线](docs/TUNING.zh-CN.md) · [使用指南](docs/START-4.0.zh-CN.md) · [构建](docs/BUILD.zh-CN.md) · [显卡适配](docs/GPU-ADAPTATION.zh-CN.md) · [惠普适配](docs/HP-PCF-ADAPTATION.zh-CN.md) · [架构](docs/PCF-PORTING.zh-CN.md) · [版本记录](CHANGELOG.md)

## 下载和运行

1. 在仓库的 **Releases** 中下载 `UnifiedTuner-v4.6.3-windows-x64.zip` 和 `SHA256SUMS.txt`。下载后用下方命令核对文件哈希。
2. 将压缩包完整解压至可写目录，启动 `UnifiedTuner.exe`。程序会请求管理员权限。默认用户态无需安装自制驱动、导入测试证书或改变安全启动设置。
3. 先查看驱动 MAX、执行上限和实时耗电。确认设备、供电及恢复条件后再决定是否应用。最小化会保留本程序持有的 PCF 会话，退出时尝试释放并核验基线。

```powershell
Get-FileHash .\UnifiedTuner-v4.6.3-windows-x64.zip -Algorithm SHA256
```

> **实验性功能**　提高功耗可能引起不稳定或硬件损伤。申请上限、执行上限和实际耗电是三个不同的读数。请勿将 250 W 视为稳定运行承诺。系统或驱动失去响应时，软件无法保证恢复。

## 适用范围

| 功能 | 当前条件 |
|---|---|
| 用户态监控与 NVML | 多块 NVIDIA GPU 时先选卡。瓦数调节还需要可读的请求值、可用的设置接口和有效范围 |
| HP 固件档位 | HP 8E9A、RTX 5090 Laptop 及可用的 HP WMI 档位。由固件分配功耗 |
| 自定义功耗 PCF | HP 8E9A、RTX 5090 Laptop、621.47，受当前驱动范围和平台策略约束。PCF 最低 145 W，175 W 用于恢复 |
| 旧版驱动模式 | 独立的可选功能。一个测试签名驱动内含 616.92、617.14、617.42、617.78、621.47 的版本记录。还需匹配 GPU 和实时布局 |

PCF 和 NVML 提供 5–250 W 输入、1 W 滑块和 0.1 W 微调。四个快捷档根据本机默认功耗和当前可用范围生成。新建 PCF 会话和退出恢复时严格核对 175 W。首次确认后，上限在有效范围内持续下调时保留监测，不重复申请。硬件异常仍会触发释放。详见[保护条件](docs/PCF-PORTING.zh-CN.md)。

整机目标 TPP 仅用于已适配 8E9A 的实验性调节。滑条范围为 315–375 W。从原厂基线启动，在交流轻载下申请 316–375 W。可以单独调节 TPP 或同时申请驱动允许的 GPU 目标。可以同时提交频率修改，也可以在会话稳定后单独调整频率。软件温度回退设为 0 时关闭，驱动热限频事件仍触发释放。351–375 W 未经实机验证。详情见[操作步骤与限制](docs/START-4.0.zh-CN.md)。

## 页面与操作

用 Ctrl + 1–5 切换「功耗」「频率偏移」「实时监控」「方案管理」「系统诊断」。黄点提示有草稿，窗口底部汇总待应用内容。

1. 在「功耗」选档位，或用滑块、输入框、±0.1 W 微调。同一页可设置定时和温度回退。
2. 在「频率偏移」输入核心和显存偏移。需要逐点调整时，开启 GPU 曲线并点「编辑 GPU 曲线」。此时核心和高级偏移锁定，显存仍可编辑。
3. 在弹窗中调整电压点，可联动四点或向右拉平。「保存」更新主窗口草稿。「取消」、Esc 或关闭弹窗会放弃这次编辑。
4. 点击右上角「应用全部」，核对清单后确认。程序依次核验曲线、偏移和功耗。中途失败时，前面已经写入的项目可能保留。

已有稳定 PCF 会话时可在轻载下单独应用频率或曲线。切换目标前请先恢复默认，等待核验成功，再载入方案或输入新目标。

「恢复默认」只在功耗页，单击立即执行，无需再点「应用全部」。PCF 会释放本程序的请求并核验机型基线，本机为 175 W。NVML 优先使用当前显卡可写的驱动默认值，无法确认时只尝试恢复本次会话的初始值。HP 档位恢复到本次会话开始前的状态。缺少可靠目标时不猜测瓦数。频率偏移、曲线和已保存方案保持不变。

「方案管理」的五个槽位兼容旧数据。运行中的 PCF 会话无需恢复 175 W 即可保存或载入草稿，现有功耗和回退条件继续生效。详见[平台功耗采样](docs/8E9A-TPP.zh-CN.md)。实时监控支持 CSV、桌面悬浮窗和可选 RTSS 接口。旧版驱动及重启显卡入口位于系统诊断。

![功耗和整机目标草稿，尚未应用](docs/ui-power-4.4.1.png)

![开启 GPU 曲线后锁定核心偏移](docs/ui-offsets-4.3.png)

![GPU 曲线弹窗](docs/ui-curve-4.3.png)

![运行中管理方案，示例会话与方案使用模拟数据](docs/ui-profiles-4.4.1.png)

*监控数据来自实机只读采样。方案管理截图使用模拟会话和内存方案。频率含现有自定义偏移，程序没有在这次采样中应用新的超频或功耗设置。初始写入支持范围与实验限制见[调节指南](docs/TUNING.zh-CN.md)。*

## 开发与反馈

源码需要 Windows、MSVC x64、ATL 和 Windows SDK。只构建用户态程序可执行下列命令。统一构建另需 WDK，详见[构建说明](docs/BUILD.zh-CN.md)。

```powershell
.\build.ps1 -UserModeOnly
```

- [原机评估与已知限制](PROGRESS.zh-CN.md)记录已观察到的结果和未覆盖的情况。
- `tools/collect-pcf-baseline.ps1` 和 `tools/observe-gpu-power.ps1` 用于只读采集。报告问题前请移除机器名、UUID、实例 ID、个人路径和无关日志，勿直接上传调试包。
- `tools/` 与 `tests/` 中的硬件试验脚本包含原机假设，部分会修改系统状态。它们不属于首次运行步骤。原机绑定数据和固件不随源码发布。
- [参考项目及分发范围](THIRD_PARTY.md) · [历史文档](docs/history/)

---

## English overview and legacy technical reference

The GUI starts in user mode. It queries NVIDIA NVML and, on HP 8E9A with an RTX 5090 Laptop, HP BIOS WMI.
This mode leaves Secure Boot and test signing unchanged and does not start the Nvpwr or XMG service.
On HP 8E9A with a 5090 Laptop and driver 621.47, the PCF view offers 150–250 W with 0.1 W input, 1 W slider steps and 175/200/225/250 W presets. Apply is limited by the live driver maximum. It checks PCF, F7 and the enforced limit, then uses a separate process to request recovery to 175 W on exit or faults. Recovery needs a responsive OS and driver. Reapply is manual.
NVML requests require a readable initial request. HP profiles carry no fixed watt guarantee.
The CLI and the following kernel power tables apply to the optional legacy driver mode.

One UI/source tree combining the power-control work, the coherent XMG-style high-power
contract, RTX clock/rail tuning, telemetry, recovery and the DPI/Unicode UI work.

[中文编译和版本适配指南](docs/BUILD.zh-CN.md) · [中文快捷指南](QUICKSTART.zh-CN.md) · [NVIDIA build table](driver/known_builds.h)

[HP OMEN MAX 16 功耗调查与只读采样](docs/OMEN-POWER-RESEARCH.zh-CN.md)

The current driver embeds all registered NVIDIA identities in one binary. Historical notes and old audit reports are in [docs/history](docs/history/).

## GPU profiles / power windows

| GPU | OEM baseline gate | Power menu |
|---|---|---|
| RTX 5050 Laptop | exactly 115 W | OEM 115 W + 120–140 W (5 W step); kernel requires an exact 115 W OEM stock state |
| RTX 5060 Laptop | exactly 115 W | same |
| RTX 5070 Laptop | exactly 115 W | same |
| RTX 5070 Ti Laptop | exactly 140 W | 145–180 W (5 W step); 145/150/160 W physically validated on the reference 616.92 machine, other values experimental |
| RTX 5080 Laptop | 150–175 W | 175–250 W (5 W step); experimental, 250 W not load-validated |
| RTX 5090 Laptop | 150–175 W | 175–250 W (5 W step); experimental, 250 W not load-validated |
| RTX 4090 Laptop | 115–175 W | 150–250 W (5 W step); Ada Lovelace, experimental |
| RTX 4080 Laptop | 115–175 W | 150–225 W (5 W step); Ada Lovelace, experimental |
| RTX 4070 Laptop | 95–140 W | 120–150 W (5 W step); Ada Lovelace, experimental |
| RTX 4060 Laptop | 95–140 W | 120–150 W (5 W step); Ada Lovelace, experimental |
| RTX 4050 Laptop | 75–140 W | 115–140 W (5 W step); Ada Lovelace, experimental |
| RTX 5080/5090 compatible XMG platform | 150–175 W | 250 W coherent XMG v8 19-target backend |

**Important limitation for the 40-series kernel path.** The `Nvpwr.sys` power route only
accepts an `nvlddmkm.sys` build listed in [the build table](driver/known_builds.h).
A laptop may use a different driver build, so by design the kernel path **fails closed** and the UI shows
`UNSUPPORTED NVIDIA DRIVER`. To really enable a specific 40-series machine, first run the
read-only `status` command on it to capture `TimeDateStamp` / `SizeOfImage` and verify the
signature anchors, then add a build-table row. No build fingerprint is fabricated for the
40-series here, and none has been validated. User-mode NvAPI overclocking does not depend on
the kernel driver and is available on 40-series immediately.

The controlled dynamic-amount model is fixed at `PPAB_FIXED = 25,000 mW`, with
`base = target − PPAB_FIXED`; the target step is 5 W.

275 W is deliberately **not** exposed: no coherent 275 W Core/NVPCF/Entry13/Entry14
contract was established in the supplied material. A 275 W write cannot safely be derived
by changing `250000 → 275000`; a coherent 275 W contract would need independently
established values and invariants for the Core maximums, NVPCF maximums, NVPCF base,
Type07 Entry13, Type07 Entry14, the associated selector/reference/tag invariants,
OEM/EC/VBIOS/platform behaviour and rollback states. The program therefore reports 275 W
as `LOCKED / CONTRACT NOT ESTABLISHED`.

## Legacy power backends

There are intentionally **two** power backends rather than one universal write path.

1. **`Nvpwr.sys` — the audited NVIDIA live-policy route.** Used for 5050/5060/5070/5070 Ti,
   for the 175–250 W experimental 5080/5090 menu, and for the experimental 40-series
   (4050/4060/4070/4080/4090) menu when the live image matches a known build. It stages base + 25 W amount under the
   existing ceiling, raises Board `selector2`/source `FE` (MAX) and `root+0x3D24` (UPPER),
   then re-runs the NVIDIA native generator and verifies F7/CURRENT.
2. **XMG v8 coherent backend.** An additional 250 W option on a compatible 5080/5090
   XMG runtime. It owns the 19-target Core/NVPCF + Entry13 + Entry14 transaction and its
   rollback. If the XMG checks fail, this option never falls back to the separate
   experimental Nvpwr route. The XMG binary is not redistributed.

## Kernel driver — build-agnostic resolution

Earlier revisions pinned a single PE identity (616.92) and the RVA of every NVIDIA object,
so one driver update made the whole power path fail closed forever. Resolution is now
layered:

1. **Known-build table** — only the PE identity (`TimeDateStamp` + `SizeOfImage`) is
   enumerated in [driver/known_builds.h](driver/known_builds.h). Run `.\build.ps1 -List`
   for the current list. A registered identity does not imply physical validation.

2. **Runtime signature scanning** — code RVAs are located by searching the loaded image for
   audited byte patterns. A release that only shifts code needs a table row, not new
   offsets.
3. **Layout self-verification** — the struct offsets that appear as immediates inside the
   matched instructions are read back out of the live image and compared with the
   compiled-in `OFF_*` values. If NVIDIA changes a field offset, the signature stops
   matching or this check fails, and the driver fails closed instead of writing to the
   wrong field.

For another NVIDIA release, follow the [registration workflow](docs/BUILD.zh-CN.md).
Register the file only after the signatures and field layout pass the static checks.

### Layout self-check evidence (four offsets)

The 621.47 profile in [layout_621.h](driver/layout_621.h) is selected only for its exact PE identity. Two additional signatures check its GPU table and policy lookup. The older known-stock fallback is disabled for this layout. Offline verification does not exercise live policy objects, hardware writes or reset behavior.

`ValidateLayoutImmediates` reads four struct offsets out of the live image and compares them
against the values this build was compiled with. They are reported to user mode as
`NVPWR_STATUS.LayoutProbeMajorPowerRoot / LayoutProbeRootInit / LayoutProbeRootUpper /
LayoutProbeGlobalGpuTable`; `0xFFFFFFFF` means the immediate could not be read.

| Field | 616/617 layout | 621.47 | Source instruction |
|---|---:|---:|---|
| Major power root | `0x25B0` | `0x2688` | `SetAmount` `disp32` at `+7` |
| Root init | `0x3D10` | `0x3D70` | `SetAmount` `disp32` at `+16` |
| Root UPPER | `0x3D24` | `0x3D84` | `F7UpperLoad` `disp32` at `+3` |
| Global GPU table | `0x208` | `0x208` | `GpuRegistry` tail `disp32` at `+6` |

`NVPWR_STATUS` deliberately contains **no kernel pointers**. Identity of the matched NVIDIA
module is reported as PE header values (`TimeDateStamp` / `SizeOfImage`) plus the matched
build tag, and resolved code offsets are reported as static, non-randomised RVAs for audit
purposes only. An earlier revision returned live kernel addresses (a KASLR information leak);
that is no longer the case.

### Nvpwr runtime field map (exact 616.92 KMD layout)

- `root+0x3D14` — base / cTGP input used by the relevant generator branch.
- `root+0x3D18` — dynamic amount. The controlled model uses `25,000 mW`.
- `root+0x3D24` — UPPER, the saturation ceiling used by the F7 generator.
- Board `selector2`, source `FE` — MAX-like policy ceiling.
- Board `selector3`, source `F7` — current/applied result produced by the NVIDIA generator.

The project does not patch NVIDIA executable code: it resolves these runtime objects and
invokes NVIDIA's existing native setter/generator paths.

### Read-only policy fields and the former 225 W limit

`NvpwrCtl status` and the GUI details panel also report policy fields the driver always
transmitted but no consumer used to display: `LowerBoundary`, `MaxSecondary`,
`MaxSource0Value`, `Aux28` / `Aux2C`, `PolicyKey`, the MAX/CURRENT selector mode/count/source,
and `SupportedMin` / `SupportedMax`.

Measured on the 617.14 RTX 5090 Laptop reference, comparing OEM stock against an applied
225 W target:

| Field | OEM stock | Applied 225 W |
|---|---|---|
| `UpperBoundary` / `MaxEffective` / `CurrentF7` | 175000 | 225000 |
| base (`+3D14`) / amount (`+3D18`) | 175000 / 0 | 200000 / 25000 |
| `MaxSource0Value` | 175000 | 225000 |
| `MaxSecondary` | 175000 | 175000 (unchanged) |
| `LowerBoundary` | 95000 | 95000 (unchanged) |
| `Aux28` / `Aux2C` | 45000 / 50000 | 45000 / 50000 (unchanged) |
| `MaxMode` / `MaxCount` / `MaxSource0` | 0 / 1 / 0xFE | unchanged |

Two conclusions follow. First, `MaxSource0Value` at stock is 175 W, so these values are written by this tool,
not platform defaults. Second, the MAX slot has exactly **one** source (`0xFE`), and `MaxSecondary`,
`LowerBoundary` and the Aux dwords do not move when the target changes.

What this does and does not say: the live policy exposes a **single** ceiling *field*, but that field's value is
whatever this tool writes into it - 225 W was this project's policy cap (`POWER_HIGH_MAX`), not an inherent
limit of the mechanism. A sibling 40-series build of this same technique shipped a 250 W tier through the same
fields with no XMG backend involved, so the 5080/5090 menu now offers 175-250 W as well. What is *not* known is
whether a given platform's EC/VRM/thermal envelope accepts the value; 250 W is exposed as experimental and is
not load-validated. Anything above 250 W would still require the platform NVPCF/EC layer.

**Measured 250 W tier (reference 617.14 RTX 5090 Laptop).** Selecting the 250 W target and
running a full-load burn test settles at **231.6 W sustained**, with `SW Power Cap` active,
73 C and 100% utilisation. The written split is `base = 225 W` plus a `25 W` dynamic amount, so
the platform honoured the base in full while granting only about **7 W** of the dynamic
request - a platform budget limit rather than a thermal one (73 C leaves thermal headroom).
In this state `nvidia-smi` reports `power.limit` as `N/A`, because `UpperBoundary` (250 W) no
longer agrees with `MaxSecondary` (175 W); software that depends on that field will see N/A.
Net effect versus the previous 225 W ceiling: roughly +7 W sustained.

## Three-phase write flow (Nvpwr backend)

Changing only one number is not treated as success. The transition is staged:

```text
UnifiedTuner.exe
    -> profile selection + IOCTL request
Nvpwr.sys
    -> exact nvlddmkm PE/signature validation
ResolveContext      -> live NVIDIA GPU -> Major -> power Root -> Board
SaveBaseline        -> exact OEM state captured for same-session rollback
PHASE A: StageTargetAtStockCeiling
    base = target - 25 W, amount = 25 W, eligibility = 1 -> native NVIDIA F7 generator
    MAX/UPPER still held at the captured OEM ceiling
PHASE B
    Board selector2 / source FE = target (MAX)
    root+0x3D24 = target (UPPER)
PHASE C
    native eligibility setter re-runs the NVIDIA generator
    final readback: MAX / CURRENT / F7 / UPPER / predicted F7
SUCCESS or rollback to the captured baseline
```

- **Phase A** proves the requested `base + 25 W` model is coherent while the saved OEM
  ceiling is still in force, keeping the first transition bounded by the original ceiling.
- **Phase B** raises both places that matter for the proven path: Board MAX and root UPPER.
- **Phase C** re-runs the real NVIDIA generator and requires readback agreement. A target is
  accepted only when the runtime state is `NvpwrStateApplied` and the applied target matches
  the request.

**Baseline / rollback.** On the first mutation in a driver session the driver stores Root and
Board object identity, eligibility, the amount-active flag, base (`+3D14`), amount (`+3D18`)
and UPPER (`+3D24`). Rollback refuses to use that saved state if the live Root/Board identity
has changed. A failed later stage attempts to restore every captured subsystem baseline.

**Baseline persistence.** The captured baseline is also written to a
`REG_OPTION_VOLATILE` value under the service's `Parameters` key, and `DriverEntry` reads it
back. This closes a real defect: a raised policy lives in nvlddmkm and therefore survives
unloading `Nvpwr.sys`, while the captured baseline used to live only in RAM, so any driver
reload (for example `sc stop Nvpwr`, needed to unlock the packaged `.sys`) left the raised
state with no route back to OEM except a reboot. Observed on a live machine as
`state=APPLIED` with `OEM baseline 0` and a refused `RestoreStock`.

Kernel addresses are deliberately **not** persisted: a registry value containing live
`Root`/`Board` pointers would be a KASLR leak, and they are meaningless after a reload anyway.
Identity is therefore proven with the NVIDIA build fingerprint (`TimeDateStamp` /
`SizeOfImage`) plus the resolved registry entry (`GpuId` / `SelectedIndex`), and anything that
cannot be proven still fails closed. The volatile key disappears at reboot together with the
live policy it describes, so a stale baseline can never survive into a new boot.

## Advanced RTX tuning

The GUI contains a single Advanced Tuning panel.

- **Core offset** — Pstates20, driver-reported min/max, SET + GET readback.
- **Memory offset** — Pstates20, driver-reported min/max. `+5000 MHz` is available only if the installed GPU/driver reports it. On the saved reference RTX 5070 Ti / 616.92 capture the actual range is `-1000..+3000 MHz`.
- **NVVDD offset** — enabled only when Pstates20 exposes an editable voltage-delta range. It is not fabricated when the GPU/driver reports no such control.
- **XBAR offset** — ClockDomains private NvAPI. Full buffer read, dynamic layout discovery, audited `0x304` entry stride requirement, SET, exact readback, rollback.
- **XBAR-domain MSVDD request offset** — same ClockDomains transaction; UI gated to RTX 5070 Ti / 5080 / 5090 profiles and only after the live XBAR layout validates. Absolute software guard `-100..+100 mV`.
- **GPC->XBAR propagation ratio** — validates the semantic GPC(0)->XBAR(1), bidirectional relationship before SET; range `0.0..2.0`, U16.16 readback.
- **V/F curve** — Native point groups, draft edits, CSV export and gated experimental writes. See the [tuning guide](docs/TUNING.zh-CN.md).
- **ADC / rail information** — read-only info/status capability telemetry. Physical MSVDD ADC is not claimed.
- **Physical XBAR clock** — read with `CLK_MEASURE_FREQ` when available.

Every writable OC stage does `GET -> validate -> SET -> GET/readback`. Each writable
subsystem captures its own session baseline before its first mutation. A failed later stage
attempts to restore every captured subsystem baseline. Incremental baseline capture was
audited so Pstates20, XBAR/MSVDD and GPC:XBAR can be first-mutated in separate Apply
operations and still all restore correctly.

### Pstates20 raw layout used for live range discovery

The current 616.92 capture returns V2 size `7416` (`0x21CF8`). The parser walks P0 and reads
the delta/range fields for domain 0 (graphics), domain 4 (memory), and core-voltage domain 0
if present. SET uses a minimal V1 request rather than replaying the GET status blob.

Reference capture:

- Core: `-1000..+1000 MHz`.
- Memory: `-1000..+3000 MHz`.
- Base voltage entries: none, therefore NVVDD offset is disabled on that exact capture.

### XBAR / MSVDD

Required live conditions before a SET:

- NvAPI GET and SET IDs present.
- control version `0x000261A4`.
- repeated ClockDomains layout is discovered live.
- entry stride must equal the audited Blackwell `0x304` structure.
- XBAR index resolves to the unique active entry or the NvAPI enum default `1`.
- field locations are XBAR frequency `entry+0x114` and MSVDD request `entry+0x11C`.

A complete original buffer is captured for rollback. The SET is followed by a fresh GET and
exact field comparison.

### GPC:XBAR

The writer first validates GET_INFO version `0x00015798` and a semantic relationship record:

- mapped type 0
- source GPC = 0
- destination XBAR = 1
- bidirectional = 1
- audited default ratio raw `0xE660`

GET/SET control version is `0x0001075C`. The ratio is U16.16. `0.9` is encoded as the exact
hardware default `0xE660` to avoid a one-LSB mismatch.

### NvAPI interface IDs (read-only probe evidence)

The 616.92 read-only captures prove the following NvAPI interfaces exist on the reference
RTX 5070 Ti Laptop. The probe only calls GET/read interfaces and checks SET-interface
presence; it intentionally does not issue a SET until the returned layout/ranges are parsed
and validated.

- GetPstates20: `0x6FF81213`
- SetPstates20 interface present: `0x0F4DAE6B` (not called by the probe)
- ClockClkDomainsGetInfo: `0x57B5A5DF`
- ClockClkDomainsGetControl: `0xF58938F5`
- ClockClkDomainsSetControl interface present: `0xD14B69CF`
- ClockClkPropTopRelsGetInfo: `0xE826E4F0`
- ClockClkPropTopRelsGetControl: `0xCBFF71D0`
- ClockClkPropTopRelsSetControl interface present: `0xEF3D20EA`
- ClockClientClkVfPointsGetInfo: `0x507B4B59`
- ClockClientClkVfPointsGetControl interface present: `0x23F1B133`
- ClockClientClkVfPointsSetControl interface present: `0x0733E009`
- ADC/Rail information: `0x68789E2A`

### V/F / ADC

The 4.1 V/F editor is experimental. Writes require the 8E9A, 5090 Laptop, 621.47
combination and the verified 127-point voltage grid. Other layouts stay read-only.
ADC/rail INFO/STATUS are also read-only,
and the UI does not call an MSVDD request a physical ADC measurement.

## Coherent 250 W XMG contract

Source evidence: supplied `XMGPowerPatch-Target(1).zip`, protocol **v8**.

Hardware gate:

- NVIDIA vendor `10DE`
- device `2C18` (RTX 5090 Laptop) or `2C19` (RTX 5080 Laptop)
- subsystem vendor `1D05`
- exactly one supported GPU / layout / object, with a stable generation

Fixed target (user mode cannot supply the target values):

- Base/Internal: `225000 mW`
- Dynamic Boost: `25000 mW`
- Total/External: `250000 mW`

IOCTLs:

- Query `0x00226000` — input `{ size=8, version=8 }`, output `2056` bytes.
- Apply/Rollback `0x0022A004` — input `{ size=16, version=8, operation, reserved=0 }`
  (operation `1` = Apply, operation `2` = RollbackToStock), output `568` bytes.

### 19-writer contract

Core — 7 targets:

1. StateMaximum: `175000 -> 250000`
2. MainChannelSelector2Effective: `175000 -> 250000`
3. MainChannelSelector2Tagged: `175000 -> 250000`
4. NVPCF MaximumA: `175000 -> 250000`
5. NVPCF MaximumB: `175000 -> 250000`
6. NVPCF MaximumAlias: `175000 -> 250000`
7. NVPCF Base: `150000 -> 225000`

Type07 Entry13 — 6 targets: array index 13, ID `0x1B`, selectors 1/2/3 effective + tagged,
`210000 -> 250000 mW`.

Type07 Entry14 — 6 targets: array index 14, ID `0x1C`, selectors 1/2/3 effective + tagged,
`60000 -> 100000 mW`.

Total: 7 + 6 + 6 = 19 writer targets.

`2C18` / RTX 5090 Laptop is marked **live-verified** by the supplied package. `2C19` /
RTX 5080 Laptop: the full Type07 implementation is present, but the package labels separate
live validation as pending.

### Verification performed by Unified Tuner

XMG authorizes writes only after semantic discovery. Important gates include: exact-one
runtime layout, exact-one target object, stable object generation, a known state envelope,
complete Type07 evidence, and all 19 writer targets resolved. Writes use compare-and-swap
before mutation, an immediate readback after each mutation, and a reverse rollback if a later
mutation fails.

Before exposing 250 W: PCI/platform/capability gate, stable generation, Entry13/Entry14
identity, correct GPU-profile <-> device ID match.

After Apply:

- result protocol/size
- fixed 225/25/250 values
- 19 writer targets / 19 distinct targets
- operation code
- Core/NVPCF readback (six 250 W maxima + 225 W base)
- all six Entry13 readbacks = 250 W
- all six Entry14 readbacks = 100 W
- post-kernel verified flag
- fresh full Query = `FULL_TARGET`

Rollback requires a fresh Query = `FULL_STOCK` before Nvpwr may write again. Known state
classifications are `FULL_STOCK`, `FULL_TARGET` and `LEGACY_CORE_TARGET_TYPE07_STOCK`; any
other mixed/partial state writes zero fields.

### Fail-closed transition rules

- narrow Nvpwr state is normalized before a coherent Apply;
- `FULL_TARGET`/legacy XMG state is rolled back coherently before any ordinary Nvpwr target;
- mixed/partial coherent state blocks new narrow writes;
- if a previously verified coherent state becomes unqueryable, normal writes are blocked
  until the XMG runtime is restored or Windows is rebooted.

## IOCTL / ABI

Defined in `shared/nvpwr_ioctl.h`:

- `NVPWR_STATUS_VERSION = 10u`, `NVPWR_SET_VERSION = 2u`.
- `IOCTL_NVPWR_STATUS` is a pure read of policy state (`FILE_READ_ACCESS`).
- `IOCTL_NVPWR_SET_POWER` and `IOCTL_NVPWR_RESTORE` mutate NVIDIA kernel policy and are
  declared `FILE_WRITE_ACCESS`; a handle opened read-only can no longer issue a power write.

## UI / recovery

- Unicode Win32 UI, `/utf-8`, Segoe UI.
- Simplified Chinese, English and Russian. [Chinese preview with simulated telemetry](docs/ui-preview.zh-CN.png).
- ABI 10 reports read faults separately from the last mutation. It retains both the primary and rollback result. Use the GUI, CLI and driver from one package.
- A memory fault aborts the request. If a write may have started, no automatic retry uses that context. Further applies are blocked until recovery has been verified.
- Per-Monitor DPI Awareness V2 and `WM_DPICHANGED` relayout.
- **Restart Nvpwr driver**: refuses to unload a non-stock helper unless OEM restore succeeds first.
- **Restart NVIDIA device**: first restores Nvpwr OEM power plus the captured NvAPI tuning baseline, then launches the supported Windows PnP disable/enable helper. The screen can go black during the reset.
- User log: `C:\ProgramData\NvpwrControl\nvpwr-control.log`.
- Kernel log prefix: `[NVPWR]`.
- `collect-debug.ps1` packages the app log, service state, BCD state, signatures, Nvpwr status, NVIDIA power/clock data and display-device state.

### Logging / debugging

`driver/driver.c` emits `DbgPrintEx` messages prefixed `[NVPWR][INFO]`, `[NVPWR][WARN]`,
`[NVPWR][ERROR]`. Key messages include `ValidateBuild`, `ResolveContext`, `SaveBaseline`,
`Phase A`, `BoardSet: selector=2 source=0xFE`, `Phase B: writing root+3D24 UPPER`,
`PHASE C`, `Final verify`, `Rollback` and `RestoreStock`. Kernel messages require a
kernel-debug/DbgPrint capture setup and are complementary to the GUI log.

The GUI log records startup/exit, the detected GPU name and profile, the exact `Nvpwr.sys`
path selected, service restart/start state, device-open result, Apply/Restore/Refresh
actions, and status snapshots containing state, detail, NTSTATUS, NVIDIA status, OEM
baseline, base, amount, UPPER, MAX, CURRENT, F7 and predicted F7. For ordinary debugging,
remove device identifiers and personal paths before sharing excerpts from the GUI log, a screenshot/copy of the Technical details panel, and (if available) the
`[NVPWR]` kernel lines covering the same attempt.

`collect-debug.ps1` packages the GUI log, Nvpwr service status, the current boot TESTSIGNING
entry, `Nvpwr.sys` signature information, `NvpwrCtl status`, and `nvidia-smi -q -d POWER`
when available. It does not apply or restore a power target.

## Driver signing

This project does not implement DSE/Secure-Boot bypasses. A signed local build is a test-signed
development driver. The supported development flow is Secure Boot disabled manually in UEFI +
Windows TESTSIGNING enabled + reboot, or a legitimate production signing path.

The user-mode NvAPI tuning module is independent of whether `Nvpwr.sys` loads.

## Source layout

`app/`:

- `main.cpp` — UI only (controls/layout/drawing/message dispatch).
- `power_control.*` — power orchestration (`Query` / `SendTarget` / `Restore*` / `Apply*`).
- `nvpwr_service.*` — logging / file location / driver service lifecycle.
- `nvapi_tuner.*` — private NvAPI overclock read/write, plus the read-only V/F curve evidence probe (P1).
- `nvapi_probe.*` — interface existence checks only; it no longer sends driver requests.
- `nvapi_ids.h` — single source of truth for private interface IDs / versions / sizes / offsets.
- `xmg_probe.*` — XMG backend.
- `nvpwr_format.h`, `app_state.h`, `ui_theme.h`.

`shared/nvpwr_ioctl.h` — IOCTL and structures (including `NVPWR_STATUS_VERSION`).

## Build

Use Windows PowerShell 5.1 or PowerShell 7 with MSVC, Windows SDK and the x64 WDK toolset.

```powershell
.\build.ps1 -List
.\build.ps1
.\tests\test-release.ps1
```

A complete build publishes one unified x64 package in `dist/`. Add `-CheckCurrent` for a
read-only check of the local NVIDIA image, `-Offline` for a populated NuGet cache, or
`-Signing Required` to require the existing test certificate. A user-mode-only build
(`-UserModeOnly`) and Debug output go to `artifacts/builds/`. See the
[build guide](docs/BUILD.zh-CN.md) for registration, signing and verification.

- `driver/known_builds.h` holds the shared PE identity table used by the driver and build tools.
- `tools/` contains table parsing, MSBuild discovery, signing and publication helpers.
- `tests/test-release.ps1` checks the embedded versions, file hashes, certificate and ZIP.
- `artifacts/` stores temporary files, logs and previous releases. `references/` holds local reference copies.

## Version history

- **4.0** — User-mode PCF sessions, tray controls, and recovery monitoring. See [release notes](CHANGELOG.md).
- **3.0** — Unified RTX tuner: RTX 40-series profiles alongside the 50-series ones, a
  250 W experimental tier for 5080/5090, a restore baseline that survives a driver reload, a read-only NVPCF
  enumeration probe, and Simplified Chinese in the UI.
- **1.8.0** — unified Blackwell tuner: build-agnostic driver resolution (616.92 + 617.14), the CFG fix, the
  KASLR-leak and IOCTL-access hardening, the NvAPI OC module split, and the dark card UI.
- **1.7.0** — coherent XMG v8 250 W transaction integrated (Apply/Rollback), superseding the
  1.6.1 query-only integration; 175–225 W still handled by the original Nvpwr two-phase
  backend; 275 W remained locked.
- **1.6.1** — XMG protocol-v8 QUERY integration and NvAPI capability probing (read-only);
  preserved the Nvpwr 5070 Ti 145–180 W and 5080/5090 175–225 W source paths and added
  RTX 5050/5060/5070 recognition (kernel power writer stayed locked).
- **1.5.0** — earlier experimental control path with the staged `base = target − 25 W`
  model, the exact 616.92 build/signature guard, and the logging/DbgPrint review pass. It did
  not expand power ranges or establish the XMG Type07 contract.

All 1.5.x/1.6.1/1.7.0 material is historical; the facts above supersede those notes.
