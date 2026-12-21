# 可移植 C ABI v1 与原生导出适配层

[`include/vibra/c_api.h`](include/vibra/c_api.h) 为已经迁移的默认流与带时钟流提供
版本化 C11 接口，另有独立频谱核和原 SDK 导出盘点接口。它由
`vibra_portable` 的所有权、错误、生命周期和数值实现包装而来；不重新实现算法，
也不调用原厂 Windows DLL。

本接口**不是原厂 `ViEngineExAPI.dll` 的二进制替换层**。原 DLL 的 42 个导出是
带类与 vtable 的 MSVC C++ 符号；适配层只提供可查询、可诚实报告不支持的原生导出
清单，不把未迁移的会话、报告、配置、视频回调等入口伪装成可用接口，也不承诺
稳定 C++ ABI、完整 SDK 或 Linux／国产 CPU 上的原生二进制验证。

## 身份、调用约定和导出

- `VIBRA_C_ABI_VERSION == 1`，主版本 1、次版本 0；这与 CMake 包版本 `0.1.0`
  是不同版本轴。`vibra_c_abi_version()` 返回 C ABI 合约号。
- 头文件只用 `<stddef.h>`、`<stdint.h>`，可由 C11 或 C++17 编译器包含；公开
  声明不出现 C++ 类型、异常或模板。`extern "C"` 只在 C++ 编译时生效。
- Windows 使用 `__cdecl`。从 DLL 构建库时定义 `VIBRA_C_BUILD_DLL`；链接 DLL
  导入库的 C 调用者定义 `VIBRA_C_IMPORT_DLL`；静态库调用者不定义二者。
- 在 Windows x64 的共享构建中，库内定义 `VIBRA_C_BUILD_DLL`，23 个
  `vibra_c_*` 函数均由头文件显式 `dllexport`，名称不修饰。保留的 C++ 导出
  由 [`abi/vibra_portable_v0_1.def`](abi/vibra_portable_v0_1.def) 单独列明；
  已退场的实验 F1X 与蓝红辅助函数不在该清单中。
  这样 C 包装所需的额外 C++ 实例化不会泄漏到公开导出集合；构建不再使用自动 PE
  全符号导出。这里有 C11 消费者和运行时 `LoadLibraryA`／`GetProcAddress`
  这一导出机制不表示其它平台、架构或工具链已经实测。

## 状态码与错误边界

返回类型为有固定宽度的 `uint32_t`，不是 `errno` 或平台 HRESULT。所有成功码恰为
`VIBRA_C_OK == 0`；错误码的数值是 ABI 的一部分：

| 数值 | 常量 | 含义 |
|---:|---|---|
| 0 | `VIBRA_C_OK` | 成功 |
| 1 | `VIBRA_C_INVALID_ARGUMENT` | 空句柄、空必需指针、非法输出尺寸或核输入 |
| 2 | `VIBRA_C_INVALID_GEOMETRY` | 宽／高不满足迁移路径几何要求或所需字节数溢出 |
| 3 | `VIBRA_C_INVALID_FRAME_SIZE` | 帧字节数不是 `width*height*3` 等帧输入错误 |
| 4 | `VIBRA_C_REJECTED_TIMESTAMP` | 非有限或不严格递增时间，或计时器不能启动 |
| 5 | `VIBRA_C_NOT_READY` | 频谱尚未在后引导发布后就绪 |
| 6 | `VIBRA_C_BUFFER_SIZE_MISMATCH` | 版本化输出的 `struct_size` 不匹配 |
| 7 | `VIBRA_C_OUT_OF_MEMORY` | 包装层捕获到 `std::bad_alloc` |
| 8 | `VIBRA_C_UNSUPPORTED` | 原生清单中的入口没有可调用的适配器 |
| 9 | `VIBRA_C_INTERNAL_ERROR` | 包装层捕获到其它异常 |

`vibra_c_status_name(status)` 对 0–9 返回上表小写名称，对未知值为 `"unknown"`，
返回的静态字符串只读、无需释放且进程内长期有效。C ABI **没有异常穿过边界**：
包装层把已知失败映射为状态，捕获到的分配失败为 7，其它 C++ 异常为 9；这描述
错误表示，不保证任意失败后任意句柄或任意输出都事务回滚。调用者仍须满足指针
有效性、缓冲可写、无数据竞争和未列明的数值前置条件；违反这些条件不是返回码
可检测的 C++ 异常。

## 所有权、尺寸和线程

- `vibra_c_default_stream` 与 `vibra_c_timed_stream` 是不透明堆对象。create
  成功交付新句柄，clone 成功交付独立深快照，destroy 释放该句柄。消费者不得
  `free`、复制底层布局或把句柄传给另一类型。`destroy(NULL)` 返回 0；其它接受
  空句柄的调用返回 1。销毁后指针失效，不得再次使用。
- 所有输出缓冲、输出结构体和像素缓冲由调用者拥有。像素／浮点样本／输出指针只
  在本次调用借用，成功的调用不保留这些指针。像素必须紧密排列的 BGR24，字节数
  恰为 `width*height*3`。调用者不得让输入与输出以违反具体函数前置条件的方式
  重叠。
- 每个版本化输出结构体的首成员是 `uint32_t struct_size`。调用前必须设成调用者
  所见结构体大小（`sizeof(vibra_stream_result)` 等）。当前 v1 收到不匹配值返回 6，
  且不写输出字段。以后扩展版本须先经过显式合约审阅，不由本实现悄悄协商尺寸。
- `vibra_stream_result`、`vibra_spectrum_result`、`vibra_clock_state` 都由调用者
  分配。已确认的失败路径保留调用者的旧输出；成功时用完整新快照覆盖，保留字段
  和 `reserved0` 清零。`has_period_publication == 0` 时 period 字段为零，不能
  解释成已发布零值；`has_period_publication == 1` 时四个字段才承载发布值。
