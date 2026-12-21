# 可移植实现的线程契约与多实例隔离

本文对应迁移台账 R09.1（线程安全契约）和 R09.2（多实例隔离）。范围是
`portable/` 下的独立 C++17 实现，不把 Windows 原生 ViEngine.dll 的未知
全局状态或回调调度方式外推到本实现，也不把下文的数据竞争设计审计说成
形式化证明。

## 1. 三层契约

1. **共享只读输入。** 多个线程可同时读取同一个 `const` 对象或其只读
   字节/数值区域，只要其生命周期覆盖调用且没有线程修改它。每个调用者
   使用自己的返回对象或输出缓冲。`Bgr24Frame` 的只读转换、给定
   `const float[128]` 的频谱分析、以及不保留输入指针的纯值函数属于
   这一类。转换返回的新 `std::vector`/帧不与别的调用共享所有权。
2. **每实例/每调用独占的可写状态。** `DefaultStreamAnalyzer`、
   `TimedDefaultStreamAnalyzer`、`PeriodStatBank100` 以及调用者拥有的
   时钟、滤波器、环、数组和执行原地运算的缓冲，都可能随调用改变。
   同一个可变对象不得有未同步的并发写、读或读写；可以在外部加互斥，
   或让每个线程使用不同实例/缓冲。库内部不加锁，也不承诺同一实例可
   无锁共享写。不同实例没有库内共享的可变寄存器。
3. **全局数据。** 对 `portable/src/*.cpp` 的静态存储期审计未发现可变
   全局变量或函数内可变静态量；`fft_twiddles.hpp` 的
   `observed_fft_twiddles_128()` 返回的是不可变 `inline constexpr`
   常量表，可由所有线程同时读取。正常堆分配由 C++ 运行库的分配器承担
   并发安全；这不是无锁、固定内存或任意时刻分配必成功的承诺。

输入与输出不得有契约未允许的重叠。若某接口在同一调用内允许别名，例如
`accumulate_nonzero_columns_u32` 的源/计数工作区或部分原地数值核，这
只说明该次调用按文档顺序访问合法；两个线程同时对同一重叠区域调用仍属
数据竞争。`f1x_statistics` 的 `previous` 既是输入又是更新状态；其
`current` 只读不等于整个调用可共享。不要把“一个参数为 const”理解为
整个函数无副作用。

## 2. 全部公开头文件的分类

表中的“独立输出”表示每次调用写调用者自己的对象或返回其拥有的对象；
它不表示同一输出可以与另一个线程共享。标为“独占可变对象”的接口遵循
上面的第 2 条。

