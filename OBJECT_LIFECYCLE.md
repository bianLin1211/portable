# 对象模型与生命周期契约（C 组 R08.3）

本文档只描述当前 `vibra_portable` C++17 源码接口。它不把 0.1.0 的开发包声明为稳定二进制 ABI，也不替代分配失败专项文档。

## 明确声明特殊成员的四类

这些类原来依赖隐式特殊成员。Round 98 在公开头文件中把它们显式声明为默认实现；没有手写资源释放、复制算法或流处理逻辑。

| 类型 | 拥有的状态 | 复制 | 移动 |
|---|---|---|---|
| `Bgr24Frame` | `std::vector<std::uint8_t>` 像素 | 深复制，独立像素存储 | 转移像素存储，不分配 |
| `DefaultStreamAnalyzer` | 宽度、高度、周期滤波参数、前帧浮点存储、F1X 统计、环、周期状态、最近发布、最近时间戳 | 独立完整快照 | 转移状态，不分配 |
| `TimedDefaultStreamAnalyzer` | 自有 `EngineFrameClock` 与 `DefaultStreamAnalyzer` | 独立时钟和流快照；两者的一致性由同一个对象副本保留 | 转移时钟和流，不分配 |
| `PeriodStatBank100` | 两组固定大小滑动统计、下一位置、计数、有效数、共享和 | 独立固定数组与标量 | 转移值状态，不分配 |

四个类型的复制构造、复制赋值、移动构造、移动赋值及析构均在头文件显式默认声明。移动构造、移动赋值是 `noexcept`；复制仍可能因分配而抛出 `std::bad_alloc`。析构不抛出。其它 POD／值类型以及 `PeriodTrackerState` 等调用者自管结构没有新增智能指针或隐藏所有权。

## 复制、移动与销毁的保证

- 复制后的修改不能改变原件或同源另一副本。验证覆盖像素、两帧历史、周期统计环、F1X 累计量、FFT 历史、最近发布以及时钟状态，不只是尺寸字段。
- 移动后源对象仍是一个有效但值未指定的 C++ 对象；仅保证可安全析构或接受整对象赋值。移动后的目标独占原资源。对移出的分析器或帧不要假定保留旧尺寸、可调用 `reset()`／`push()`，或可继续读取像素。
- `reset()` 只对仍存活、未被移出的分析器有意义：`DefaultStreamAnalyzer::reset()` 保留配置和分配好的存储，清空逻辑历史；`TimedDefaultStreamAnalyzer::reset()` 只清流历史，保留时钟，重新开始须按 `start_engine()` 的前置条件重新播种。它不是析构，也不是对象重建。
- 临时对象、自动对象离开作用域和容器清理由 C++ RAII 释放。`std::optional` 所有者调用 `reset()` 会销毁所拥有对象；再次 `reset()` 是无对象可销毁时的空操作，不是对同一对象的第二次 `delete`。随后 `emplace()` 在同一 optional 中构造新对象。
- 这些类不提供公开裸资源的 `release()`，不允许调用者接管内部存储后再手工释放。不要用 `delete`、`free`、`memset` 或字节级覆盖来结束对象寿命。

## 构造失败、重置与重建

非法几何、非法计数器配置或非法参数在对象成功构造前抛出 `std::invalid_argument`，调用者没有可使用的该对象；合法配置的分配失败可以抛出 `std::bad_alloc`，由语言运行时清理已完成的子对象。调用者不得用 `reinterpret_cast` 或访问未构造对象来“手动析构”。分配阶段逐个注入失败的范围见 [ALLOCATION_SAFETY.md](ALLOCATION_SAFETY.md)。

验证器 `tests/validate_object_lifecycle.cpp` 对独立参考执行序列与存活分析器比较，覆盖：

1. 四类值语义：深复制隔离、复制／移动赋值、移动后整对象重新赋值；
2. 默认流和计时流：复制快照在原件继续推进时保持原结果，重置后重新处理能匹配独立参考；
3. 周期统计所有权和重置，以及 `std::optional` 显式释放、重复释放安全、原位重建后重新处理；
4. 非法构造抛出异常、无部分对象交付，并检查运行时编译期类型特征。

## 复现与证据

构建脚本 `build_windows.cmd` 按 `/W4 /WX /O2 /MD` 单独编译该验证器并运行；CMake 目标为 `validate_object_lifecycle`，CTest 名 `object_lifecycle`。注入分配失败与线程契约是相邻但不同的验收项，见 [THREAD_SAFETY.md](THREAD_SAFETY.md)、[ALLOCATION_SAFETY.md](ALLOCATION_SAFETY.md)。

## Round 98 实测证据与边界

- Windows x64 MSVC 19.44／VS 17 2022 Release 全量脚本退出 0：63 个验证器程序、129 条行首 `PASS `、加权状态机另 1 条独立 `RESULT=PASS`、0 条 `FAIL`。新验证器实际输出：

  ```text
  PASS object_lifecycle value_types=4 checks=328 copy_move_isolated=true reset_reuse_exact=true owner_repeated_reset_safe=true invalid_ctor_rejected=true
  ```

  原始日志为 `unified/explore/portable_build_object_lifecycle.log`（25,224 B，SHA-256 `f1b99f6c861033b3e6d1788f851465d4e63e025362d850ecb264a07cc5dca899`）；构建的正选验证器为 51,200 B，SHA-256 `2143ca7f3e0db5ec132b656f268797f10e01fd9070990233593e053c62666153`。
- 全新目录严格门禁 `windows-msvc --jobs 1` 以 `/W4 /WX /permissive- /EHsc` 实际退出 0：静态 63/63，共享 59/59，零失败；两份构建日志编译／链接诊断计数为 0。重新用绝对路径生成真实 JUnit 并交仓库检查器，分别输出 `CI_JUNIT_OK tests=63 …` 与 `CI_JUNIT_OK tests=59 …`，各失败、错误、禁用、跳过均为 0。见 [CI.md](CI.md) 的 Round98 证据。
- 静态链接的独立验证器用 Zig 0.13.0（x86_64、AArch64）及 Zig 0.15.2（LoongArch64）交叉编译为 ELF64 LE ET_EXEC，`e_machine` 分别为 62／183／258。三套各 2048 MiB 的 QEMU TCG Linux 客户机真实执行后均为 63/63、128 条行首 `PASS `、加权状态机独立 `RESULT=PASS`、零 `LINUX_FAIL`；每套都实际运行新验证器并输出同一摘要。它们是仿真结果，不是实体国产 CPU、性能或长期运行证明。
- 本项验证的是四个已迁移 C++ 类的源码对象寿命、值语义、重置与重建。它不声称移动后源对象的任意成员调用可用、跨 DLL ABI 稳定、并发无锁复制、任意分配故障恢复或未迁移的原 SDK 对象生命周期。托管 CI 和分支保护未在本机工程中实测，R12.4 仍不勾选。
