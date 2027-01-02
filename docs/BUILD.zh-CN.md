# Unified Tuner 多版本驱动编译指南

4.6.2 构建时使用 Windows .NET Framework 4.8 的 x64 csc.exe 编译 app/CpuSdk.cs 并运行 --selftest。构建机无需安装 XTU。发布必须随附 CpuSdk.exe。适配机可在管理员 Windows PowerShell 运行 tools/test-cpu-sdk.ps1 枚举 XTU 并查询 HP GetPowerData，结果在 artifacts/tests/cpu-sdk/probe.txt。先保存 XTU 工作并退出客户端，保留服务运行。诊断不请求功耗或重启。

4.3 默认启动用户态。GUI 编译需在 Visual Studio 的 C++ 桌面开发组件中安装 x64 ATL。默认模式和旧版模式共用同一 EXE。详见 [使用说明](START-4.0.zh-CN.md)。

运行 `.\tests\test-user-power.ps1` 验证功耗范围、供电检查、恢复与设备切换。添加 `-ReadOnlyProbe` 会读取 NVML 与匹配机型的 HP WMI。模拟测试和只读探测都不调用设置命令。

项目编译的是自有的 `Nvpwr.sys`、图形界面和命令行工具。每次完整构建只生成一个 x64 驱动，包含 [版本表](../driver/known_builds.h) 中的所有记录。运行时按 NVIDIA 内核模块的 PE 时间戳和映像大小匹配，再检查特征和字段布局。未登记或布局不符的构建会被拒绝。

## 在项目根目录编译

旧版仍从 dist 运行时，可执行 `.\build.ps1 -Configuration Release -KeepDist`。这个选项把完整包放在 `artifacts\builds\<构建编号>`，保留运行目录。

使用 Windows PowerShell 5.1 或 PowerShell 7。常规编译无需安装服务、调整系统启动设置或重启显卡。

```powershell
# 查看全部已登记版本
.\build.ps1 -List

# 查看本机型号与运行中的驱动版本
nvidia-smi.exe --query-gpu=name,driver_version --format=csv

# 只读检查本机 NVIDIA 文件
.\adapt-nvidia-driver.ps1

# 构建统一 Release，要求本机检查通过且有可用的项目测试证书
.\build.ps1 -CheckCurrent -Signing Required

# 独立复核发布目录与 ZIP
.\tests\test-release.ps1
```

本次构建使用 `.\build.ps1 -CheckCurrent -Offline -Signing Required`。本机为 RTX 5090 Laptop，驱动文件版本 32.0.16.2147 对应 621.47。已有依赖缓存时可加 `-Offline`。新机器首次还原依赖时去掉此参数。

| 需要的操作 | 命令 | 结果 |
|---|---|---|
| 交叉编译全部登记版本，无需本机安装对应 NVIDIA 驱动 | `.\build.ps1` | 完整 Release，自动寻找已有测试证书 |
| 已有依赖缓存，要求成功签名 | `.\build.ps1 -Offline -Signing Required` | 证书或工具缺失时停止 |
| 调试构建 | `.\build.ps1 -Configuration Debug` | 独立输出到 artifacts/builds，不刷新 dist |
| 只构建 GUI 和 CLI | `.\build.ps1 -UserModeOnly` | 不使用 WDK，输出到 artifacts/builds |

### 编译环境

- Windows x64、Visual Studio 或 Build Tools，含 MSBuild、MSVC C++ 桌面开发组件及 Windows SDK。此机使用 Visual Studio 18 Community。
- 内核项目需要 `WindowsKernelModeDriver10.0` 工具集。项目指定 Windows 目标平台 10.0.28000.0，NuGet 依赖为 Microsoft.Windows.WDK.x64 10.0.28000.2526 和 Microsoft.Windows.SDK.CPP.x64 10.0.28000.1721。
- 签名使用 Windows SDK 的 x64 SignTool 和当前用户个人证书库中带私钥的 `CN=NvpwrControl Test Driver 2026`。默认 `Auto` 找不到证书或工具时会警告，可用 `-Signing Off` 构建未签名版本。未签名成品不会覆盖带测试证书的 dist。普通构建不会新建证书或修改信任库。
- `sign-driver.ps1` 是独立的管理员初始化脚本，会改变本机证书信任并重新构建。有现成证书时无需运行。

## 登记其他 NVIDIA 版本

已登记的版本随每次完整构建自动编入。不同版本无需各建一个工程，也无需反复切换本机 NVIDIA 驱动。

### 本机刚升级

