# Unified Tuner 4.1 中文快捷指南

**首次使用请先阅读 [4.1 用户态指南](docs/START-4.0.zh-CN.md)。** 默认用户态可保持安全启动，无需自制驱动或测试签名。下面的驱动要求和功耗档位仅适用于手动选择的旧版模式。

---

## 一、先看这里（决定你能不能用的三条硬性条件）

### 1. 支持 RTX 50 系与 40 系笔记本显卡

| 机型 | OEM 基座门限 | 可调档位 |
|---|---|---|
| RTX 5050 / 5060 / 5070 Laptop | 恰好 115 W | OEM 115 W + 120–140 W（5 W 步进，实验性） |
| RTX 5070 Ti Laptop | 恰好 140 W | 145–180 W（仅 145/150/160 W 在参考机上实测过） |
| RTX 5080 / 5090 Laptop | 150–175 W | 175–250 W（全部实验性；**250 W 未做负载验证**） |
| RTX 4090 Laptop | 115–175 W | 150–250 W（5 W 步进，实验性） |
| RTX 4080 Laptop | 115–175 W | 150–225 W（5 W 步进，实验性） |
| RTX 4070 / 4060 Laptop | 95–140 W | 120–150 W（5 W 步进，实验性） |
| RTX 4050 Laptop | 75–140 W | 115–140 W（5 W 步进，实验性） |
| 上述 5080/5090 且为兼容的 XMG 平台 | 150–175 W | 250 W（走 XMG 19 目标一致后端，见第七节） |

台式机、30 系及更早、非笔记本 SKU **一律不支持**。

> **40 系内核路径的重要限制**：功耗功能要求 NVIDIA 内核模块通过构建匹配和布局校验。项目中列有 40 系配置，仍需在具体机器上验证。用户态 NvAPI 调参独立于 Nvpwr.sys。

### 2. 一个驱动包含全部已登记版本

`Nvpwr.sys` 按 PE 时间戳和映像大小匹配 NVIDIA 内核模块。未登记的构建会显示 `UNSUPPORTED NVIDIA DRIVER`。在源码根目录用下面的命令查看 [版本表](driver/known_builds.h) 并只读检查本机文件。

```powershell
.\build.ps1 -List
.\adapt-nvidia-driver.ps1
```

适配其他版本请看 [多版本编译指南](docs/BUILD.zh-CN.md)。登记和编译本身不会加载驱动。

### 3. 仅旧版测试驱动的签名要求

`Nvpwr.sys` 是**测试签名的开发驱动**。本项目**不提供、也不会提供**任何绕过驱动签名强制（DSE）的手段。

- 关闭 Secure Boot：在 UEFI/BIOS 里手动关（各品牌按键不同）。
- 开启测试签名：管理员命令 `bcdedit /set testsigning on`，然后**重启**。
- 桌面右下角会出现「测试模式」水印，这是正常现象。

> 这会让整台机器的引导链安全性下降。**如果你不能接受这一点，请不要使用本工具的内核功率功能**——用户态的「高级调参」部分（核心/显存偏移）不依赖 `Nvpwr.sys`，可以单独使用。

---

## 二、需要什么环境

| 项目 | 要求 |
|---|---|
| 系统 | Windows 10 / 11 x64 |
| 权限 | 管理员（GUI 会自己请求提权） |
| NVIDIA 驱动 | 必须是第一节里登记的构建之一 |
| 自行构建才需要 | Visual Studio（含 C++ 工具集）+ Windows WDK + MSVC |

从源码构建和校验（项目根目录）

```powershell
.\build.ps1
.\tests\test-release.ps1
```

