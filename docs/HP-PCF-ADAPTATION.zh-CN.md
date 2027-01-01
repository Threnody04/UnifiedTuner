# 给接手机器的 Agent · 惠普电脑换主板、显卡或驱动

先按[显卡适配指南](GPU-ADAPTATION.zh-CN.md)完成一次只读盘点，原机代码和运行期保护见[架构与跨机复现](PCF-PORTING.zh-CN.md)。本篇用于判断一台 HP 电脑能复用哪些功能。不要把“惠普”或“OMEN”当作同一套固件接口的证明。

## 1. 先填差异表，再选分支

| 字段 | 原机 8E9A 的参照 | 目标机证据 |
|---|---|---|
| 系列、主板、BIOS | HyperX OMEN MAX 16-ah1xxx，8E9A，F.06 | `platform.json`，同时记录产品号 |
| GPU、子系统 | RTX 5090 Laptop，VEN_10DE、DEV_2C58、SUBSYS_8E9A103C | `display.json`、`name.txt`、`pci.bus_id.txt` |
| VBIOS、NVIDIA 驱动 | 98.03.84.00.26，621.47，Windows 32.0.16.2147 | `vbios_version.txt`、`driver_version.txt` 和 Windows 文件版本 |
| HP 接口与模式 | hpqBIntM、OMEN Gaming Hub、交流供电 | `hp-methods.json`、`hp-input.json` 或对应的错误文件，另记 OMEN 版本、性能模式、显卡切换和适配器额定值 |
| 启动与运行上限 | 原厂 NVML 最低 5 W、默认 95 W、最高 175 W。原机试验曾加载 MAX 250 W | 分开记录原厂、当前启动、测试后和重启后数据 |
| 平台与恢复 | 此机所用性能模式为平台 315 W、基础 150 W、最低 145 W、GPU 三路基线 175 W | 从目标机独立采样，未知填“待证实”。原厂默认字段不能代替运行基线 |

**选择路线**。只换驱动走 A。换 GPU 或 VBIOS 走 B。换主板、BIOS 或 HP 固件接口走 C。同时变化先 C 后 B 再 A，最后做 D。只出现新款 OMEN 控制软件时，先对比 C 中的模式和预算。

### A. 主板、显卡不变，只更换 NVIDIA 驱动

- **最少资料**为更新前后两次采集目录、原厂同档位 CSV、旧版与新版驱动版本及程序构建号。缺旧资料时标明单版本结果。通常不需下载 BIOS 或显卡 ROM。
- 对比 MAX、执行上限、请求可读性、NVML 与 NVAPI 枚举数量。驱动重载后 MAX 可能变化。先区分“未开放新驱动版本”和“目标高于当前 MAX”。
- `Pcf::supported` 精确匹配 621.47。保留正式判断，另建只读探针复核接口是否存在、调用返回码、版本、结构长度、控制器与数据源数量、Boost、平台字段和释放基线。旧版探针也可能绑定版本，先读脚本开头及其设备检查。无法确认布局就停在只读。
- 在源码中用单独的“驱动版本 + 已验证结构”记录承接新版本。验证相同布局才共用读取逻辑，分别保留旧版正例和未登记驱动拒绝用例。`adapt-nvidia-driver.ps1` 处理旧版内核路径，不能代替 PCF 适配。

### B. 仍是惠普，换显卡或 VBIOS

- **最少资料**为目标机 DEV、SUBSYS、VBIOS 版本、原厂功耗范围、OEM 档位和两种负载记录。先识别 Laptop 或桌面版。解释 MAX、核对板卡记录时再索取该机导出的原始 `.rom`。单凭营销型号或另一台机器的固件不能验证字段。
- 即使主板仍为 8E9A，`UserPower::Probe` 和 `Pcf::supported` 都检查 RTX 5090 Laptop。HP WMI 档位和 PCF 必须分别建立目标显卡的验证记录。原机实际只有一块 NVIDIA GPU，外接显卡时重新确认映射。
- 用相同供电和显示模式采集厂商档位 A → B → A，观察 GPU 上限、平台目标和 Boost 分别变化多少。必要时结合 DSDT 中的 GPU 设备分支与对应 SSDT，确认同一主板对不同 GPU 是否分配不同策略。先确定能恢复的基线和可验证区间，再设计快捷档。
- 若新卡原厂值低于 150 W，现有 `hardFault` 会把有效值判作异常。除目标范围外，还要调整预检 180 W、恢复 175 W、容差、实耗越界判断、界面和托盘。低于 100 W 的目标还要处理三位数字输入限制。不能全局替换旧机常量。

### C. 同为惠普，换主板、BIOS 或系列

