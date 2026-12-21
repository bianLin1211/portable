# 分配失败与恢复契约（C 组 R09.4）

本文记录 `vibra_portable` 的已测试动态分配边界。它是 C++17 值类型库的**异常安全契约**，不是内存分配器的形式化证明，也不是完整 SDK 的错误报告／重试协议。R09.4 的验收对象是库自己发起的动态分配；调用者在调用前构造输入时发生的失败不属于库内回滚，无法成功 `new`、`new_handler` 重试或操作系统强制终止进程也不在可恢复保证内。

## 1. 哪些接口可能抛 `std::bad_alloc`

| 入口 | 库内分配阶段 | 失败时调用者能看到什么 |
|---|---|---|
| `Bgr24Frame::copy` | 返回帧的像素 vector | 返回的 `optional` 不持有帧；源帧不变 |
| `Bgr24Frame::mono8` | 返回的单通道 vector | 抛异常，没有交付部分结果；源帧不变 |
| `Bgr24Frame::masked` | 返回的掩码结果 vector | 抛异常，没有交付部分结果；源帧和蒙版不变 |
| `Bgr24Frame::mono_f32` | 中间灰度 vector、拓宽后的浮点 vector | 两阶段之一失败均抛异常，无半成品返回；源帧不变 |
| `DefaultStreamAnalyzer(width,height,taps)` | 构造实例的上一灰度缓冲 | 构造未完成，不会得到半初始化对象；实参按值传入，无外部状态被改 |
| `DefaultStreamAnalyzer::push(frame,timestamp)` | F1X 内部灰度、拓宽浮点两阶段 | 异常向上传播；分析器历史/发布/环等状态保持失败前版本，可继续喂正确输入 |
| `TimedDefaultStreamAnalyzer(width,height,taps)` | 内嵌默认流的构造 | 构造未完成；不暴露仅初始化一半的时钟/流对象 |
| `TimedDefaultStreamAnalyzer::push(frame,ticks,timestamp)` | 内嵌流的两阶段分配 | 异常向上传播；时钟和流均保持失败前版本，不提交本次 ticks/timestamp |

`std::vector` 扩容或构造可能经全局 `operator new` 抛 `std::bad_alloc`。这张表只列举用于确定性注入的公开入口；没有把每一个内部辅助分配错误地算作独立 API。输入帧已经是调用者拥有的有效对象，`const Bgr24Frame&` 不取得其所有权，也不会被修改。析构、`noexcept` 的状态推进、只读 FFT／查表和发票式 `reset` 不进行库内动态分配，不在本项注入范围内。

## 2. 失败后的保证

- **容器输出：** 函数通过返回值交付新结果。分配失败时没有结果交付，原输入仍可读且内容不变；调用者可以用同一输入重试。返回 `std::optional` 的复制失败不会返回一个截短帧。
- **流式入口：** 分配在提交新一帧之前完成。失败后的分析器不是“已记下时间戳/环位置但数值没算”的状态；输入校验拒绝与分配异常是不同路径，前者返回空 `optional`，后者由 `std::bad_alloc` 报告。
- **构造失败：** 已完成的成员按 C++ 规则析构，调用者没有可继续操作的 victim 对象。随后用同一配置新建实例是受支持的恢复方式。
- **捕获式整数核：** `mark_zero_neighbor_i32`、`retain_horizontal_segment_endpoints_u32` 和 `erase_nonzero_with_zero_neighbor_i32` 为内部快照分配失败捕获异常并返回 `false`，不修改输入。它们契约是 `noexcept`，所以不会将 `bad_alloc` 抛出。其中前两个使用内部私有快照，不是通用分配器接口。

泄漏检查只指验证器替换分配器所跟踪的存活计数，不是 OS 级全进程内存跟踪。验证覆盖顺序重试、失败前后逐位状态比较、构造失败后重建和输入不变；不承诺任意异步异常、信号、其他异常类型或多个线程同时触发分配器的行为。多实例与线程边界见 [THREAD_SAFETY.md](THREAD_SAFETY.md)。

## 3. 实际注入方法与证据

标准库测试 `tests/validate_allocation_recovery.cpp` 仅替换 MSVC 测试可执行文件的全局 `operator new`／`operator new[]`（带大小的 `delete` 配对），用原子计数控制“下一个分配抛 `std::bad_alloc`”。这不需要库内开关、回调或算法改动。异常观察、对象析构和断言放在解除注入之后，避免日志/测试断言本身的分配掩盖原故障。

