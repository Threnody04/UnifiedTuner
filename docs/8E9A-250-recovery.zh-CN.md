> **历史记录**　公开副本已移除设备实例标识，原机专用恢复脚本已禁用。请勿把下文当作通用恢复步骤。

# 8E9A 临时 MAX 250 W 回退

只适用本机 HP 8E9A、F.06、RTX 5090 Laptop、621.47。回退目标是恢复 Windows 中原先无覆盖的状态。此操作不会重启、写入固件或在当前会话内更改 GPU 的运行上限。旧版 200 W 工具不处理 250 W。

## 进入 Windows 或安全模式后

停止负载。在项目根目录使用管理员身份的 64 位 Windows PowerShell，先运行 `.\tools\recover-8e9a-250.ps1 -Action Check`。

- 仅当 Configuration 为 Exact250 时，运行 `.\tools\recover-8e9a-250.ps1 -Action Restore250`。仅删除匹配的 250 W 单项。再次 Check 应为 Absent。任务不可用时，手动恢复不依赖任务计划服务。
- 若已是 Absent，无需再删除任何项。开机任务 Nvpwr-8E9A-250W-Recovery-v1 返回 0 表示已清除，10 表示执行时没有覆盖项。检查 LastRunTime 对应这次开机。若有其他返回码或检测到未知状态，请先停止测试。
- 清除后当前加载的 MAX 仍可能为 250 W。请在确认无覆盖后重启，再运行 `.\tools\check-8e9a-250.ps1`，分别核对 LoadedMaxW、Baseline175 和 PCF、F7、执行上限。驱动完全重新加载且没有其他更改时，预期为原厂 175 W。
- 无法正常启动 Windows 时，自动任务可能未运行。优先通过 Windows 恢复环境进入安全模式，避免盲目删除驱动项。

### 仅在 WinRE 中进行的离线恢复

供熟悉注册表的维护人员使用。该路径未经真实故障演练。使用恢复环境命令提示符的 regedit，选中 HKEY_LOCAL_MACHINE，选择“文件 → 加载配置单元”，从**确认过的离线系统卷**打开 `Windows\System32\config\SYSTEM`，临时命名为 `OmenOffline`。WinRE 中系统卷的盘符可能变化。先在离线状态备份此配置单元。不要操作恢复环境自身的 SYSTEM。

- 在 `HKLM\OmenOffline\Select` 核实 Current 和 Default。此机采样时两项均为 1，对应 ControlSet001。两项不一致或与记录不符时停止。
- 在 `ControlSet001\Enum\PCI\VEN_10DE&DEV_2C58&SUBSYS_8E9A103C&REV_A1\REDACTED_LOCAL_DEVICE` 确认 Service 为 nvlddmkm、Driver 为 `{4d36e968-e325-11ce-bfc1-08002be10318}\0002`。仅适用原机原 BIOS F.06 和同版本驱动。
- 在 `ControlSet001\Control\Class\{4d36e968-e325-11ce-bfc1-08002be10318}\0002` 确认 ProviderName 为 NVIDIA，DriverVersion 为 32.0.16.2147，MatchingDeviceId 为 `PCI\VEN_10DE&DEV_2C58&SUBSYS_8E9A103C`。不能存在其他 romOverride 开头的值或 vbios 项。
- 只有当 romOverride00 为 REG_BINARY，全部 14 字节恰为 `00 00 00 00 00 36 7B 05 00 04 90 D0 03 00` 时，才单独删除 romOverride00 并确认其消失。任何差异均停止，不能把 180 W、200 W 或其他配置视为 250 W。无论是否修改，选回 OmenOffline，使用“文件 → 卸载配置单元”。卸载失败时不要继续改动。恢复后按上文复核。
