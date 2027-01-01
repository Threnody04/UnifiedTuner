# 8E9A 的 HP 高性能模式和 105 W 平台预算

2027-01-01（UTC+8） · BIOS F.06 · RTX 5090 Laptop · NVIDIA 621.47 · OMEN Gaming Hub 1101.2612.3.0

## 4.3.1 追加调查 · 21:28

**当前没有证据表明继续上调平台目标能提高这次负载的 GPU 功耗。** 本机为 HyperX OMEN MAX 16-ah1xxx。HP 公开的 [2026 Intel 机型说明](https://www.hp.com/us-en/tech-takes/gaming/launches/hyperx-omen-max-16-what-is-new-for-gamers-and-creators.html)列出 300 W TPP 和 460 W 适配器。PCF 上报 315 W，只能作为控制器字段解释。应用没有更改该值。下面是本轮新增证据，后文为早期 180 W 阶段的历史记录。

### 只读联合测量

在已有负载下从 21:28:35 起每秒采一组，共 24 组。所有样本均为交流供电，PCF 默认 GPU 为 150 W，PCF 的 GPU 上限和 NVML 执行上限均为 225 W，平台目标均为 315 W。

| 读数 | 平均 | 最低 | 最高 |
|---|---:|---:|---:|
| CPU 封装估算 | 40.50 W | 34.59 W | 55.45 W |
| GPU 平均功耗字段 | 198.02 W | 187.42 W | 201.09 W |
| 同组 CPU 封装 + GPU | 238.52 W | 228.87 W | 255.85 W |
| GPU 利用率 | 97.08% | 93% | 99% |
| GPU 温度 | 76.32°C | 75.47°C | 77.09°C |

24 次查询均未看到软件功耗限制、外部电源制动和软硬件温度降频标志。其含义见 [NVIDIA 对时钟事件的定义](https://docs.nvidia.com/deploy/nvidia-smi/)。查询只是瞬时状态，不能排除两次之间短暂触发。系统 Power Meter 返回零，不能用于测量整机输入。另一次电池快照中未报告放电。未启动额外测试或切换 HP 模式。

[测量脚本](../tools/measure-8e9a-tpp.ps1)读取 Windows 原始 RAPL_Package0_PKG 计数器，按[微软 EMI 能量差分方法](https://learn.microsoft.com/en-us/windows-hardware/drivers/powermeter/energy-meter-interface)将相邻能耗差乘以 3.6×10⁻⁹ 再除以秒数，用 Power 与 Power_Base 的增量比交叉核对。CPU 封装已包含核显等域，不叠加子项。GPU 使用 nvidia-smi 的平均值。读取耗时 58–91 ms，两路积分窗口并非完全同步。估算值缺少屏幕、供电损耗等，也没有证明固件采用同一计量口径。不得用 315 W 减去该合计推算可追加的功耗。

```powershell
.\tools\measure-8e9a-tpp.ps1 -SelfTest
.\tools\measure-8e9a-tpp.ps1 -Samples 24 | Format-Table PlatformTargetW,CpuPackageW,GpuW,EstimatedSumW,EnforcedW,PowerCap,PowerBrake
```

### 如何判断还能不能提高

1. **从 210 W 恢复到已观察的 315 W。** 本机历史快照 03:54:33 为 210 W，03:55:54 系统重启，03:56:30 广播高性能模式，03:57:35 HP 请求 165，03:58:48 为 315 W。两端 GPU 最高值仍是 175 W。重启是混杂因素，不能据此保证单次切换能恢复。若再次观测到 210 W，可在退出自定义调节后通过 OMEN Gaming Hub 核对高性能模式与智能性能增益，再用只读脚本复测。
2. **从 315 W 继续提高。** 对 12 月 31 日和 1 月 1 日共六份 HP 后台日志筛选，8 条范围记录都是 60–165，15 条并发设置请求都是 165，且有 15 条同值的 WMI 输入。最新日志中适配器识别为 460 W，18:40 的 L7 和 L8 广播后都出现相同请求。没有找到更大的已验证档位。适配器额定值不能用作平台可设上限。
3. **区分软件范围与固件上限。** 复核本机哈希匹配的 SSDE 与 SSDO，GC29 先把请求交给 EC，再在 RPWR 分支将并发字段折算到 OTPP。所查转发分支中未见直接把数值截到 165 的比较，但无法据此认定 EC、驱动或供电硬件接受更高值。当前权限无法读取 HP_BIOSInteger 实例。参考项目中的 PCF 目标字段没有给出本机允许的更高范围。没有向 EC、PCF 或 BIOS 发送试写。
4. **软件自身的边界。** app/pcf_session.cpp 的 readLimits 会校验平台目标精确等于 315 W。当前监控视图是在通过该校验后显示 315 W，不能用它做任意平台目标测量。新脚本直接查询控制器。删掉校验只能改变软件放行条件，不能增加平台功耗。
5. **下一项有区分度的验证。** 保持同一 HP 模式、适配器和 GPU 设置，分别比较单 GPU 负载与自然的 CPU/GPU 并发场景。若 CPU 功耗增加时 GPU 反向下降，二者合计多次接近同一平台，且排除了温度、功耗档位和电源制动变化，再评估总预算限制。若合计尚低且未见限频，优先比较同一场景的频率、利用率与帧率。此前 250 W 请求短时回落至约 231 W 的样本缺少同步的 CPU、PCF 和 F7 数据，不能从这次的 225 W 结果推定其原因。

## 105 W 的来源

**本机 HP 日志明确记录了高性能模式的 105 W 预算增量。** 启动时高性能模式已启用该选项，HP 先读到并发预算默认 60、范围 60 至 165，随后记录了 165 的设置请求。应用层数字与两次 PCF 平台目标变化吻合。两次 PCF 读数中独显最高值均为 175 W。

| 量 | 对应 210 W 的样本 | 对应 315 W 的样本 | 证据 |
|---|---:|---:|---|
| PCF 交流 GPU 默认值 | 150 W | 150 W | 直接回读 |
| 平台目标减去 GPU 默认值 | 60 W | 165 W | 差值恰好等于 HP 的默认值和已记录的请求 |
| PCF 平台目标 | 210 W | 315 W | 直接回读 |
| PCF 交流 GPU 上限 | 175 W | 175 W | 直接回读 |
| 驱动和板卡 MAX | 180 W | 180 W | 直接回读，已加载试验项 |

由此得到一个可检验的解释，**平台目标 ≈ GPU 默认值 + HP 并发预算**。在这台机器上，150 + 60 = 210，150 + 165 = 315，165 − 60 = 105。两次观测没有同时读取 HP 实际生效的并发值。这个算式是对样本的解释，不能直接当作所有平台的控制公式，也无法证明 315 W 可以持续输出、165 W 是 CPU 实耗或 GPU 可以额外获得 105 W。[HP 的机型介绍](https://www.hp.com/us-en/tech-takes/gaming/launches/hyperx-omen-max-16-what-is-new-for-gamers-and-creators.html)给出 2026 系列最高 300 W TPP，宣传规格与运行时字段不能直接等同。

### 机内证据

脱敏报告（原机资料未随附）仅列筛选字段和时间。HP 日志为本地 HPOMENBG_20270101_003.log，不随项目分发。

| 时间 | 观察 |
|---|---|
| 02:42:53 | 391、394 行显示 DefaultConcurrentTdpNoCache=60，TppMinValue=60，TppMaxValue=165。 |
| 02:42:56 至 02:42:57 | 1028、1138 行显示 PerformanceModeTppMode=True、PerformanceModeTppOffset=105，L7 对应 Performance。另一个 Unleashed 配置也有 105，不能据此推断启用了该档。 |
| 02:43:59 | 1833 至 1835 行显示 ChangeTppToDynamicBoost=False，SetConcurrentTdp=165，同一线程约 9 毫秒后记录 WMI 输入末项 165。该行没有返回码。 |
| 02:44:09 至 02:45:46 | 一次自动现代待机及退出。02:47 快照（原机资料未随附）仍读到 315 W。 |
| 03:10 和 03:19 | Time Spy 期间（原机资料未随附）和轻载（原机资料未随附）均为 315 W。 |
| 03:19:43 至 03:19:47 | Windows Kernel-Power 506、507 记录空闲进入现代待机，又因 SetThreadExecutionState 退出。 |
| 03:26:09 至 03:26:10 | HP 日志 16572、16623 行先后报告显示适配器变化。另查 Windows 设备属性，独显最近到达时间为 03:26:09，Intel 核显和 NVIDIA PCF 设备仍为 02:42:21。未证实用户手动切换或驱动崩溃。 |
| 03:32 至 03:34 | 100 组采样（原机资料未随附）和独立快照（原机资料未随附）均为 210 W。03:42 三次只读复查相同。当前加载映像复查仍为 ExactTrial180，设备正常。 |

03:19:22 至 03:34:08，在这个文件里未匹配到新的模式广播、并发预算设置或对应格式的 WMI 输入。期间没有连续 PCF 读数，不能认定 HP 主动设回 60、待机导致预算下降或设备变化让预算丢失。也不能由应用上一次广播推定之后的实时档位。Windows 电源计划和 HP 模式应分别记录。

## 固件如何区分平台目标和 GPU 上限

复核[原始 ACPI 检查器](../tools/test-8e9a-acpi.ps1)中已固定 SHA-256 的 SSDE、SSDO 表，按 [ACPI AML 规范](https://uefi.org/specs/ACPI/6.5/20_AML_Specification.html)静态读取，未执行控制方法。

- SSDE 的 GC29 方法在约 27383 字节处。27675 开始的分支在 RPWR 为 1 且并发字段有效时，将第四字节换算成每瓦 8 单位的值，传给 NPCF 的 OTPP，并通知平台控制器。此处仅确认了代码路径，没有读取运行中的 RPWR。
- SSDO 在 22204 和 22590 附近的两段逻辑将非零 OTPP 用作 ATPP，随后清空临时字段。23483 附近可见 ATPP 传给 TPPA。动态 GPU 上限增量则经 AMAT 传给 MAGA。清空临时字段无法证明 PCF 会立即失去已接收的预算。
- [固件分支推算](8E9A-ACPI.zh-CN.md)中 MODE 1 和 4 的静态 ATPP 分别相当于 60 和 155 W，相差 95 W。HP 日志的 165 W 可由额外的并发请求解释。不能把应用的 L7 直接当作 ACPI 的 MODE 4。两条分支的 GPU 默认值和上限增量相同，150 + 25 = 175 W。
- 参考仓库 OmenCore 的 HpWmiBios.cs 使用 15 W 增量常量，和本机日志不符。没有照搬它的范围，也没有调用第三方写入代码。

## 稳定性和下一步

从 2026-12-25 起可查询的系统记录中，180 W 试验前出现 8 条匹配独显 PCI 标识的 WHEA 17。本次 02:42:20 开机后截至 03:42:34 有 64 条，集中在 14 个不同秒，03:26:09 有 3 条。Windows 将它们报告为已更正的 PCIe 错误。记录条数不能等同于独立故障次数。两段时间、负载和开机时长不同，无法比较发生率或归因于试验。详见 [Windows 硬件错误分类](https://learn.microsoft.com/en-us/windows-hardware/drivers/whea/hardware-errors-and-error-sources)。

下一次优先在相同显卡模式和相近负载下，记录 HP 设置请求前后、系统恢复前后及显示设备变化前后的平台目标与 GPU 最高值。先观察自然事件，保留错开时间的对照。若 HP 清楚地重新请求 165 后，PCF 从 210 回到 315，而独显上限仍为 175，就能进一步分离两个控制量。不要用反复重置显卡来制造事件。先核实 PCIe 稳定性和回退保护，再另行确认 200 W 实测。尚未验证 250 W。

## 只读复算

从项目根目录运行。需要本机对应的 HP 日志，若已轮转可直接查阅脱敏报告。脚本仅解析已有记录，无需实时设备。Windows 待机和 WHEA 摘要单独采自系统日志，不在本脚本中采集。

```powershell
.\tools\compare-8e9a-tpp.ps1 -SelfTest
$log = Join-Path $env:USERPROFILE 'AppData\Local\Packages\AD2F1837.OMENCommandCenter_v10z8vjag6ke6\LocalCache\Local\HPOMEN\HPOMENBG_20270101_003.log'
$params = @{
    HpLog  = $log
    Before = '.\artifacts\telemetry\limits-8e9a-20270101-031923-534-3552.json'
    After  = '.\artifacts\telemetry\limits-8e9a-20270101-033409-998-25016.json'
}
.\tools\compare-8e9a-tpp.ps1 @params -Json
```

HpRequestSequenceMatched 需要一次明确的同进程启动配置和紧跟请求的同线程输入。多条相互混淆的记录将保留为未匹配。NumericModelFits 只判断算式，须另看后续请求和时间线。CausalityVerified 始终为 false。