```powershell
.\adapt-nvidia-driver.ps1
# 仅在静态检查通过且报告 NOT LISTED 时登记
.\adapt-nvidia-driver.ps1 -Apply
git diff -- driver/known_builds.h
.\build.ps1 -CheckCurrent -Signing Required
```

### 使用其他版本的离线文件

将下面路径换成从对应 NVIDIA 安装包取得的原始 x64 文件。显式传入文件时，脚本读取文件自身的版本，避免把本机版本写到离线记录上。

```powershell
$image = 'D:\NVIDIA\617.42\Display.Driver\nvlddmkm.sys'
.\adapt-nvidia-driver.ps1 -DriverPath $image -Tag 617.42
# 新版本检查通过且需要登记时，使用该文件实际版本
.\adapt-nvidia-driver.ps1 -DriverPath $image -Tag 617.42 -Apply
.\build.ps1 -Signing Required
```

`-Tag` 用于核对预期版本。重复登记相同指纹不会增加记录。可以依次登记多个版本，最后只编译一次。若显示 INCOMPATIBLE、匹配不唯一、标签冲突或布局变化，停止登记并检查版本来源及代码。不要手工猜测偏移。旧版静态检查覆盖五项特征、全局引用和四项布局。621.47 使用独立的精确指纹，并多检查 GPU 表和策略查询两项特征。静态检查不能证明实际硬件稳定性。

## 文件与回退

| 位置 | 内容 |
|---|---|
| `dist/UnifiedTuner-unified-x64-Release.zip` | 唯一的完整发布包，内含同一批次的 GUI、CLI、驱动、辅助脚本、清单及签名时导出的公钥证书 |
| `dist/manifest.json` | 项目版本、构建 ID、全部 NVIDIA 指纹、签名状态、文件大小和 SHA-256 |
| `dist/SHA256SUMS.txt` | ZIP 的 SHA-256 |
| `artifacts/logs/<构建ID>/` | 该批次的 driver.log、app.log、cli.log |
| `artifacts/history/<构建ID>/` | 本次发布前的完整 dist，可用于查找上一版 |
| `artifacts/work/<构建ID>/` | 隔离的编译目录，成功后自动移除，失败时保留排错 |
| `artifacts/legacy/`、`references/`、`docs/history/` | 旧中间文件、参考项目、历史说明，均不参与构建 |

每次编译从源文件开始。发布前检查驱动类型、所有版本标签与指纹、证书、清单和 ZIP 内容，成功后再切换目录。请将个人文件放在 dist 外。旧发布会保留，不自动删除。若需要取回旧版，应按完整目录取回，避免将旧 SYS、CAT、INF 或 CAB 与新文件混用。替换磁盘文件不会自动切换已加载的服务。

## 排查与验证边界

- 找不到 WDK 时，默认构建会单独生成用户态包并返回 2。指定 `-CheckCurrent` 或 `-Signing Required` 会直接报错。检查 VS 的 x64 工具集和本机 NuGet 缓存。
- 本次在隔离环境遇到 LNK1101，改用本机正常用户环境和同一套 MSBuild 后成功。先检查当前进程是否可以访问 MSVC 的链接及 PDB 服务。
- 若发布目录被占用，先看日志和暂存目录。构建脚本不会停止已运行的程序或服务。
- 统一包包含 616.92、617.14、617.42、617.78、621.47。621.47 和 617.78 的本机文件已分别通过静态检查，其他三个版本沿用既有记录。没有安装或加载新驱动，也没有写入功耗或做负载测试。
- 状态接口升到 ABI 10。请整包使用 GUI、CLI 和驱动。旧服务若仍加载 ABI 9，界面会报告版本不符。磁盘上的新文件不会替换内存里的旧驱动。
- 完整 Debug 和 Release 的三个工程均为 0 警告、0 错误。没有禁用 C6320。测试签名通过只代表本机验证结果。

## 异常与回滚诊断

[中文版界面预览](ui-preview.zh-CN.png) 使用模拟数据。运行诊断区和 CLI 会分别显示读取故障、上次应用或恢复的结果、原始 SEH 异常码及回滚结果。读取失败时不使用部分读出的数据。正常调用失败时，驱动在回滚前重新核对对象身份。写入中发生指定的内存异常时不再沿用故障对象自动重试。恢复未确认或回滚失败会阻止后续应用，直至重新验证恢复。

运行 `.\tests\test-policy.ps1` 可在用户态模拟故障、验证锁释放和回滚状态。测试共用实际请求处理代码，无需加载驱动。过滤器只处理访问冲突、页读入错误、数据未对齐和保护页异常。其他异常继续交由系统处理。模拟测试无法保证内核对象生存期或硬件稳定性。
