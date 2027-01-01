# 8E9A / 621.47 功耗上限候选方案与只读验证

2027-01-01 · HP 8E9A F.06 · RTX 5090 Laptop · VBIOS 98.03.84.00.26

## 当前判断

现有 Windows 驱动对外公布的最大值是 **175 W**。找到了两种第三方软件描述的 Windows 持久配置方案，尚未在这台机器上验证更高上限。没有实机证据表明曾在安全启动开启、测试签名关闭、没有自制驱动的条件下持续达到 250 W。原有 233 W 观察无法归因于 EC。

### 候选方案一　Prophecy 1.3.0

- [项目说明](https://github.com/bobshmo/Prophecy-Power-Unlocker/tree/7bfabbbf79feb04c5d253be1839440f20253f0e9)称 NVIDIA 控制依靠已安装的显卡驱动，无需自制未签名驱动或测试签名。该声明没有证明安全启动开启时本机可用。HP Victus 的附加功能也不能直接套用到 OMEN。
- [功耗后端](https://github.com/bobshmo/Prophecy-Power-Unlocker/blob/7bfabbbf79feb04c5d253be1839440f20253f0e9/src/Nvidia/PowerBackend.cs#L370-L430)将显卡最高值 MAX 的持久配置与运行时目标 CURRENT 分开。前者依赖 ROM 匹配和一致性校验，涉及 Windows 中的持久设置和重启。[运行时目标](https://github.com/bobshmo/Prophecy-Power-Unlocker/blob/7bfabbbf79feb04c5d253be1839440f20253f0e9/src/Nvidia/PowerBackend.cs#L496-L540)依赖单独的驱动验证，并受重新加载后的实时 MAX 约束。只保存配置不能证明上限已经改变。
- 本机已有[原始 ROM 核对记录](8E9A-F06.zh-CN.md)。对选中的传统 PCI 映像记录，按照[该版本的评分函数](https://github.com/bobshmo/Prophecy-Power-Unlocker/blob/7bfabbbf79feb04c5d253be1839440f20253f0e9/src/Nvidia/VbiosResolver.cs#L445-L458)手工复算为 45 + 15 + 15 + 10 + 5 + 5 + 5 = 100 分。分数体现格式和数值自洽程度。它不代表兼容概率、刷写许可或 250 W 的安全性。整包导入还有不同的设备匹配规则。
- README 对驱动验证的描述与[该提交的实现](https://github.com/bobshmo/Prophecy-Power-Unlocker/blob/7bfabbbf79feb04c5d253be1839440f20253f0e9/src/Nvidia/PowerBackend.cs#L118-L177)有差异。实现重复读取板卡数据并可保存信任缓存。本次没有运行第三方程序、调用其内部传输函数或创建信任记录。只复核了其中可独立查询的板卡数据。不能将软件的“验证完成”视为确认可写。
- 对当前 PnP 显卡对应的驱动配置仅检查名称和版本。两处版本均为 32.0.16.2147，匹配的 ROM 覆盖项数量为 0，未见默认验证目录。此结论限于本次查询位置。尚无从判断驱动是否接受更高的 MAX。

### 候选方案二　mVolt+

[发布说明](https://github.com/b00nz/mVolt/releases)提及 621.47，[使用指南](https://github.com/b00nz/mVolt/blob/0865eb987e7accfafd3bf56b13094ac45520dcea/docs/guide.md#L1761-L1782)说明设置保存在 Windows，需重启显卡或系统，设置会跨重启保留。当前项目仅有说明文档，未审计二进制。其他型号的[问题 108](https://github.com/b00nz/mVolt/issues/108)中软件读数高于 175 W，负载实耗仍停留在 175 W。[问题 96](https://github.com/b00nz/mVolt/issues/96)也报告平台总预算没有随配置同步提升。这些案例用于设计验证，不能推断本机必然出现相同结果。

### 原厂途径

[HP 同型号规格](https://support.hp.com/cn-zh/document/ish_8109251-8406976-16)列出的 GPU TGP 为 175 W。[整机宣传页面](https://www.hp.com/us-en/gaming-pc/laptops/2026-hyperx-omen-max16-intel.html)标注的 TPP 针对整机，不能算作独显承诺。[NVML 功耗设置接口](https://docs.nvidia.com/deploy/nvml-api/latest/api/group__nvmlDeviceCommands.html)要求目标位于设备报告的范围内。本机 nvidia-smi 的 Adaptive TGP 查询明确返回不支持，电源平滑和工作负载配置的请求及执行项均为 N/A。参见[本机 ACPI 分析](8E9A-ACPI.zh-CN.md)。

## 新增读数

[只读工具](../tools/test-8e9a-requests.ps1)按 [NvAPIWrapper 功耗百分比结构](https://github.com/LenovoLegionToolkit-Team/NvAPIWrapper/blob/77f074d6bb7f58d90dfe65cf3bf8e4ac9ceb6015/NvAPIWrapper/Native/GPU/Structures/PrivatePowerPoliciesInfoV1.cs)、[Prophecy F7 解码](https://github.com/bobshmo/Prophecy-Power-Unlocker/blob/7bfabbbf79feb04c5d253be1839440f20253f0e9/src/Nvidia/F7ContributionReadback.cs)和[板卡范围核对](https://github.com/bobshmo/Prophecy-Power-Unlocker/blob/7bfabbbf79feb04c5d253be1839440f20253f0e9/src/Nvidia/ReadOnlyTransportValidation.cs#L23-L40)读取已知字段。使用社区记录的私有查询格式，限制到上述硬件组合及驱动版本。没有功耗写入操作。

最终三次本机快照（原机资料未随附）由 PowerShell 7、Windows PowerShell 5.1、PowerShell 7 依次采集。每项查询按顺序执行，未开始压力测试。早期 015123 样本含 PowerShell 5.1 空对象序列化问题，以最终样本为准。

| 查询 | 三次结果 | 解读 |
|---|---|---|
| 板卡最低 / 默认 / 最大 | 5 / 95 / 175 W | 与原始 ROM 一致 |
| nvidia-smi 最大 / 当前生效 | 175 / 175 W | 本次查询时的策略上限 |
| 板卡 F7 | 3 条中唯一匹配，175000 mW | 来源候选值，无从确认写入者 |
| 客户端 F7 | −104 | [NVAPI_NOT_SUPPORTED](https://docs.nvidia.com/nvapi/group__nvapistatus.html)，不能代填板卡值 |
| 客户端 F8、FE | 0xFFFFFFFF | 按参考项目作为释放标记，没有可用瓦数 |
| 百分比范围和目标 | 有效位 0，两个计数均为 0 | 调用成功但未取得可调档位 |

在项目根目录运行以下两项检查。第一项只用模拟数据，第二项查询系统驱动并核对现有 ROM。省略 `-CompareRom` 可以只查询驱动。

```powershell
.\tools\test-8e9a-requests.ps1 -SelfTest
.\tools\test-8e9a-requests.ps1 -CompareRom -Json
```

## 下一步判断标准

1. 本机当前的安全启动读数为关闭，不能声称已满足目标环境。未更改安全启动或测试签名设置。
2. 实机验证候选方案需要确认具体工具、可恢复性、配置修改范围和重启窗口。未经用户明确同意不进行。保存前应核实原始配置、恢复入口和显示故障时的恢复办法。即使暂不提高 CURRENT，重启后 Windows 载入新策略也可能改变实际功耗。
3. 如果重启后板卡最大值及驱动公开上限仍为 175 W，就没有确认突破上限。若两处不一致，应停止并检查。不可把配置文件、单一 F7 或界面数字当成成功。若最大值提高，还需另行确认生效上限、PCF 以及持续负载表现。未验证上限时不提高运行目标。
4. 没有证据要求刷写 VBIOS。未改固件、驱动配置、硬件功耗、启动策略或 dist。用户态程序已通过模拟测试和独立 Release 编译，实际读写为分开的 WMI 调用，无法保证硬件并发原子性。
