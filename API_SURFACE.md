# 公开 C++ API 表面

## 身份和边界

- 分发目标为 `vibra::portable`，CMake 目标为 `vibra_portable`；版本以 `CMakeLists.txt` 为准。
- C++17，自有实现不链接原厂 DLL。测试与 `tools` 下的采集、诊断工具不属于已安装 API。
- 不承诺原 SDK 的 COM/vtable、对象布局、导出名或稳定二进制 ABI。兼容性仅针对本文档所述的自有 API 和已定向验证的构建配置。

## 当前公开表面

- **拥有值**：`Bgr24Frame`、`mono8`／`mono_f32` 返回的容器、`DefaultStreamFrame`、`FrameSpectrum128`、`PeriodPublication` 等。
- **调用方状态**：`EngineFrameClock`、`F1xRatioRing128`、`PeriodBiquadState`、`PeriodTrackerState`、`PeriodStatBank100` 和数组输入输出。算法不隐式共享跨调用全局状态。
- **默认 F1X 统计**：只公开固定默认配置的 `f1x_statistics`、可选 `F1xMappedOutputs` 和 `f1x_ratio`。阈值缩放、逐行 ROI、任意系数、关闭局部对比和蓝红中心色差实验分支已退场，不属于可配置入口。
- **默认检测实例**：`DefaultStreamAnalyzer` 和 `TimedDefaultStreamAnalyzer`；构造需要合法的几何和时间输入，由 RAII 管理生命周期。
- **可失败操作**：以 `bool`、`std::optional` 或状态结构报告；构造或独立缓冲分配可能抛异常。各公开头文件是参数、舍入、状态更新和失败后输出状态的权威说明。

## 文档与验收

当前架构、构建、两条生产路线和已知限制见 [README.md](README.md)；线程要求见 [THREAD_SAFETY.md](THREAD_SAFETY.md)。历史逐符号清单、API 调用矩阵及迁移日志不再作为当前接口或验收依据。

Windows 优先验证；Linux 和国产化 Linux 的最终部署尚未验收。生产测量与两个基础 XML 的差距见 [NATIVE_XML_CONTRACT.md](NATIVE_XML_CONTRACT.md) 和 `analysis/` 中相应的当前轮报告。
