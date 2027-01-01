# 参考项目与分发范围

以下项目用于比对硬件接口、功耗策略或设备控制行为。对照版本及研究背景见 [OMEN 功耗调查](docs/OMEN-POWER-RESEARCH.zh-CN.md)。

- [Prophecy Power Unlocker](https://github.com/bobshmo/Prophecy-Power-Unlocker)
- [OmenCore](https://github.com/theantipopau/omencore)
- [mVolt](https://github.com/b00nz/mVolt)
- [OmenHwCtl](https://github.com/GeographicCone/OmenHwCtl)

此源码快照没有附带第三方仓库副本、Afterburner 安装文件、NVIDIA 驱动包、HP BIOS、显卡 ROM、私钥或原机遥测日志。README 中的 4.1 曲线示例为应用渲染的匿名读数。图形界面通过系统已有组件访问可用接口。旧版 XMG 功能需要另行提供匹配运行环境。

4.1 的接口参考和适配说明见[曲线与功耗指南](docs/TUNING.zh-CN.md)。可选 OSD 对接用户自行安装的 RTSS。未附带 MSI 或 RTSS 的 SDK、安装文件或资产。各商标属于相应所有者。

发布包内的 `NvpwrTest.cer` 是项目开发测试证书的公钥证书。仅旧版可选驱动使用该测试签名。默认用户态无需安装该证书。
