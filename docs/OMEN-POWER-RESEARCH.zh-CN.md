# HP OMEN MAX 16 的 GPU 功耗限制调查

2026-12-31 · 8E9A / F.05 · Ultra 9 290HX Plus · RTX 5090 Laptop 10DE:2C58 · VBIOS 98.03.84.00.26 · NVIDIA 621.47

## 4.0 实机复核（621.47）

2026-12-31 23:40 至 23:44 的本机 4.0 日志确认了 HP 8E9A 的四种档位均有成功回读。下面是选择后首次刷新时的上限，单位为瓦。日志没有同步的负载实耗。

| 时间 | HP 档位 | 生效上限 | 驱动报告最大上限 |
|---|---|---:|---:|
| 23:40:33 | Boost | 175 | 175 |
| 23:40:55 | Boost + | 175 | 175 |
| 23:41:24 | 基础 | 95 | 175 |
| 23:41:28 | cTGP | 95 | 175 |
| 23:41:31 | Boost | 150 | 175 |
| 23:44:11 | Boost 刷新 | 175 | 175 |
| 23:44:24 | Boost + | 175 | 175 |

同样的 Boost 档位先后回读 150 和 175 W。固件档位、当时生效的上限和驱动报告的最高值应分别记录。旧版模式稍后出现的服务错误 577 与用户态上限分属不同路径。

### 核对其他功耗接口

新增 [只读 NVML 查询工具](../tools/test-power-paths.ps1)。从项目根目录运行 `.\tools\test-power-paths.ps1`，追加 `-Json` 可保存快照。使用 64 位 Windows PowerShell 5.1 与 PowerShell 7 交叉验证。工具不加载 Nvpwr，不执行设置命令。

| 读取路径 | 621.47 实际结果 |
|---|---|
| NVML 范围查询与 GPU 字段 | 两组结果均为 5 至 175 W，默认 95 W。两组数据来自同一 NVIDIA 驱动 |
| 请求值查询及字段 192 | 均返回 3，当前设备不支持读取请求值。无法确认写入支持 |
| 模块字段 | 返回 3。NVIDIA 的模块指标不覆盖这台 Intel 机器的 CPU 与 GPU 共享预算 |
| 基础功耗 | 字段文档规定的 scopeId 2 返回 2（参数无效）。另用独立功耗枚举中的 3 交叉检查，返回 3（不支持）。两者均未取得有效值 |

