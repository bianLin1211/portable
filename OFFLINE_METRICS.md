# 离线视频指标入口

`tools/vibra_video_metrics.py` 用 FFmpeg 解码真实视频为 BGR24 帧，再经标准输入交给自有 `vibra_offline_metrics`。默认输出逐帧指标 TSV；这是中间数值流，不是原厂报告或医学结论。

```powershell
python -B -X utf8 portable\tools\vibra_video_metrics.py `
  --video report_video\sxt_640x480.avi `
  --output RESULT_TSV `
  --max-frames 24
```

- 默认时钟为 `uniform_synthetic`。`--clock source_pts` 把解码时间戳交给常驻 `vibra_live_metrics` 的计时入口；仅在当前 Windows 和已测试真实样本上验证过短片段。
- `_histH.xml` 只统计自身内核实测的 N/F 直方图。`--histh-max-fps` 与工作台 `--histh-max-fps`（默认均为 `5`）只限制 histH 的来源时间采样率：选首帧，此后距上一选中帧至少 `1/上限` 秒才纳入，`0` 表示不限、每帧都纳入。其余 TSV 指标仍逐帧输出；实际配置、来源帧数、选中/跳过数、选中时间窗口、测量 fps 与 cFPS 写入 `histh_measurement.json` 和任务状态。它是自有估计器的采样口径，不声明等同原厂累加器。
- TSV 含帧号、时间、响应／存活指标、频域是否就绪、ProcDT 的周期发布和 `f5x`、`f6`、`f7`、`f8`、`f9` 等列。未发布周期的行不填有限 F6/F9。
- 页面工作台输出自有 `metrics.tsv`、预览和服务历史；`web/measured_factors.py` 从已发布样本生成经验候选及分窗候选，统一标记 `native_compatible: false`，不是旧 SDK `_M.xml` 的写入器或完整算法。R81 实测的 `F9.M = min(binary32(10 * F6报告sigma), 1.0f)` 已用于 C++ 报告聚合叶和页面的两个 F9.M 候选；候选的 F9 自身 sigma 仍取该路线自己的样本，不能据此称为原生等价。
- R83 的三组算术另作为加性 `report_groups_candidate`（页面、任务状态和历史任务可用）：对自有发布的 F6/F9 正样本对保留最新 28 对，M 使用全部 28 对，M1 使用最早 14 对，M2 使用最新 14 对；各通道按 binary32 计算中值、总体 sigma 与 Vi，F9.M 再按上述上限计算。预热期整对全零或单列零忽略，正样本之后的零使候选显式不可用；重复正样本保留，不套用原生重复抑制假设。该规则仅在原厂样本上取证，自有原始上游不是原生逐位等价，因此仍是非原生候选，不生成 XML。旧尾 14 个 F6 候选保持原样兼容。
- C++ 驱动的可选 `--report-groups-candidate-json FILE` 输出同一三组候选（离线与 stdin 实时入口均支持），原有 TSV 列不变，`--report-candidate-json` 仍只写旧的尾 14 个 F6 候选。未给出新参数时不写新文件。
- 诊断输出不是验收产物。若要继续开发，必须保留默认检测链，分离经验和原生结果，不能以旧派生 F9.M 或相关标量猜填原厂 XML。

当前已完成：离线上传路线由自有测量生成 `_histH.xml`，任务工件可经 HTTP 取回，页面按与哈希校验通过后发布；这只是一条路线的自有测量切片。当前未完成：原厂 `_M.xml` 全部测量因子的真实上游、实时路线生成两类 XML、原厂报告等价性验收。Linux／国产化 Linux 尚未实测。历史轮次实验报告不再作为当前行为依据。