- **先收集**产品号、BaseBoardProduct、SystemManufacturer、BIOS 版本、HP WMI 类和方法清单、OMEN 版本、可选的原厂模式及切换前后记录。若预算分支、GPU 映射或 WMI 数据含义不清，再收集当前启动的 DSDT 和相关 SSDT。需要固件离线对照时，索取与目标产品号及主板匹配的官方 BIOS 安装包和说明。原机 `references/8E9A/F.06 Rev.A.exe` 只适合原机研究。
- 查看 `app/user_power.cpp` 中的 `hpBoard()`。本版要求厂商 HP 和主板 8E9A。换板时应把主板识别、WMI 控制能力和 NVIDIA PCF 能力拆开判定。不要将“厂商为 HP”直接作为允许写入的条件。当前 PCF 依赖 `hpStatus` 的文本前缀，WMI 档位读失败时也可能有此前缀。
- 先看 `ROOT\WMI` 下的 `hpqBIntM` 是否可枚举。方法存在只代表有相应入口。8E9A 用 `hpqBIOSInt4` 读取、`hpqBIOSInt0` 设置，返回码和四字节布局见 `hpTransfer()`。未经目标机验证不要执行设置。若类缺失或访问失败，保留错误代码，分别判断主板不匹配、权限不足和接口差异。
- 原机前两字节对应 CTGP 和 DTGP。有效组合为 (0,0)、(1,0)、(1,1)、(1,2)。后两字节 DSTA、GPSV 在原机保持实时原值。新板先核对真实返回长度和模式往返变化，不照搬四字节数组。只允许改变已经证明属于所选档位的字段。
- 若 OMEN 切换后只有平台目标变化，记录为整机预算变化。原机曾出现 210 → 315 W 而 GPU 上限仍为 175 W。不能把 105 W 增量加到 GPU 上限。新板先不沿用旧机 NVMe 排除项，核对 PCIe 端点、关联音频、上游桥及真实事件后再决定。

## 2. 只读探针对照与资料位置

在项目根目录运行下列命令。资料包解压后，把第一行换成 `$run = & .\collect-pcf-baseline.ps1`。第一个命令生成通用清单，后两行只查看设备信息及 HP 方法名。类查询失败时记录异常，不要尝试未知写命令。

```powershell
$run = & .\tools\collect-pcf-baseline.ps1
Get-Content -LiteralPath "$run\platform.json"
Get-CimClass -Namespace root\wmi -ClassName hpqBIntM | Select-Object -ExpandProperty CimClassMethods | Select-Object Name
```

仅在**完全匹配原机条件**时，才用 `tools/test-8e9a-requests.ps1`、`tools/test-8e9a-pcf.ps1` 与 `tools/measure-8e9a-links.ps1` 做原机对照。移植者应从只读实现另建目标机探针，分离设备校验和布局解析，保留未知结构拒绝分支。不要在探针里解析写入入口。每轮至少保存下表内容。

| 记录 | 要求 |
|---|---|
| 时间线 | 模式切换时间、GPU PCI 地址、采样开始和结束时间、NVML 前后执行上限 |
| 设备与布局 | 返回码、拓扑数量、版本、掩码、单位、有效长度、板卡来源及数据 |
| 平台 | TPP、GPU 基础值、最低值、PCF GPU 上限、Boost、F7 候选及其他来源 |
| 正常与异常 | 读数是否可逆、请求与执行差、限频原因、相关 WHEA、触发时刻与恢复结论 |

8E9A 的响应版本和 32 位字下标见[现有实现](PCF-PORTING.zh-CN.md)。本机固件对照资料位于源码 `docs/8E9A-F06.zh-CN.md`、`docs/8E9A-ACPI.zh-CN.md` 和 `docs/8E9A-TPP.zh-CN.md`。原机脚本中的 ROM 哈希、偏移、设备槽位和恢复任务都不具备通用性。不要在目标机直接运行 `stage-8e9a-*`、`recover-8e9a-*` 或 `trial-8e9a-*`。

### D. 合并证据并验收

| 观察 | 下一步 |
|---|---|
| 有 HP 档位，无 PCF | 查驱动精确匹配、GPU 名称与身份。区分菜单不可见与申请后预检拒绝 |
| 有 PCF，无 HP 档位 | 查 WMI HRESULT、返回码、长度及档位字节。不能据此推断 PCF 一定失败 |
| 有 MAX，NVML 功耗列表为空 | 查当前请求值是否可读、是否超出软件上限、是否有设置入口。原机可出现请求 N/A 但执行上限可读 |
| 目标可选但不能应用 | 查供电、驱动范围、起始基线、当前控制权和遥测。若已提交后被拒绝，再查事件、布局、Boost 和平台值 |
| 三路不同步、驱动重载后范围缩小 | 保留原始时序，核对 OEM 控制权和当前加载范围。不要通过放宽保护或重复写入掩盖问题 |
| 无法证明释放后能回到原厂 | 只保留读数和已单独验证的功能。不得把 175 W 当成所有 HP 的统一恢复值 |

交付时按“HP 档位、NVML、PCF”分别写明可读、可写、可撤销和负载证据。只在目标机已具备可验证的释放路径且用户授权时测试一次原厂范围内的可逆调整。新组合和原机组合都要有拒绝错误设备、错误版本、基线变化和异常退出的测试。未解决项按[通用文件清单](GPU-ADAPTATION.zh-CN.md)说明需补哪份文件及理由。

## 3. 可直接交给另一台电脑上的 Codex 的任务

> 请阅读项目 docs 目录或资料包根目录中的 GPU-ADAPTATION.zh-CN.md、HP-PCF-ADAPTATION.zh-CN.md 和 PCF-PORTING.zh-CN.md。源码目录执行 `.\tools\collect-pcf-baseline.ps1`，资料包目录执行 `.\collect-pcf-baseline.ps1`。先做只读盘点，判断本机与 HP 8E9A 参照机之间的主板、GPU、驱动、BIOS 和 VBIOS 差异。按 A/B/C 分支逐项核对，分别列出 HP、NVML、PCF 的能力和未验证项。只索取本机无法获取且会改变下一步判断的文件。把清单、采样记录、候选改动、恢复方案和测试计划放进本次采集目录并写 REPORT.zh-CN.md。没有本机用户的相应授权时，不写功耗、不更改持久配置、不安装驱动、不启动负载、不刷固件也不重启。不要把原机 250 W 当作本机应达到的数值。