| 头文件 | 并发类别 | 契约要点 |
|---|---|---|
| `fft_twiddles.hpp` | 共享不可变表 | `observed_fft_twiddles_128()` 返回编译期常量，只读并发安全。 |
| `aura.hpp`, `aura_front.hpp`, `aura_interior_centroid.hpp`, `aura_record.hpp`, `derived.hpp`, `gaussian_kernel.hpp`, `gaussian_sample.hpp`, `grid_average.hpp`, `histogram.hpp`, `index_state.hpp`, `profile_summary.hpp`, `shape_response.hpp`, `signed_spread.hpp`, `spectrum.hpp`, `weighted_center.hpp` | 只读输入、独立结果/输出 | 纯计算或写入调用者提供的独立结果；没有跨调用的库内可变状态。`index_state.hpp` 的数值状态是调用者传入的显式输入；`weighted_center.hpp` 只读权重并返回标量结果。 |
| `frame.hpp` | 工厂返回所有权对象；转换可共享只读帧 | `Bgr24Frame::copy` 获得独立缓冲。`mono8_from_bgr24`、`mono_f32_from_bgr24`、`mono8_masked_from_bgr24` 只读 `const Bgr24Frame&`，各自分配返回值；共享同一帧并发转换安全。其余缓冲型转换/量化接口写各自独立输出，不能与输入或别的输出非法重叠。 |
| `frame_spectrum.hpp` | 只读样本、独立输出 | `frequency_histogram_from_spectrum_128` 和 `analyze_frame_spectrum_128` 读取调用者只读数组，写该调用的 `output`，不保留输入指针；共享样本可并发，同一输出对象不可并发写。 |
| `platform_clock.hpp` | 纯组合；宿主适配写独立输出 | `compose_posix_monotonic_counter` 为纯计算；`read_platform_counter` 写调用者的 `PlatformCounterReading`，不保留全局状态，依赖宿主时钟读取设施的可重入性，不同输出之间无库内共享写。 |
| `engine_clock.hpp`, `f1x.hpp`, `f1x_ring.hpp`, `interior_gap.hpp`, `neighbor_pruning.hpp`, `nonzero_columns.hpp`, `nonzero_erosion.hpp`, `nonzero_rows.hpp`, `pair_ramp.hpp`, `sliding_mean.hpp`, `threshold_mask.hpp`, `threshold_matrix.hpp`, `zero_neighbor_mark.hpp` | 独占可变缓冲；部分接口另含纯只读子函数 | 例如 `advance_engine_frame_clock` 改调用者时钟，`f1x_statistics*` 改 `previous`/可选输出，`push_f1x_ratio` 类环操作改环，原地数值核改给定数组；并发调用须给不同可变对象/缓冲。`f1x_ratio(const F1xStatistics&)` 本身只读值。`nonzero_erosion` 与 `zero_neighbor_mark` 的私有快照只服务单次调用，不使同一被写矩阵可共享。 |
| `period_stats.hpp` | 每调用/每实例独占的可变状态，另有纯值辅助 | `period_biquad_step` 改传入的 `PeriodBiquadState`；`period_window_moments` 只读输入；`PeriodStatBank100::insert_*` 改该 bank；`update_period_tracker`、`reset_period_*` 改调用者的 `PeriodTrackerState`。不同 bank/状态对象可并行，同一对象需外部同步。 |
| `default_stream.hpp` | 每实例独占的可变流分析器；const 查询 | 构造后每个实例拥有自己的上一帧亮度、F1X 历史、FFT 环、周期滤波/统计和发布寄存器。不同实例可同时 `push`。同一实例的 `push`/`reset` 与其他访问须互斥；无并发写时，`analyze_spectrum` 和 const getter 可并行读取。`push` 可能分配并抛 `std::bad_alloc`；成功返回的帧值不指向分析器内部可变存储。 |
| `timed_default_stream.hpp` | 每实例独占的时钟+流分析器 | 不同实例可并行 `start_engine`/`push`/`reset`。同一实例上 `push` 同时推进该实例的时钟和流，不能与 `start_engine`、`reset`、查询或另一个 `push` 未同步并发。`stream()` 返回内部 const 引用，只在无其他线程修改该实例时有效；返回引用不会延长分析器寿命。 |

这覆盖 `portable/include/vibra/` 的全部 35 个公开头。实现没有使用
库内线程、线程池、全局缓存或静态计数器来“帮助”并发；因此收益来自
可并行的独立工作，不是内部自动加锁。`std::thread`/`std::atomic` 仅
出现在并发验证程序中，未进入 `vibra_portable` 的源码或链接依赖。

## 3. 并发与交错压力证据

`portable/tests/validate_concurrency_contract.cpp` 不加载 DLL，不读取
原生基准 TSV；它用确定性的独立输入和顺序参考结果检查本实现的并发行为。
每个阶段由 barrier 同时放行真实操作系统线程；所有参与者都完成后才校验
总数和差异。参考结果预先由单线程调用同一公开 API 计算；这不是用被测
多线程输出互相“自证一致”。比较覆盖浮点字段的二进制位，不用近似容差。