- 句柄不内部加锁：同一可变句柄的并发调用是调用者数据竞争，调用者须外部同步。
  clone 成功后两个句柄拥有独立可变状态，可由不同线程分别使用（仍须各自串行）。
  仅读常量、状态名称和不依赖活动句柄的独立频谱核可共享只读输入。其严格范围见
  [THREAD_SAFETY.md](THREAD_SAFETY.md) 与 [API_SURFACE.md](API_SURFACE.md)。
- 带时钟流由宿主提供原始计数器 ticks 与帧时间戳；C API 不打开摄像头、不创建
  线程、不调度回调，也不提供视频队列。`reset` 的流／时钟保留规则与
  [timed_default_stream.hpp](include/vibra/timed_default_stream.hpp) 和逐符号
  契约一致。`get_clock` 返回时钟快照，不返回内部指针。

逐字段 C++ 源的语义、归一化和单位以关联公开头及实现为准；C 包装不改变这些数值规则。

## 23 个 C 导出的职责

| 组别 | 入口 | 成功行为与已定义失败 |
|---|---|---|
| 身份 | `vibra_c_abi_version`、`vibra_c_status_name` | 返回固定合约号或总定义的状态名称，无对象、无分配 |
| 默认流生命周期 | `vibra_c_default_stream_create/clone/destroy/reset/frame_count` | 创建、深拷贝、释放、重置或读帧数；create 先检查合法几何并置空输出，clone 独立，frame_count 不修改流 |
| 默认流数据 | `vibra_c_default_stream_push/spectrum` | push 借用完整 BGR24 帧与时间，成功返回 F1X／周期／历史发布状态；spectrum 在就绪时返回归一化频谱、张力与直方图，未就绪不修改流和结果 |
| 带时钟流生命周期 | `vibra_c_timed_stream_create/clone/destroy/start_engine/reset/frame_count` | 创建／克隆／释放计时分析器，启动引擎接受合法起始 ticks 和 timestamp；时钟配置错误与时间拒绝均由状态返回 |
| 带时钟流数据 | `vibra_c_timed_stream_push/spectrum/get_clock` | push 接收显式 ticks 和帧时间并返回相同流快照族，其余读取频谱或时钟状态 |
| 独立频谱 | `vibra_c_frame_spectrum_analyze` | 接收恰好 128 个有限 `float` 和有符号旋转量，返回独立频谱；不要求流对象，不修改输入 |
| 原厂导出盘点 | `vibra_c_native_export_count/symbol/status/resolve` | 保持原 DLL 的 42 个名称修饰符号顺序，全部报告不支持；`resolve` 失败将可取址的输出指针置空，不返回伪造函数地址 |

创建失败时，非空 `out_handle` 在进入构造前被置为 `NULL`；clone 也先清除其输出，
因此不能借失败返回悬空旧对象。`destroy` 之外的对象操作不接受空句柄。push 的
失败不把上一次的流结果当成新帧输出，输出结构体 `struct_size` 必须由调用者先
初始化；这一约定不适用于任意的非法内存指针。原生导出的序号从 1 开始，0 或大于
42 的值是非法参数，不等于一个可解析符号。

## 编译、链接和动态加载

Windows x64 的 MSVC 环境（`vcvars64.bat`）中，先安装或选择当前源码严格构建的
静态／共享库。以下示例从仓库根目录运行，假定 `$out` 是证据目录，`$inc` 与
`$lib`／`$dll` 指向**相应构建或安装树**：

```powershell
# 纯 C11 编译单元；.lib 是二进制成员，不能再以 /TC 让编译器当作 C 源码。
cl /nologo /TC /std:c11 /O2 /MD /W4 /WX /I portable\include /c portable\examples\c_api_consumer\main.c /Fo:"$out\consumer.obj"
link /nologo /OUT:"$out\c_api_consumer_static.exe" "$out\consumer.obj" "$lib"
& "$out\c_api_consumer_static.exe"

# 动态加载示例只以 C11 和 Win32 API 编译，不链接 vibra_portable 导入库。
cl /nologo /TC /std:c11 /O2 /MD /W4 /WX /I portable\include portable\examples\c_api_dynamic\main.c /Fe:"$out\c_api_dynamic.exe" /Fo:"$out\"
& "$out\c_api_dynamic.exe" "$dll"
```

静态示例走真实 `.lib` 链接，检验创建、24 帧推进、发布计数、频谱、独立 clone、
reset 后重用、非法时间／帧大小不改输出和 NULL destroy。动态示例解析四个实例符号
并完成创建、一帧推进和销毁。它们验证的是 C ABI 可编译、可链接、可加载和基本
所有权行为，不是逐分支／逐故障覆盖率。

`tools/c_api_parity_probe.cpp` 另外链接 C++ 库并同时调用 C++ 与 C 包装，逐字段
比较两类流、频谱和时钟结果（浮点位型相等），检查非法输出尺寸、空指针、失败
不改输出、reset／clone 独立性及原生 42 导出的查询。它对照的是**当前 portable
C++ 与 C 外观的一致性**，不能代替原 Windows SDK 的数值金标；本组实测在下方
证据节列出。

## 验证与边界

[C 头](include/vibra/c_api.h) 与 [包装实现](src/c_api.cpp) 是接口和错误边界的
权威说明。本文件只描述保留的版本化 C 调用表面，不表示完整原 SDK 可替换、
原厂 C++ 导出可经 C 调用、所有指针误用安全、其它平台二进制布局稳定或原厂
数值等价。旧轮次的全量门禁与历史机器导出数不作为当前清理后的验证结果；
清理后的实测范围见对应轮次报告。
