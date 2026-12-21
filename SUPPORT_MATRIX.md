# 当前支持矩阵

版本 0.1.0，Windows 优先验证。本表只列当前保留范围，不把历史全量测试或其它平台结果外推到清理后的源码。

| 范围 | 当前证据 | 边界 |
|---|---|---|
| 默认 C++ 检测内核 | 选定目标在 Windows x64／MSVC Release 编译通过；默认 F1X 统计与原始流回归通过 | 只覆盖已核验默认配置；不包含已退场的 F1X 实验模式 |
| 离线视频与实时桥 | `vibra_offline_metrics` 与 `vibra_live_metrics` 定向构建；真实视频短片段分别通过均匀合成时钟和 `source_pts` 入口 | 仅短片段入口冒烟，不代表长时、所有输入或摄像头硬件验收 |
| 本地页面、HTTP API、报告 | 既有工作台回归通过 | 输出自有指标、预览及经验候选；不是原厂 XML 或原厂报告 |
| C ABI v1 | 保留 C 包装和显式导出声明 | 本轮清理未重新执行旧全量共享/静态矩阵或安装包验收 |
| Linux、国产化 Linux | 未实测 | 可移植源码不等于已支持或已部署 |

明确未完成：原厂 `_M.xml` 的全部测量因子算法、`_histH.xml` 的独立计数上游，以及离线、实时、页面和 HTTP API 对两个基础 XML 的真实生产输出与路线级核验。格式写出叶、隔离参考采集和经验候选不能替代这一验收。依据见 [README.md](README.md)、[API_SURFACE.md](API_SURFACE.md)、[C_API.md](C_API.md)、[NATIVE_XML_CONTRACT.md](NATIVE_XML_CONTRACT.md) 和当前轮报告。