| 阶段 | 参与者与交错 | 检查内容 |
|---|---|---|
| 共享只读 BGR/蒙版/FFT 样本 | 8 线程 × 48 轮；每轮 3 个帧转换和 6 次不同旋转的频谱分析 | 3456 次操作。8 线程共享同一 `const Bgr24Frame`、同一蒙版字节数组和同一 128-float 样本；每个线程拿自己的新输出，逐值/逐位对比预先计算的 `mono8`、`mono_f32`、蒙版字节、频谱幅度/F5X/直方图。全部结束后确认原 BGR 字节、蒙版和样本未变。 |
| 独立无时钟默认流实例 | 8 线程 × 3 遍 × 每遍 12 帧 | 288 次接受帧，每线程拥有自己的 `DefaultStreamAnalyzer`。四组配置包括不同宽高、不同周期双二阶系数和不同输入种子；同一线程三遍交错运行，逐位比较全部 12 帧、历史环、周期状态、最后发布值及最终频谱。 |
| 独立带时钟流实例 | 4 线程 × 2 遍 × 每遍 12 帧 | 96 次接受帧，每线程自己的 `TimedDefaultStreamAnalyzer`。配置使用不同计数器频率、基线、启动刻度和步长；比较每帧、完整 `EngineFrameClock`、频谱、历史环及周期状态。 |
| 独立周期统计 bank | 8 线程 × 2 遍 × 每遍 400 个输入 | 每输入调用 `insert_first` 与 `insert_second`，共 12800 次插入。各线程输入不同，混入哨兵值和一般浮点值；比较每次返回值、两个 100 元环及游标/有效计数/共享和。 |

当前 Windows MSVC `/W4 /WX` 实测通过摘要：

```text
PASS concurrency_contract threads_per_phase=8 phases=4 shared_operations=3456 stream_pushes=288 timed_pushes=96 bank_insertions=12800 mismatches=0 shared_inputs_unchanged=true different_configurations=4 all_exact=true
```

Windows 全量运行包含该行的 60 个程序均通过（126 条 `PASS ` 前缀，加权状态机另有一条独立 `RESULT=PASS`，0 失败）；同一并发验证器在三套 QEMU TCG Linux 客户机也真实输出该行，各套件均为 60/60、125 条 `PASS ` 加一条状态机 `RESULT=PASS`、零失败。这些客户机为 musl 静态 ELF，分别使用 x86_64、AArch64、LoongArch64 指令集，`std::thread` 在其中真实工作；静态交叉编译成功本身不作为运行证据。QEMU TCG 功能仿真的通过不提供实体 CPU 性能或所有调度交错均已被覆盖的结论。

其中通用 barrier 大小为 8，带时钟阶段实际启动 4 个工作线程；输出字段
`threads_per_phase=8` 是历史诊断标签，准确线程数为“只读 8、默认流 8、
带时钟流 4、bank 8”。这里记录实际断言及标签含义，不把 8 外推为每个
阶段都启动了 8 个线程。

测试覆盖的是本台账当前已迁移的公开路径，而不是对任意用户代码数据竞争
的完备检测。它没有使用 ThreadSanitizer/Helgrind，不声称数学上的无竞争
证明；实现层依据是无库内可变全局、显式状态所有权和逐调用存储，动态层
依据是上述并发结果及共享输入不变断言。未测试进程崩溃恢复、异步信号、
外部强行 `dlclose` 或调用者在函数尚未返回时销毁输入/对象；这些属于宿主
生命周期与同步责任。并发压力也不替代 R10 的物理机性能/实时性验收。

## 4. 调用者检查单

- 共享的是 `const` 数据且全程不被修改；共享对象寿命覆盖所有线程调用。
- 每个线程的可变分析器、状态、输出和原地缓冲互不重叠；对同一实例的写
  用调用者自己的锁、消息队列或线程归属规则串行化。
- 不把 getter 返回的引用/指针跨另一个线程的 `push`、`reset` 或析构保存。
- 构造和返回独立缓冲的转换可能分配失败；需要无异常边界的调用者在上层
  处理 `std::bad_alloc`，不把并发等同于不会失败。已迁移分配入口的异常保证、
  Round71 逐阶段注入证据与共享 DLL 的探针边界见 [ALLOCATION_SAFETY.md](ALLOCATION_SAFETY.md)；
  该工程验收不改变本文线程契约或物理硬件结论。
- Round101 的 Windows x64／MSVC 动态 ASan 驱动将并发、分配故障和生命周期
  验证器各重复 50 次（共 200 次进程执行，零 sanitizer 报告）；它是可重复的
  运行时压力观测，不含 TSan／Helgrind，不证明无数据竞争或同实例无锁安全。
  入口、实测与遗漏见 [SANITIZER_STRESS.md](SANITIZER_STRESS.md)。