完整成品在 `dist\UnifiedTuner-unified-x64-Release.zip`。同目录有解包后的 GUI、CLI、驱动、校验文件和清单。签名状态见 `manifest.json`。调试构建和用户态构建放在 `artifacts\builds\`，旧版发布归档到 `artifacts\history\`。详见 [编译指南](docs/BUILD.zh-CN.md)。

---

## 三、首次安装（三步）

**第 1 步：创建并信任测试证书**（管理员 PowerShell）

```powershell
.\sign-driver.ps1
```

它会创建/复用证书 `CN=NvpwrControl Test Driver 2026`，先导出到 `artifacts\signing\NvpwrTest.cer`，导入到本机「受信任的根证书颁发机构」与「受信任的发布者」，再重建完整签名包。已有可用项目证书时可直接执行 `.\build.ps1 -Signing Required`。

**第 2 步：关闭 Secure Boot + 开启 TESTSIGNING，然后重启**

```powershell
bcdedit /set testsigning on
shutdown /r /t 0
```

（Secure Boot 需在 UEFI 里手动关。）

**第 3 步：验证环境是否就绪**

```powershell
bcdedit /enum "{current}" | Select-String testsigning   # 应显示 Yes
Get-AuthenticodeSignature .\dist\Nvpwr.sys              # 应显示 Valid
```

---

## 四、日常使用

### 图形界面

管理员运行 `dist\UnifiedTuner.exe`。

1. **恢复出厂功率**：按 `Restore OEM`。任何时候不确定状态，先按这个。
2. **查看当前状态**：按 `Refresh`，下方「Technical details」会显示全部读数：状态、OEM 基座、当前上限、解析出的驱动偏移、匹配到的构建，以及 `LowerBoundary` / `MaxSecondary` / `MaxSource0Value` / `Aux28` / `Aux2C` / `PolicyKey` 等只读策略字段。
3. **改功率**：在 `Target power` 下拉里选一个档位，**然后必须按 `Apply`**——只选不改是设计如此，不会生效。
4. **高级调参**（`ADVANCED RTX TUNING`）：填核心/显存偏移等，按 `Apply tuning`。每个可写项都会在写入后**回读校验**，不一致会自动回滚。
5. **`Restart Nvpwr driver`**：重启驱动助手；如果当前不是 OEM 状态，它会**先要求恢复成功**才允许卸载。
6. **`Restart NVIDIA device`**：通过 Windows PnP 禁用/启用显卡，屏幕会黑一下。用于彻底重置 NVIDIA 运行时。

### 命令行

```powershell
NvpwrCtl.exe status                              # 只读，最安全的检查
NvpwrCtl.exe set 5090 200                        # 设为 200 W（按机型改第一个参数）
NvpwrCtl.exe restore                             # 恢复 OEM
```

机型参数：`4050 | 4060 | 4070 | 4080 | 4090 | 5050 | 5060 | 5070 | 5070ti | 5080 | 5090`。

### 调功率的建议顺序（重要）

**不要从原厂上限一步跳到最高档。** 实测中曾出现直跳高目标触发内核 bugcheck 的情况；稳妥做法是**分档上调**：

```text
先 200 W → 确认 status 为 APPLIED → 再 225 W
```

同样地，用 `restore` 时让它一次回到 OEM，不要中间状态来回横跳。

### 超频（提升性能）

功率和频率是两件事，顺序不能颠倒：

1. **先定功率上限**——笔记本 GPU 是功耗墙受限的，不提上限只超频，往往只是更早撞墙。
2. **再调显存偏移**（收益通常最明显、最稳）：从 `+300 ~ +500 MHz` 起，每次 +200，跑负载验证。
3. **再调核心偏移**：从 `+100 MHz` 起，每次 +50。
4. **电压（NVVDD）通常不可调**——多数机型驱动不上报可编辑的电压范围，界面会显示 `N/A`，这不是故障。
5. 每一步都要**压力测试 15–30 分钟**：

```powershell
nvidia-smi --query-gpu=power.draw,power.limit,temperature.gpu,clocks.sm --format=csv
```

出现**花屏/贴图错误**（显存不稳）或**崩溃/黑屏/驱动重置**（核心不稳）→ 退回上一档。

---

## 五、持久化与恢复（最容易误解的一节）

| 动作 | 结果 |
|---|---|
| **关闭 GUI/CLI** | 设置**仍然生效**（驱动是独立的内核组件） |
| **重启系统** | **一定恢复原厂**（策略不持久化，不写磁盘/注册表/固件） |
| **只执行 `sc stop Nvpwr`** | 设置**仍然生效**（卸驱动不会撤销已写入的策略） |
| **系统崩溃后重启** | 自动恢复原厂，不需要额外操作 |
| 切换笔记本厂商控制中心的性能模式 | 可能覆盖本工具的设置（见下一节） |

### 关于 `restore` 的基线（3.0 已改进）

`restore` 需要一份「改动前的原厂值」。驱动在**第一次改动时**捕获它，并且：

- **现在会同时写入注册表**（服务 `Parameters` 键下、`REG_OPTION_VOLATILE`），因此**驱动被卸载重载后仍然能恢复**；
- 重启后该键随策略一起消失，所以不存在「过期基线」被误用的问题；
- 若基线无法验证（NVIDIA 构建指纹或注册表条目不符），`restore` 会**拒绝执行**而不是盲写。

| 动作 | 结果 |
|---|---|
| 关闭 GUI / CLI | 设置仍然生效 |
| 只执行 `sc stop Nvpwr` | 设置仍然生效；**且基线已持久化，重载后依然可以 `restore`** |
| 重启系统 | 一定回到原厂（也是最可靠的兜底） |

> 仍然建议**在停驱动之前先 `restore`**。另外：由 3.0 之前的版本造成的「已抬升但无基线」状态（表现为 `OEM baseline: 0`）无法由软件恢复，**只能重启**。

不确定当前状态时：`NvpwrCtl.exe status` → 显示 `OEM STOCK` 表示已是原厂；`APPLIED` 表示生效中；`MIXED` 表示状态不一致（先 `restore`，不行就重启）。

---

## 六、与其他调参软件的关系（会互相覆盖）

MSI Afterburner、厂商控制中心（HP OMEN Gaming Hub、联想 Legion Space 等）和本工具**写的是同一批 NVIDIA 内核策略字段**，**没有优先级机制，只有「后写入者生效」**：

- Afterburner 通过官方 NVAPI 写入，**会被 VBIOS 上报的上限夹住**（例如 175 W），到不了本工具能达到的数值。
- 厂商控制中心切换性能模式时，可能重写动态加速量等字段，**静默覆盖**你的设置（表现为状态变成 `MIXED`）。
- 本工具写入一次后**不会看护**自己的设置，被覆盖了也不会自动抢回来。

**建议**：要用本工具调功率，就把 Afterburner 的「开机自启/应用配置」关掉；厂商控制中心固定在一个性能模式，不要来回切。**不要两边同时调同一项。**

---

## 七、特殊功能：XMG 250 W（只在特定机器上出现）

250 W 档位**只会在满足全部条件时出现在下拉列表**：NVIDIA 厂商 `10DE`、设备 ID `2C18`（5090 Laptop）或 `2C19`（5080 Laptop）、子系统厂商 `1D05`，且存在兼容的 XMG 运行时。

它走的是**19 个目标的一致事务**（7 个 Core/NVPCF + 6 个 Type07 Entry13 + 6 个 Entry14），每次写入前做比较交换、写入后立即回读，任何一步失败会**反向回滚**。XMG 驱动二进制**不随本项目分发**，需要你自己准备。

**275 W 被有意锁死**：没有一致契约，无法安全推导，界面会明确显示 `LOCKED / CONTRACT NOT ESTABLISHED`。

---

## 八、故障排查

| 现象 | 原因与处理 |
|---|---|
| `Cannot open \\.\Nvpwr` | 没用管理员运行。设备只允许 SYSTEM/管理员访问 |
| `UNSUPPORTED NVIDIA DRIVER` | 你的 `nvlddmkm.sys` 不在已知构建表里。见第一节第 2 条 |
| `PRECONDITION NOT READY` 或 Apply 按钮灰着 | 实际 OEM 基座不落在该机型的窗口内（例如基座是 95 W，而 5080/5090 要求 150–175 W）。这是**有意的 fail-closed**，不是 bug |
| `ABI mismatch` | GUI/CLI 与驱动版本不一致（旧驱动还在运行）。重建并重载驱动 |
| 驱动加载失败 / 服务起不来 | 证书没信任、TESTSIGNING 没开、或 Secure Boot 没关。回到第三节 |
| `MIXED` 状态 | 设置被其它软件/固件部分覆盖。`restore`，不行就重启 |
| 黑屏 / 蓝屏 | 重启即可恢复原厂；然后降低档位，用分档上调的方式重试 |

**日志与诊断**：
- 应用日志：`C:\ProgramData\NvpwrControl\nvpwr-control.log`（自动轮转，上限 4 MB）
- 内核日志：`[NVPWR][INFO/WARN/ERROR]` 前缀，需要内核调试器/DbgPrint 捕获
- 一键收集：管理员运行 `collect-debug.ps1`，会打包日志、服务状态、签名信息、BCD 状态和 `nvidia-smi` 数据，方便反馈问题

---

## 九、安全警告（请认真读）

- 本工具允许**超出笔记本 OEM 电气与散热设计**的功率设定。这可能造成 VRM/供电过载、触发 EC 保护，长期高负载下**损坏硬件**。
- 请确保供电充足（原装电源）与散热良好；注意 GPU 温度。
- 本工具只调用 NVIDIA **已有的**原生设置路径，**不修改 NVIDIA 可执行代码、不写 VBIOS/固件、不写注册表**，所以**不存在永久改坏的可能**——重启一定回到原厂。
- 风险由使用者自行承担。不确定就先 `restore`。

---

## 十、卸载 / 完全还原

```powershell
NvpwrCtl.exe restore                  # 1. 先恢复 OEM（必须在停驱动之前）
sc.exe stop Nvpwr                     # 2. 停止驱动
sc.exe delete Nvpwr                   # 3. 删除服务
bcdedit /set testsigning off          # 4. 关闭测试签名（然后在 UEFI 里重新打开 Secure Boot）
```

再删掉 `dist\` 与项目目录，并在「certlm.msc → 受信任的根证书颁发机构 / 受信任的发布者」里删除 `NvpwrControl Test Driver 2026` 证书。**重启后一切回到原状。**

---

## 附：项目文件速查

| 位置 | 说明 |
|---|---|
| `README.md` | 唯一权威英文文档（逆向工程结论、协议细节、全部技术事实） |
| `app/` | GUI 源码：`main.cpp`（界面）、`power_control.*`（功率编排）、`nvapi_tuner.*`（超频）、`xmg_probe.*`（XMG 后端） |
| `driver/driver.c` | 内核驱动（含已知构建表与签名扫描） |
| `cli/nvpwrctl.cpp` | 命令行工具 |
| `shared/nvpwr_ioctl.h` | 应用与驱动共用的 IOCTL 接口定义 |
