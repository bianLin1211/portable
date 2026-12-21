# AddressSanitizer 与重复压力回归

本文记录 R09.6 的可重复 Windows x64 运行时回归入口、Round 101 的实测结果和未覆盖范围。它验证已列的生命周期、并发与故障场景，不是完整 SDK、线程竞争检测或长期稳定性证明。

## 1. 可重复入口

标准库脚本 [tools/run_sanitizer_stress.py](tools/run_sanitizer_stress.py) 负责配置、串行构建、检查被测程序确实导入 AddressSanitizer 运行库、逐次执行并核对完整成功文本。脚本不加载原厂 DLL，不增加数值金标，也不改变库源、公开头、算法或测试注册。

从仓库根目录运行（以下为本轮实际采用的命令）：

```powershell
$cmake = "D:\softWare\VSBuildTools2022\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
python -X utf8 portable/tools/run_sanitizer_stress.py `
  --cmake $cmake `
  --build-dir unified/explore/c_round101/asan-stress-build `
  --log-dir unified/explore/c_round101/asan-stress-logs `
  --iterations 50 `
  --report unified/explore/c_round101/asan-stress-report.json
```

也可用 `--cmake`、`VIBRA_CMAKE` 或 `PATH` 指定 CMake；`--build-dir` 默认 `unified/explore/asan_stress`，日志默认放在相邻的 `asan_stress-logs`，`--iterations` 默认 25。`--skip-build` 复用已有匹配配置，此时不查询 CMake 版本。`--asan-options` 可覆盖默认选项；默认是 `halt_on_error=1:abort_on_error=1:detect_stack_use_after_return=1`。

脚本退出码：0 表示每个目标每次退出 0、标准输出逐字匹配预期、标准错误为空且没有 sanitizer 标记；1 表示运行验收失败或超时；2 表示参数、构建或检测环境不满足。它只实现 Windows x64／MSVC 动态 ASan，其他平台显式退出 2，不静默跳过。示例中的编译产物目录在证据归档后可删除；长期保留的是日志、散列和机器报告。

## 2. 被测矩阵

每个目标使用同一份刚构建的静态库，独立编译为可执行文件。配置为 `Release`、`BUILD_SHARED_LIBS=OFF`、`VIBRA_REPRODUCIBLE_BUILD=OFF`，编译选项含 `/fsanitize=address /Z7 /EHsc /W4 /WX /permissive-`，链接选项含 `/INCREMENTAL:NO /DEBUG`。脚本从生成的 `CMakeFiles/*/CMakeCXXCompiler.cmake` 定位编译器旁的 ASan 运行库，并检查每个 PE 中确有该运行库的导入名。

| 目标 | 覆盖 |
|---|---|
| `validate_concurrency_contract` | 8 线程×4 阶段；共享只读 BGR／掩码、多个独立分析器、带时钟流和周期统计；逐位对照顺序参考 |
| `validate_allocation_recovery` | 8 公开入口、11 分配阶段；顺序注入 39 次 `std::bad_alloc`，观察 23 次恢复；检查输入、流状态、重建与存活分配 |
| `validate_lifecycle_limits` | 90 项非法几何／非有限输入／过大请求、重复重置、复用及被拒绝调用原子性 |
| `validate_object_lifecycle` | 4 个值类型、328 项；深复制、移动、整对象重赋值、重复重置、`optional` 重建与非法构造 |

每次重复都是同一进程内的原测试完整运行一次，**不是**在一个长期存活进程中持续灌入请求。50 次重复主要扩大调度交错与异常恢复观测样本；不能代替 TSan、Helgrind、形式化竞态证明或数小时／数日稳定性测试。

## 3. Round 101 实测

环境为本机 Windows x64、MSVC 19.44 工具集、CMake `3.31.6-msvc6`。脚本从全新构建目录配置并编译 34 个库源与 4 个验证器，随后每个目标运行 50 次，共 **200 次进程执行**。最终日志 200 条运行记录全部 `status=PASS`，无 FAIL；每次退出码 0、标准输出与预期固定摘要完全一致、标准错误 0 字节，未出现 ASan 报告标记。最终完整构建日志无编译器或链接器 warning／error 诊断。

脚本末尾输出：

```text
SANITIZER_STRESS_OK platform=windows-x64 targets=4 iterations=50 executions=200 failures=0 asan_reports=0 exact_outputs=true stderr_empty=true
```

从 200 次验证器输出累计的观测计数（不是 SDK 覆盖率）：

| 观测项 | 50×累计 |
|---|---:|
| 共享操作 `shared_operations` | 172,800 |
| 默认流 `stream_pushes` | 14,400 |
| 带时钟流 `timed_pushes` | 4,800 |
| 周期统计插入 `bank_insertions` | 640,000 |
| 注入分配失败 `injected_failures` | 1,950 |
| 达到恢复断言 `successful_recoveries` | 1,150 |
| 验证器 `checks` | 36,200 |

`--selftest` 不启动 sanitizer，只检验运行判定器：未改动的输出被接受；非零退出、错误输出、非空 stderr、stdout／stderr 中的 sanitizer 标记及超时分别被拒绝。实际输出 `SANITIZER_STRESS_SELFTEST_OK synthetic_cases=7 unchanged_accepted=true corruptions_rejected=true`。真实 200 次运行另外验证了环境、导入、构建与进程结果。

## 4. 原始证据

以下文件均为 UTF-8／LF，保存在 `unified/explore/c_round101/`。散列是归档时原始字节的 SHA-256。

| 证据 | 大小 | SHA-256 |
|---|---:|---|
| `asan-stress-logs/selftest.log` | 98 B | `b94bc4fde3d52eaf9a45a7c3fdd0b100e8bdcac73b0e3d6222349c155156f5a4` |
| `asan-stress-logs/configure.log` | 867 B | `fbc81982b66198e9efb29cd502c6b6e12d1a157bbd6681759a244f090e2a7455` |
| `asan-stress-logs/build.log` | 2,286 B | `84af06cb18abbd0f1252e000833fc3da1022b48d6a57eab56afc4b15707416e2` |
| `asan-stress-logs/stress.log` | 37,424 B | `f57971d966f27cc46d272ad2121a57896551bcbaa12067f58bc9fda89d2f5224` |
| `asan-stress-report.json` | 2,296 B | `ec5009cb2202f5195789b85b1389990f3e73dab4f76149f9f760e0993eba3b12` |
| 驱动 `portable/tools/run_sanitizer_stress.py` | 16,239 B | `e42df66182316ef0651e5bc9e73bb1b827a1b34797528e850127b746294bf197` |

报告同时钉住本次实际执行的 ASan 可执行文件（均为 Release、动态 ASan 插桩）：

| 可执行文件 | 大小 | SHA-256 |
|---|---:|---|
| `validate_concurrency_contract.exe` | 176,640 B | `88921866886f2b795e98d58f87f90886d6d8e0fb348ab1192b8bc36a6319c3f2` |
| `validate_allocation_recovery.exe` | 158,720 B | `7d806433674db40d11c02f533472d5db03292ee77e268c018272436a2915f4ef` |
| `validate_lifecycle_limits.exe` | 130,048 B | `8dcc3abfedaf570ea995ff41c68fa92fd0f73f066c1f5c03fd24c71a7f9a834a` |
| `validate_object_lifecycle.exe` | 151,040 B | `f03c6dd8426009e7615f39a42134899eb3694b0ab404c34a24fffcbe222beef7` |

报告中的执行路径和实际耗时仅供参考；不同机器、调试器及运行时环境不保证 BuildID／地址、耗时或两次 ASan 二进制逐位相同。该轮不把 ASan 产物当作发布包或 R12.3 可复现安装负载。

## 5. 平台差异、竞态与明确遗漏

- **仅实测 Windows x64／MSVC 动态 ASan。** 已验证该工具链下四个目标重复运行无 sanitizer 诊断；未运行 Linux x86_64、AArch64、LoongArch64 的 ASan，也未在 QEMU 客户机内运行 sanitizer。既有三架构 QEMU Release 数值结果仍属于各自历史验证，不并入本次 200 次。
- **未运行共享 DLL ASan 矩阵。** 共享库及其导入边界仍由现有 59 项 Release CTest 覆盖；本脚本只编译静态库与四个目标，不宣称证明共享运行时或其它测试的 sanitizer 状态。全局 `new` 故障注入在该静态 ASan 构建中实际完成并输出预期摘要，但这不等于共享 DLL 也能截获或注入。
- **没有数据竞争检测结果。** 当前安装没有可用的 TSan／Helgrind 驱动；ASan 不检测普通数据竞争。并发验证器仍遵守 [线程契约](THREAD_SAFETY.md)：共享只读输入、各线程独立可变实例或外部同步输出；重复运行零差异只说明此次观测没有输出不一致，不证明不存在竞态或对同一实例并发访问安全。
- **未测模型与工具。** 未运行 UBSan、TSan、Helgrind、Valgrind、静态分析器、模糊测试、故障注入到操作系统异常／信号、线程取消、异步回调重入或未来新增 API；不宣称没有内存泄漏、没有问题可达性证明或无限运行稳定。ASan 的 Windows 选项受该运行时支持范围约束。
- **验收对象仍有限。** R09.6 验收的是可重复 sanitizer／压力入口、实际运行证据和清晰边界；不替代 R08.5 全函数契约、R11 完整端到端原生金标、R12.4 托管分支保护、R12.5 持续全链回归、R13 实体硬件或 R14 长稳性能。

相关背景：[线程安全契约](THREAD_SAFETY.md)、[分配失败恢复](ALLOCATION_SAFETY.md)、[资源生命周期上限](LIFECYCLE_LIMITS.md)、[对象生命周期](OBJECT_LIFECYCLE.md)、[CI 门禁](CI.md)。
