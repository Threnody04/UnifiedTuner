# 8E9A F.06 的 GPU 功耗档位与 ACPI 核对

2027-01-01 · 10DE:2C58 · 103C:8E9A · VBIOS 98.03.84.00.26 · NVIDIA 621.47

## 为什么这套配置显示 175 W

本机 Windows 缓存的 DSDT 将设备 0x2C58 映射到 NVXX 4，OMD1 为 0x8E9A103C。沿对应的 SSDT 分支，可以把 [ROM 中的启动默认值](8E9A-F06.zh-CN.md)与 [PCF 交流档位](PCF-621.47.zh-CN.md)对应起来。使用 [NVIDIA nvpcf.h 中的 125 mW 单位](https://github.com/NVIDIA/open-gpu-kernel-modules/blob/f6913565e860631c94879f463d0f3e0a7e7da9e2/src/nvidia/inc/kernel/platform/nvpcf.h#L578-L579)和[偏移量、有符号字段定义](https://github.com/NVIDIA/open-gpu-kernel-modules/blob/f6913565e860631c94879f463d0f3e0a7e7da9e2/src/nvidia/inc/kernel/platform/nvpcf.h#L679-L701)。公开头文件提供格式参考，Windows 621.47 的实际数值另用本机快照复核。

| 计算项 | 本机来源 | 换算 |
|---|---|---:|
| 启动默认 | ROM DefaultMw | 95 W |
| cTGP 增量 | ACBT = 440 | +55 W |
| AC GPU 默认 | 95 + 55 | 150 W |
| AC GPU 最低 | AMIT = 0xFFD8，作为有符号 16 位整数为 −40 | 150 − 5 = 145 W |
| AC GPU 最高 | AMAT = 200 | 150 + 25 = 175 W |

上述推导假定 OGHP 为 1、MODE 低四位为 1 或 4，CTGP 和 DTGP 都为 1，且命中正常查询分支。5 份轻载读数均与三个计算值吻合，驱动最大值和生效上限也都为 175 W。未直接读取运行中的 MODE 等内部变量，不能通过数值反推其唯一取值。150 W 的 ROM 基础 TGP 已与 95 + 55 吻合，不能再次叠加 55 W。

## 哪些设置可能改变结果

| MODE 低四位（OGHP = 1） | ACBT 换算 | AMAT 换算 | AMIT 换算 | ATPP 原始项换算 |
|---|---:|---:|---:|---:|
| 0 | 0 W | +25 W | −5 W | 40 W |
| 1 | +55 W | +25 W | −5 W | 60 W |
| 4 | +55 W | +25 W | −5 W | 155 W |

MODE 1 和 4 的 ATPP 不同，三项 GPU 增量相同。固件还可用非零 OTPP 临时替换 ATPP。没有建立表内 ATPP 与 PCF 读到的 315 W 平台目标之间的精确转换，二者不能直接等同。不应把 315 W 减去任意 CPU 功耗当作 GPU 可使用的上限。当前分支没有显示 250 W 的原厂档位，先前约 233 W 的来源仍未知。

本机 SSDO 的 NPCF 查询路径中，DTGP 等于 1 时把 AMAT、AMIT 传给 MAGA、MIGA。其他值走另一条分支，两项清零并改变禁用标记。由此无法把 DTGP 2 排在 DTGP 1 之上。历史日志有选择 DTGP 2 后上限仍为 175 W 的记录，固件返回值、驱动最终策略和实际功耗仍需分开看。

## HP 档位切换的修正

本机 SSDE 的 GC21/GC22 使用四个字节。前两项是 CTGP、DTGP，第三项对应 DSTA，第四项在 NDID 对象存在时读写 GPSV。SSDO 中 GPSV 初始值为 87，另有路径把它传入 TGPU。没有读到本机当前 GPSV，不能假定当前值就是 87。

原应用把第三项固定为 1，第四项随缓冲区清零。修正后[传输代码](../app/user_power.cpp)在切换和恢复前都先读取四项，拒绝长度异常或档位无法解释的响应。[档位编码](../app/user_power.h)只修改前两项，保持其余两项当时的值。固件仍可能自行调整 DSTA。程序不会猜测或修复过去曾写入的值。界面将旧称 Boost + 改为 DTGP 2。[模拟测试](../tests/user-power.cpp)覆盖四档、非法输入、恢复以及多个 GPSV 值。没有在硬件上写入，现有 dist 未更新。

## 外部资料如何影响判断

- [同主板 F.06 的 5070 Ti 案例](https://github.com/omacom/omarchy/issues/18483)提供了按 PCI 型号区分 NVXX 的思路。其 35 W 增量只适用于它的分支。本机 5090 使用另一个分支。[OmenCore 8D41 的 5090 案例](https://github.com/theantipopau/omencore/issues/181)也记录了 Extended 档不一定较高的现象，机型不同。
- [HP CMI 白皮书](https://h20331.www2.hp.com/hpsub/downloads/cmi_whitepaper.pdf)介绍了 HP_BIOSInteger。本机能枚举该类和 HPBIOS_BIOSInteger 子类的定义，含 IntValue、LowerBound、UpperBound，均缺少 Units、DefaultValue、FactoryDefault、Default。[Prophecy 1.3.0 的扫描代码](https://github.com/bobshmo/Prophecy-Power-Unlocker/blob/7bfabbbf79feb04c5d253be1839440f20253f0e9/src/TppControl.cs)依赖其中一个默认值字段，因此单靠管理员权限无法补足目前这套定义。即使名称含瓦数单位，当前值和下界也不能代替出厂值。普通权限读取 BIOS 实例和 hpqBIntM 实例均被拒绝，不能据此判断实际存在的设置名称。
- Prophecy 的 [HP 自动操作](https://github.com/bobshmo/Prophecy-Power-Unlocker/blob/7bfabbbf79feb04c5d253be1839440f20253f0e9/src/PcfUnlock.cs)用于恢复偏低的基线。本机已达到 [5090 配置中 175 W 的基线](https://github.com/bobshmo/Prophecy-Power-Unlocker/blob/7bfabbbf79feb04c5d253be1839440f20253f0e9/src/Nvidia/GpuProfiles.cs#L89)。250 W 是软件配置值。[逐瓦测试器](https://github.com/bobshmo/Prophecy-Power-Unlocker/blob/7bfabbbf79feb04c5d253be1839440f20253f0e9/src/PcfGpuTester.cs)会实际写入并回读，本轮未运行。未查到相同主板、显卡、驱动与安全启动开启条件下持续 250 W 的可复核记录。

## 复核

在项目根目录运行[只读检查](../tools/test-8e9a-acpi.ps1)。脚本只读系统缓存和本地文件，未调用 ACPI 控制方法。可省略快照参数，仅做静态核对。

```powershell
.\tools\test-8e9a-acpi.ps1 -Snapshot .\artifacts\telemetry\pcf-8e9a-621.47-20270101-013059.json -Json
```

脚本验证 ACPI 长度、校验和及三张表和 ROM 的 SHA-256。表结构按 [UEFI ACPI AML 规范](https://uefi.org/specs/ACPI/6.5/20_AML_Specification.html)核对，仅解析已审阅的常量分支。Windows 缓存槽位、表内容或固件变化会使检查停止。不得将偏移直接套用到其他版本。两版 PowerShell 5.1、7 已分别核对 5 组读数。离线验证 HP 档位可运行 `.\tests\test-user-power.ps1`。

本轮没有改动 BIOS、启动选项、GPU 电源或风扇设置。此前样本显示安全启动关闭。现有证据不足以要求刷写 VBIOS，也无法保证更换 ROM 可以改变平台控制器的行为。