依据 [NVIDIA 功耗设置范围](https://docs.nvidia.com/deploy/nvml-api/latest/api/group__nvmlDeviceCommands.html)、[字段定义](https://docs.nvidia.com/deploy/nvml-api/latest/api/group__nvmlFieldValueEnums.html) 和 [NVML 头文件](https://github.com/NVIDIA/go-nvml/blob/main/pkg/nvml/nvml.h)，250 W 超出本机公开 GPU 范围。该结果不能排除其他厂商接口，也无法判定 EC 是唯一限制源。检查时系统报告安全启动关闭，未调整启动设置，未进行安全启动开启状态下的验证。

### 第三方兼容性结论

对当前驱动目录中 32.0.16.2147 的 nvapi64_impl.dll 做离线文件比对，[Prophecy 1.3.0 的匹配规则](https://github.com/bobshmo/Prophecy-Power-Unlocker/blob/7bfabbbf79feb04c5d253be1839440f20253f0e9/src/Nvidia/DriverResolver.cs#L35-L100) 有一个候选。源码将其初始标为未验证。未调用该候选，未导入外部配置，默认验证缓存目录不存在。该版本没有为本机 98.03.84.00.26 提供内置精确配置，项目目录也没有本机 ROM 可供离线核对。候选数量不能验证驱动能接受新的 MAX、平台有额外预算或负载能持续达到目标。

[mVolt 0.51.1 的发布说明](https://github.com/b00nz/mVolt/releases) 提及 621.47 兼容性与平台上限提示。[问题 108](https://github.com/b00nz/mVolt/issues/108) 的设备是另一款笔记本，展示了软件上限与负载实耗可能分离。没有找到 8E9A、2C58、621.47、正常签名策略和安全启动开启同时满足时实测持续 250 W 的记录。下一项可验证的材料是本机原始 VBIOS 的只读副本，可用于离线核对厂商功耗表。该副本本身不代表能够提升功耗。

## 初次调查结论

最值得借鉴的是 OmenCore 对 8E9A 的原厂档位识别，以及 Prophecy 对功耗策略和实测功耗的分开验证。四个仓库都没有提供本机开启 Secure Boot、关闭测试签名、无额外准备且持续达到 250 W 的实测证据。当前没有依据将 233 W 归因于某个固定的 EC 阈值。

| 问题 | 证据与判断 |
|---|---|
| 本项目能否设定 250 W | 本机历史日志有两次成功回读，驱动策略层有证据。 |
| 能否免自制驱动 | HP WMI 能选择固件提供的档位。Prophecy 的 NVIDIA 控制使用已安装的驱动，尚未确认这套驱动与 VBIOS 能接受高于原厂值的请求。 |
| 能否免重启、免准备 | Prophecy 更改 MAX 涉及持久配置、VBIOS 匹配和重启后复核。仅在实时 MAX 已满足要求时，才有讨论直接设置 CURRENT 的前提。 |
| 两个后端能否叠加 | OmenCore 的 NVIDIA 模块移植自 Prophecy，两者控制同一组策略。HP 的共享预算也不能直接加在 GPU 的瓦数上。 |
| 能否稳定达到 250 W | 缺少同一负载时段的实耗、公开上限、限频事件及平台遥测。单次峰值或成功回读都不足以证明。 |

## 本机证据

- 日志 `%ProgramData%\NvpwrControl\nvpwr-control.log` 在 2026-10-01 00:04:06 和 00:15:26 记录了两次 Refresh。OEM 为 175 W，基础值 225 W，动态量 25 W，UPPER、MAX、CURRENT、F7、APPLIED 均为 250 W。记录没有对应时刻的板卡实耗或可确认的 621.47 版本信息。
- [driver.c](../driver/driver.c#L930-L951) 根据策略字段的一致性设置 APPLIED。[power_control.cpp](../app/power_control.cpp#L68-L69) 记录了这些字段。两处均不以实际功耗达到目标作为成功条件。
- 2026-12-31 22:44:42 的启动日志另有服务错误 577，Windows 未能验证此次加载的驱动签名。这解释了该次启动失败，不能解释十月的负载表现。
- 本次 621.47 低负载复测中，22:55:34 至 22:55:37 的 5 条记录显示 GPU 利用率为 0%，实耗约 28 W，公开生效上限在 167.90 至 175 W 间变化，最大上限为 175 W，请求上限显示 N/A。不能据此复现或否定用户此前观察到的约 233 W。[HP 机型规格](https://support.hp.com/cn-zh/document/ish_8109251-8406976-16)列出的原厂 TGP 为 175 W。
- 检查时系统报告 Secure Boot 关闭。没有切换启动设置、启动项目程序、运行第三方程序、压测或更改功耗。

## 仓库快照与源码核对

各仓库在 `references/` 下独立浅克隆，保留当前提交的工作树，不含完整历史。该目录受主项目 .gitignore 排除，未加入统一发布包。下列链接固定在取得的提交上。

| 本地子目录 | 分支 | 版本或日期 | 提交 |
|---|---|---|---|
| Prophecy-Power-Unlocker | main | 1.3.0 | [7bfabbbf79fe](https://github.com/bobshmo/Prophecy-Power-Unlocker/tree/7bfabbbf79feb04c5d253be1839440f20253f0e9) |
| omencore | main | 5.0.6 | [e5f876524cf5](https://github.com/theantipopau/omencore/tree/e5f876524cf51fafce148ba3aada873bf14eb9e8) |
| mVolt | main | 0.51.1 | [0865eb987e7a](https://github.com/b00nz/mVolt/tree/0865eb987e7accfafd3bf56b13094ac45520dcea) |
| OmenHwCtl | master | 2023-11-10 | [b3eda0b93269](https://github.com/GeographicCone/OmenHwCtl/tree/b3eda0b93269fedf329b9d55409d7ff020e956ac) |

### Prophecy Power Unlocker

1. [GpuProfiles.cs 20-24](https://github.com/bobshmo/Prophecy-Power-Unlocker/blob/7bfabbbf79feb04c5d253be1839440f20253f0e9/src/Nvidia/GpuProfiles.cs#L20-L24) 和 [GpuProfiles.cs 89](https://github.com/bobshmo/Prophecy-Power-Unlocker/blob/7bfabbbf79feb04c5d253be1839440f20253f0e9/src/Nvidia/GpuProfiles.cs#L89) 把 2C58 纳入 5090，原厂及参考验证值为 175 W，软件范围上端为 250 W。MAX 档位与 CURRENT 的整数瓦请求采用不同规则。
2. [PowerBackend.cs 67-78](https://github.com/bobshmo/Prophecy-Power-Unlocker/blob/7bfabbbf79feb04c5d253be1839440f20253f0e9/src/Nvidia/PowerBackend.cs#L67-L78) 分别判断驱动和 VBIOS 的就绪状态。[DriverResolver.cs 26-51](https://github.com/bobshmo/Prophecy-Power-Unlocker/blob/7bfabbbf79feb04c5d253be1839440f20253f0e9/src/Nvidia/DriverResolver.cs#L26-L51) 内置精确驱动为 617.14。[VbiosResolver.cs 38-83](https://github.com/bobshmo/Prophecy-Power-Unlocker/blob/7bfabbbf79feb04c5d253be1839440f20253f0e9/src/Nvidia/VbiosResolver.cs#L38-L83) 的内置特例针对 5070 Ti。没有找到本机 621.47 与该 VBIOS 的预验证组合。动态验证仍有可能，不能从设备 ID 推断成功。
3. [PowerBackend.cs 118-173](https://github.com/bobshmo/Prophecy-Power-Unlocker/blob/7bfabbbf79feb04c5d253be1839440f20253f0e9/src/Nvidia/PowerBackend.cs#L118-L173) 的驱动验证执行重复读取，源码与 README 中关于验证时写回原值的说法存在差异。此结论仅限该函数。[PowerBackend.cs 370-429](https://github.com/bobshmo/Prophecy-Power-Unlocker/blob/7bfabbbf79feb04c5d253be1839440f20253f0e9/src/Nvidia/PowerBackend.cs#L370-L429) 修改 MAX 需重启复核。[PowerBackend.cs 487-543](https://github.com/bobshmo/Prophecy-Power-Unlocker/blob/7bfabbbf79feb04c5d253be1839440f20253f0e9/src/Nvidia/PowerBackend.cs#L487-L543) 检查实时 MAX，并明确区分请求被接受、来源回读、公开上限和实际功耗。
4. [PcfUnlock.cs 8-35](https://github.com/bobshmo/Prophecy-Power-Unlocker/blob/7bfabbbf79feb04c5d253be1839440f20253f0e9/src/PcfUnlock.cs#L8-L35) 的基线功能以原厂值为基准，保留已经更高的值。[PcfGpuTester.cs 4-34](https://github.com/bobshmo/Prophecy-Power-Unlocker/blob/7bfabbbf79feb04c5d253be1839440f20253f0e9/src/PcfGpuTester.cs#L4-L34) 的测试会临时写入并恢复，受固件声明的最大值约束。它不属于只读检测，本次未运行。
5. [GpuLoadVerification.cs 20-53](https://github.com/bobshmo/Prophecy-Power-Unlocker/blob/7bfabbbf79feb04c5d253be1839440f20253f0e9/src/GpuLoadVerification.cs#L20-L53) 单独观察负载。按其 5% 容差，稳定目标为 250 W 时，接近目标的门槛为 237.5 W。若有效样本平均值为 233 W，低于该门槛。这个统计规则不能识别限制来源。

### OmenCore

- [ModelCapabilityDatabase.cs 2641-2665](https://github.com/theantipopau/omencore/blob/e5f876524cf51fafce148ba3aada873bf14eb9e8/src/OmenCore.Core/Hardware/ModelCapabilityDatabase.cs#L2641-L2665) 对 8E9A 有独立记录。与本机相同的 CPU、GPU 和 BIOS 上曾验证 WMI 的 Extended3 档位回读。数据库保留 UserVerified=false，禁用直接 EC 风扇控制。第三风扇缺少独立控制与转速验证。
- [HpWmiBios.cs 261-270](https://github.com/theantipopau/omencore/blob/e5f876524cf51fafce148ba3aada873bf14eb9e8/src/OmenCore.Core/Hardware/HpWmiBios.cs#L261-L270) 验证的是 cTGP 和 PPAB 档位。[HpWmiBios.cs 1533-1555](https://github.com/theantipopau/omencore/blob/e5f876524cf51fafce148ba3aada873bf14eb9e8/src/OmenCore.Core/Hardware/HpWmiBios.cs#L1533-L1555) 中 Smart Performance Gain 最多增加 15 W 的 CPU 与 GPU 共享预算，受固件能力限制。无法据此把 233 W 加到 248 W，也没有证据说明这台机器开放了该选项。
- [PowerBackend.cs 123-173](https://github.com/theantipopau/omencore/blob/e5f876524cf51fafce148ba3aada873bf14eb9e8/src/OmenCore.NvidiaPower/Nvidia/PowerBackend.cs#L123-L173) 中的 1.2.9 移植版会重新发送现有请求进行验证，与 Prophecy 1.3.0 的读取验证不同。两者不应同时管理功耗。[THIRD-PARTY-NOTICES.md 3-19](https://github.com/theantipopau/omencore/blob/e5f876524cf51fafce148ba3aada873bf14eb9e8/THIRD-PARTY-NOTICES.md#L3-L19) 说明了同源关系和针对 OmenCore 的授权。[THIRD-PARTY-NOTICES.md 3-11](https://github.com/bobshmo/Prophecy-Power-Unlocker/blob/7bfabbbf79feb04c5d253be1839440f20253f0e9/THIRD-PARTY-NOTICES.md#L3-L11) 也说明上游没有提供统一许可。本次未移植第三方代码。

### mVolt+

远端仅有 main 分支，提交包含 18 个文件，包括图片、项目说明、指南与赞助配置。没有程序源码，无法审计实现。[guide.md 647-675](https://github.com/b00nz/mVolt/blob/0865eb987e7accfafd3bf56b13094ac45520dcea/docs/guide.md#L647-L675) 描述了平台限制提示与 CPU/GPU 共享预算。[guide.md 2083-2094](https://github.com/b00nz/mVolt/blob/0865eb987e7accfafd3bf56b13094ac45520dcea/docs/guide.md#L2083-L2094) 声明兼容性检查覆盖至 621.47，也说明功能按设备和驱动分别判断。该声明不证明本机的 250 W 能力。

### OmenHwCtl

[OmenHwCtl.ps1 18-64](https://github.com/GeographicCone/OmenHwCtl/blob/b3eda0b93269fedf329b9d55409d7ff020e956ac/OmenHwCtl.ps1#L18-L64) 使用惠普 BIOS WMI 接口。[OmenHwCtl.ps1 259-283](https://github.com/GeographicCone/OmenHwCtl/blob/b3eda0b93269fedf329b9d55409d7ff020e956ac/OmenHwCtl.ps1#L259-L283) 的三档组合控制 cTGP 与 PPAB，最高档采用 PPAB 1，OmenCore 在 8E9A 上记录的 Extended3 为 PPAB 2。旧脚本的 Max 不能等同于本机最高档，更不能指定 250 W。[README.md 143-161](https://github.com/GeographicCone/OmenHwCtl/blob/b3eda0b93269fedf329b9d55409d7ff020e956ac/README.md#L143-L161) 中的测试机型为 2022 年 16-b1xxx。

## 如何判断 233 W 的来源

项目附带[只读采样脚本](../tools/observe-gpu-power.ps1)。脚本不启动负载，不调用 Nvpwr，不读取 EC，不修改硬件设置。它调用本机 System32 中的 nvidia-smi，默认采集 GPU 0 的 60 个样本，约每秒一次。数据写入 `artifacts/telemetry`，保留 N/A。旧版驱动可能缺少个别字段。

```powershell
.\tools\observe-gpu-power.ps1 -Samples 60
```

对已有的正常工作负载，选取利用率持续较高、场景一致的时间段，区分一秒平均功耗与瞬时功耗。功耗单位为 W，温度为 °C，频率为 MHz。事件计数器为累计微秒，比较同一次采样中首尾差值，计数器重置后应分段。数据含义见 [NVIDIA SMI 文档](https://docs.nvidia.com/deploy/nvidia-smi/index.html)。

| 同一时段内的现象 | 能支持的判断 |
|---|---|
| 公开上限同步降至约 233 W，软件功耗限制计数增加 | 公开生效的功耗策略收紧。仍需区分平台预算和驱动策略。 |
| 公开上限仍为 250 W，外部功耗制动计数增加 | 出现外部制动信号，单靠该事件无法定位到 EC 或供电部件。 |
| 温度限频计数增加且频率下降 | 热限制参与了降频。不能依靠增加目标功耗解决。 |
| GPU 功耗随 CPU 封装功耗增加而下降，两者之和近似稳定 | 共享预算值得重点核对。需要同一时钟下的 CPU 封装功耗记录，本脚本没有这一传感器。 |
| 上限稳定且没有已知事件，平均功耗仍约 233 W | 尚无充分证据。还需检查负载类型、时钟、测量口径及平台遥测。 |

## 对本项目的影响

[当前启动流程](../app/main.cpp#L643-L663) 在创建界面时尝试启动自制驱动。实现免自制驱动模式的第一步应让只读监控和经确认的 HP 原厂档位独立于该流程。界面宜分别显示设定目标、公开生效上限、平均实耗、峰值和限频原因。任何缺少验证的高功耗能力都应保持不可用。本次仅增加研究记录与独立诊断工具，现有控制逻辑和发布包保持原样。