最终 Windows MSVC `/O2 /MD /W4 /WX` 实测输出：

```text
PASS allocation_recovery allocating_entry_points=8 allocation_stages=11 injected_failures=39 successful_recoveries=23 checks=306 live_allocations_zero=true caller_inputs_unchanged=true strong_state_verified=true
```

解释口径：

- 8 是独立公开入口，11 是这些入口在一次确定性调用中的分配阶段（两阶段入口以中间灰度与拓宽分开计）。
- 39 是实际触发并被观测的分配失败注入事件；不是 39 个函数。23 是成功达成可观测恢复断言的次数，其余注入同样必须满足异常／无半成品等契约，不能把不同计数混为一个“成功恢复率”。
- `checks=306` 是该验证器执行的具体断言计数；`strong_state_verified`、`caller_inputs_unchanged` 和最终 `live_allocations_zero` 分别对应流状态保持、输入所有权隔离和跟踪分配归零。默认流／带时钟流使用相同配置的独立实例产生参考帧，失败尝试前后与恢复后逐帧逐字段比较；测试不把已经运行过的参考实例误当 victim。

此前的确定性分配测试继续保留：`validate_upstream_nonzero_erosion` 注入其 `nothrow` 工作区失败，`validate_upstream_zero_neighbor_mark` 与 `validate_upstream_neighbor_pruning` 注入内部 vector 快照失败，均检查返回 `false` 和输入不变。它们只登记在静态 CTest；新统一验证器同样仅静态登记。原因是 Windows 共享 DLL 的库分配使用独立 CRT，不能由可执行文件的全局 `operator new` 截获；这不表示共享库的分配契约被验证为失败，也不应伪造一个截获成功的结果。共享目标仍能编译、安装和运行无注入的数值／工程回归。

## 4. 复现和适用范围

```powershell
portable\build_windows.cmd
portable\build\validate_allocation_recovery.exe
```

CMake 静态 Release 树登记 `allocation_recovery`；共享树不登记这一条注入用例（因此静态 61、共享 57，而验证器源和程序总数仍是 61）。Linux 交叉／QEMU 运行同一份纯标准库测试，用客户机里的分配器验证实际路径；它不执行 Windows 原生 DLL 捕获，也不把 QEMU 当实体硬件。整个 SDK 的其他功能缺口仍见 [C_MIGRATION_BACKLOG.md](../C_MIGRATION_BACKLOG.md)。

## 5. Round71 复现实测

- **Windows 全量脚本：** `build_windows.cmd` 退出 0；日志 `unified/explore/portable_build_allocation_recovery.log` 24,461 B、SHA-256 `8aa765f050775bfe4af3aeb972a5931185b172f8ef6b494d2bd3df4e57e0314c`，395 行、127 条 `PASS ` 前缀、零失败，并有加权状态机的独立 `RESULT=PASS`。新验证器 exe 65,536 B／`4303c9c66f8f42a088460e6081ed16bd27b675dddca4c46261f13a123180060e`。
- **严格双链接门禁：** 从新的 `unified/explore/c_round71/matrix` 目录运行，静态 61/61、共享 57/57，退出 0；两棵树的编译与链接严格选项下没有诊断，JUnit 检查分别输出 `CI_JUNIT_OK tests=61` 与 `tests=57`（其余错误／跳过计数均为 0）。证据表见 [CI.md](CI.md#round71-ci)；这不改变 R12.4 的托管 CI 未验收状态。
- **三套 QEMU TCG：** x86_64、AArch64、LoongArch64 的静态 ELF 由 Zig 交叉构建，实际客户机都为 **61/61、126 条 `PASS ` 加状态机独立 `RESULT=PASS`、零失败**；每套都实际执行同一 8 入口、11 阶段、39 次注入的 `allocation_recovery` 摘要。ELF 机器码为 62／183／258，大小为 4,224,792／5,283,344／6,858,320 B。它们是仿真 CPU 上的分配器行为，不等于三种物理服务器或 Windows DLL 重定向证据。最终原始日志与散列列于 [可移植包说明](README.md) 的 Round71 产物段。
