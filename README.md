# Vibra 自有可移植检测系统

本目录包含独立 C++17 检测内核、两个命令行驱动、FFmpeg 视频读取和本地 HTTP/页面工作台。它用于自有离线视频上传、实时摄像头流处理、指标和诊断工件导出；不是已经完成的原厂 SDK 替代品。

## 当前入口

- `tools/vibra_video_metrics.py`：离线入口，读取真实视频帧并调用 `vibra_offline_metrics`，输出指标 TSV 和诊断工件。
- `tools/vibra_live_metrics.cpp`：实时入口的常驻标准流桥，由页面／服务管理帧输入和输出。
- `web/server.py`、`web/index.html`、`web/app.js`：本地上传、实时处理和报告页面，使用自有数据目录。
- `src/default_stream.cpp`、`src/f1x.cpp`：默认检测链路。F1X 仅保留固定默认统计核和可选调用方 LUT 输出；页面／API 不再接受实验 F1X 模式，任意系数、ROI 和蓝红中心化等实验分支及其工具、测试目标、诊断向量已清理。

## 构建与验证

Windows 使用已有 VS 2022 Build Tools 环境，按具体目标构建，例如：

```powershell
cmake --build portable/build --config Release --target validate_f1x validate_f1x_engine_stream vibra_offline_metrics
ctest --test-dir portable/build -C Release -R "native_f1x_default_kernel|native_f1x_raw_bgr_stream" --output-on-failure
```

不要求也不执行自动全量构建。原厂 DLL、可执行文件和样本仅作只读对照，不由本库加载或修改。

## 测量输出与限制

当前生产工作台输出自有 `metrics.tsv`、频谱／映射工件、预览图和服务历史；离线上传任务另发布自有内核实测的 `_histH.xml` 及 `histh_measurement.json`。`web/measured_factors.py` 只提供经验候选 `F6.S`、`F9.M`，并明确标记 `native_compatible: false`。它们不是原厂 `_M.xml`。

C++ `_histH.xml` 写出叶已接入自有直方测量与离线上传生产路线，HTTP、哈希清单和页面使用同一发布文件。写出叶只序列化与校验；N/F、cFPS、测量 fps、窗口、类别计数和来源时间由测量快照提供。`histh_measurement.json` 明示它是自有估计器（`native_report_equivalent: false`）；原厂精确累加语义并未被宣称已恢复。`_M.xml` 写出叶仍未接入上述生产路线，不能由候选值、字符串格式器或相关标量猜填。

Windows 为当前实测平台；Linux 与国产化 Linux 的交叉编译、运行、性能和部署验收未完成。离线 `_histH.xml` 已完成自有测量交付；`_M.xml` 与实时路线 XML 验收仍未完成。历史轮次数字、实验分支说明和诊断输出不再保留在本 README；当前结果以对应报告、原始证据和审计工具为准。
