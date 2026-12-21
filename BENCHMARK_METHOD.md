# R14.1 基准方法与初版基线（Round110）

本文固定**默认 BGR24 流**的性能测量口径，并交付可运行的 [benchmark_stream.cpp](tools/benchmark_stream.cpp)。它不提升数值支持等级，也不是目标硬件性能预算（R14.2–R14.6 仍未验收）。

## 口径

- 被测入口仅公开 `DefaultStreamAnalyzer`：每轮新建 `width×height` 实例，依次 `push` 32 张不同内容的 BGR24 owned frame，时间戳从 1.0 s 每次增加 0.04 s。计时包含每帧 `Bgr24Frame` 尺寸读取、亮度转换、F1X、历史/周期状态更新和返回对象，不含预生成输入、分配/释放输入图像和首次进程启动。每轮新分析器的内部分配与析构不在计时区间内；计时包含 STEADY_CLOCK 调用开销。
- 固定两个输入规模：`640×480×3 = 921,600 B/frame`，32 帧热输入 29,491,200 B；`160×120×3 = 57,600 B/frame`，32 帧热输入 1,843,200 B。像素为确定性变化的三通道合成图案，仅用于计时，**不**作为数值金标或真实视频代表性的证明。
- 每规模先完成 2 轮不计时预热；随后每个模式各 7 轮。`warm` 表示不显式驱逐，不保证全部输入驻留缓存；`evicted` 每轮计时前用 33,554,432 B 缓冲区按 64 B 步长写一遍；它只是可复现的软件扰动，不保证 LLVM/CPU 的每级缓存都冷。两模式在各自进程内交替排列，原始各轮不单独保存，仅保存排序后的 min、median、p95、max、mean 和由 median 推出的 Mpx/s。样本少，不把 p95 当尾延迟 SLA；跨进程抖动也未用此初版量化。
- 原生对照口径：未来须由固定版本原厂 SDK 对相同尺寸/帧数的 BGR24 输入执行等价处理序列，分别计时原生入口及 portable，记录调用边界、线程亲和、是否含分配/复制、DLL 散列、编译选项与预热；原生调用尚未执行，本轮数字**只描述 portable**，不作原生加速比。二进制/版本变化、配置变化或阈值变化都须重新取基线。

## 重建与运行

```powershell
cmd /c 'call "D:\softWare\VSBuildTools2022\VC\Auxiliary\Build\vcvars64.bat" && cl /nologo /std:c++17 /EHsc /O2 /MD /W4 /WX /permissive- portable\tools\benchmark_stream.cpp /I portable\include /Fe:benchmark_stream.exe /Fo:benchmark_stream.obj /link portable\build\Release\vibra_portable.lib'
.\benchmark_stream.exe 7 2 640 480 32
.\benchmark_stream.exe 7 2 160 120 32
```

构建须使用 x64 原生 Release 工具链；当前证据链接到本工作区当时已有的 `portable/build/Release/vibra_portable.lib`（1,776,128 B，SHA-256 `bb8188a62f86e935b1b8e56ee278245cb0f63135f00554e9a1e17f1f181ed551`），不是重新构建的安装包。编译退出 0、无诊断，原实验 `.obj` 已清理。环境仅能取得 `PROCESSOR_IDENTIFIER=Intel64 Family 6 Model 154 Stepping 3, GenuineIntel`、20 逻辑处理器、Windows AMD64；未采集 CPU 型号/频率、内存配置、虚拟化/电源计划等，不能据此给目标平台承诺。

## Round110 原始结果（同一主机，各两次调用）

| 规模 | 模式 | median µs/32帧 | min µs | p95=max µs | mean µs | median Mpx/s |
|---|---|---:|---:|---:|---:|---:|
| 640×480 | warm | 97356.200 | 94812.700 | 98606.800 | 97079.829 | 100.9735 |
| 640×480 | evicted | 97361.100 | 96412.700 | 99458.600 | 97469.700 | 100.9685 |
| 160×120 | warm | 5968.900 | 5624.500 | 6234.900 | 5902.914 | 102.9335 |
| 160×120 | evicted | 5850.800 | 5534.400 | 6030.300 | 5805.014 | 105.0113 |

这是初版方法可执行的实测记录，不是质量保证或速度承诺。七轮不足以判定稳定尾延迟，显式驱逐未显示一致减速；不得用这些单机合成数字替代 R14.2/R14.3/R14.6 的正式吞吐、资源或预算验收。证据目录 `unified/explore/c_round110/` 保留源码运行两日志、编译日志和 host 环境记录；运行日志散列见工程 README。R14.1 记录为**方法基线已建立（仅默认流、初版）**，其未覆盖的原生对比、更多模式与资源测量继续列在后续项。
