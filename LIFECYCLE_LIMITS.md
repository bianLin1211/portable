# 非法状态与资源上限（C 组 R09.5，Round 72）

本文件记录已迁移的 `Bgr24Frame`、`DefaultStreamAnalyzer` 与
`TimedDefaultStreamAnalyzer` 的非法状态和过大请求契约；底层数值核已有的
各自非法契约回归仍在原验证器保留。验收范围为公开值类型的可观察拒绝行为，
不是对 C++ 语言层面已结束生命周期的对象再次调用的“拯救”承诺。

## 可观察契约

- 帧必须来自 `Bgr24Frame::copy`：空源、零尺寸、过短/过长字节数、几何乘法
  溢出返回 `nullopt`；无默认构造、无公开裸缓冲构造或手动销毁入口。
- 两个流没有默认构造或“半初始化后调用”的合法路径。非法宽高在取得对象前
  抛出 `std::invalid_argument`；极大但仍能表示成 `size_t` 乘积的尺寸可由
  标准库 `vector` 的容量检查以 `std::length_error` 拒绝，不留下对象。
  `TimedDefaultStreamAnalyzer` 的零/负/非有限频率和非有限基线同样先拒绝。
- `DefaultStreamAnalyzer::reset()` 可在任何有效对象上重复调用且不分配；
  每次均恢复空历史、零帧计数，保留宽高与 taps。重置后的对象以同一确定性
  输入重跑，帧输出逐位等于独立新实例；`analyze_spectrum` 返回 false 并清空
  输出，直至重新积累历史。
- `DefaultStreamAnalyzer::push` 拒绝错误几何、NaN/无穷时间以及不严格递增
  时间，返回 `nullopt`，不改变已接受帧计数/历史，下一条正确帧仍与独立
  参考一致。
- `TimedDefaultStreamAnalyzer::start_engine` 可在零帧时重复播种；已有接受帧
  时拒绝，不改变时钟。非有限启动时间亦拒绝。重复 `reset` 仅清流，保留时钟；
  reset 后可再次播种或继续推进。错误几何/非有限时间戳的 `push` 不改时钟或
  流计数，之后可继续正确处理。

对象析构后任何成员调用都是 C++ 未定义行为，本库没有销毁后仍可查询的句柄、
删除后自动复活或并发访问保障；调用者不得调用已销毁对象。RAII 自动资源
释放、失败时无半成品和无跟踪分配泄漏由 `ALLOCATION_SAFETY.md` 的注入证据
覆盖。未初始化内置缓冲不是合法库对象；调用者拥有的原始缓冲须按各核契约
初始化。

## Round72 实测

标准 C++17 验证器 `tests/validate_lifecycle_limits.cpp` 仅使用公开头，无测试
专用库钩子。MSVC `/O2 /MD /W4 /WX` 实际输出：

```text
PASS lifecycle_limits checks=90 invalid_geometry_rejected=true oversized_rejected=true repeated_reset_idempotent=true reuse_after_reset_exact=true rejected_calls_atomic=true independent_reference_exact=true
```

完整 Windows 脚本退出 0：**62 个程序、128 条 `PASS ` 前缀、加权状态机另一条
独立 `RESULT=PASS`、0 失败**。全新目录严格双链接门禁退出 0：
静态 **62/62**（含新 `lifecycle_limits` #62）、共享 **58/58**，零警告错误设置
`/W4 /WX /permissive- /EHsc`；阶段日志 `unified/explore/c_round71/matrix_lifecycle72/`，
驱动日志 `unified/explore/ci_gate_lifecycle72_matrix.log`（SHA-256
`e171c5e2fbb96ad2fe23dacb4aee4172231c0fe5c24320e3b763718ca364be74`），
机器可读结果 `summary.json`（SHA-256
`c074522c8a3899f4435cdee8a7f6539a9c61cc96bf52917beb795cf55bfcc21e`）。
全量 Windows 日志 `unified/explore/portable_build_lifecycle_limits.log`
（24,870 B，SHA-256 `4f6b65684a10827823aa104954cdb09aa28934e1c626179f253c5c218235aa1a`）。

三架构均补跑 2048 MiB QEMU TCG 客户机（x86_64、AArch64、LoongArch64），实际各 **62/62、128 条 `PASS ` 前缀＋状态机独立 `RESULT=PASS`、0 失败**，均运行本验证器并输出相同摘要。原始日志 `unified/explore/qemu_linux_suite72.log` 93,858 B／`d3773e29d716ce840255b611faf139ec3657731aa1ce5b36b4e34d9376cec68e`；`qemu_aarch64_suite72.log` 79,592 B／`5f5ccd64a13ef980561376a68293311530d209c043f82f3b2eb2d07759a4fc12`；`qemu_loongarch64_suite72.log` 176,920 B／`6af145bf5704c52ab5b74792f312f2b7140dd28d51999627cea3e15145ecc01a`。这些仍是 QEMU TCG 仿真，不是实体硬件。非法输入的拒绝只保证
上述已测 API 和边界，不代表所有底层核的域已穷尽，亦不替代 R08.3 完整对象
生命周期、R10 实时故障恢复、R09.6 sanitizer/长期压力或 R14 性能预算。
