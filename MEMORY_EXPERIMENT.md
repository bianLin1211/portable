# R14.3 候选：默认流分配块与进程内存小样本

**状态：Round112–117 候选，未验收 R14.3，不计入 C 组完成数。** 本实验把分配计数与功能输出分开：固定合成输入下，只统计本可执行文件替换的 MSVC CRT `operator new/delete` 所见的流构造、512／1024 次 `push`、`reset` 和析构。它不测量共享 DLL 的 CRT、锁、长期稳定性或目标平台，也不是泄漏检测器；Round113 另作同进程句柄/线程数的采样观察。

## 边界与口径

工具 [benchmark_memory.cpp](tools/benchmark_memory.cpp) 是独立 C++17 程序，链接既有 Release 静态 `build/Release/vibra_portable.lib`，不算库源、公开头、CTest 验证器或新的算法改动。编译为 MSVC `/std:c++17 /EHsc /O2 /MD /W4 /WX /permissive-`，并链接系统 `psapi.lib`。脚本输入由 `Bgr24Frame::copy` 持有并在开始测量前构造；几何为 640×480 或 160×120，逐帧时间戳 `0.04*(i+1)`。每次运行仅主线程执行一个 `DefaultStreamAnalyzer`，不调用其它核、共享 DLL、Timed 流或并发测试。

- `live_blocks_delta` 是当前未释放的替换分配块数减去开始基线；块大小不一，不能把它叫作字节数。
- `peak_outstanding_blocks_delta` 是测量期间同时未释放块数的峰值减基线，不是峰值字节数。
- `allocation_calls`／`release_calls` 仅在测量开关打开时计数，覆盖常规全局 `new`／`new[]` 和相配 `delete`；`requested_bytes` 是这段时间的累计请求字节，已释放的也计入，不是常驻或峰值分配字节。没有覆盖对齐 new、CRT 直接分配、OS 虚拟内存或内部分配器的缓存。
- `working_set_bytes` 与 `private_bytes` 是各观察点 `GetProcessMemoryInfo` 的整个进程快照，包含运行库/工具本身，不能把两点差值当作库独占内存。没有显式驱逐、内存压力或 RSS 峰值轮询。
- 工具只以实际执行的固定输出和退出码作本次探针判定；没有与原生参考对比、功能金标扩展或性能预算。`R14_MEMORY_OK` 仅表示本进程测量区间结束时已返回的替换分配块数回到基线。

## Round112 两次实际运行

环境为既有 `unified/explore/c_round111/host.txt` 标记的同一 Windows x64 主机：Intel64 Family 6 Model 154 Stepping 3，20 逻辑处理器，Windows_NT，AMD64；无处理器频率或其它硬件预算断言。工具构建退出 0，两次运行均退出 0，编译日志无警告或错误。

| 几何／接受帧 | 观察点 | live 块 | 峰值未释放块 | 分配／释放调用 | 累计请求字节 | 工作集字节 | 私有提交字节 |
|---|---|---:|---:|---:|---:|---:|---:|
| 640×480／512 | construct | 1 | 1 | 1／0 | 1,228,839 | 6,139,904 | 2,551,808 |
| 640×480／512 | frames | 1 | 3 | 1,025／1,024 | 787,700,775 | 6,139,904 | 2,551,808 |
| 640×480／512 | reset | 1 | 3 | 1,025／1,024 | 787,700,775 | 6,139,904 | 2,551,808 |
| 640×480／512 | destroy | 0 | 3 | 1,025／1,025 | 787,700,775 | 6,529,024 | 2,871,296 |
| 160×120／1024 | construct | 1 | 1 | 1／0 | 76,839 | 4,407,296 | 794,624 |
| 160×120／1024 | frames | 1 | 3 | 2,049／2,048 | 98,460,711 | 4,407,296 | 794,624 |
| 160×120／1024 | reset | 1 | 3 | 2,049／2,048 | 98,460,711 | 4,407,296 | 794,624 |
| 160×120／1024 | destroy | 0 | 3 | 2,049／2,049 | 98,460,711 | 4,562,944 | 970,752 |

两次运行均得到 construct 后 1 个在册块。接受帧期间分配／释放调用分别增加 2／2 次每 `push`（总计 1+2N／2N），但净在册块保持 1；仅凭汇总计数无法确定每次分配的对象、释放时机或分配热点。峰值同时未释放块较基线多 3。`reset` 前后在册块均为 1、保留净增 0、`frame_count` 归零且 512／1024 帧均接受；析构后又释放一块，返回净增 0，分配与释放调用数相等。累计请求字节由上述工具口径解释；不能从总请求减去构造字节就宣称精确的逐帧热内存或分配热点，也不能据工作集变化推断泄漏。没有注入失败、超限几何、长时间运行、多实例并发、`analyze_spectrum`、Timed 流或系统线程/句柄统计，故 R14.3 保持候选。

## 复现与原始证据

在配置过 VS x64 工具环境的同工作区根，从已有静态库构建（其中 `vcvars64` 路径只示例）：

```bat
cl /nologo /std:c++17 /EHsc /O2 /MD /W4 /WX /permissive- /I portable\include portable\tools\benchmark_memory.cpp /Fo:benchmark_memory.obj /Fe:benchmark_memory.exe /link portable\build\Release\vibra_portable.lib psapi.lib
benchmark_memory.exe 640 480 512
benchmark_memory.exe 160 120 1024
```

退出码：2 参数无效，3 输入创建失败，4 进程内存查询失败，5 分配/流调用失败，6 帧计数不符，7 reset 后计数不符；正常返回 0 仅表示返回分配块净增 0，1 表示有非零返回净增。原始日志在 `unified/explore/c_round112/`；这些结果未加入自动门禁，未改库源、公开头、验证器或 CTest，未重跑数值金标/QEMU。

| 文件 | 字节 | SHA-256 |
|---|---:|---|
| `tools/benchmark_memory.cpp` | 6,690 | `10052fd2a2cce3516cfa7446fbb444a62f24299f90398fd70812dc06f6a4c20c` |
| `benchmark_memory.exe` | 37,888 | `bb82a64c2aadca9198d50251625b69225702a4fae87fe916ea05da2d233fba5e` |
| `compile.log` | 46 | `e86dcddc91b1e813d77c52cf4f9e99be8b2c6a47958c2183773c7a7288c9beff` |
| `memory_640x480.log` | 1,428 | `dfa2190e5bb45ad1d48b5fe685b7f38a865d30ebf98a4bae1beb2be9774ff13f` |
| `memory_160x120.log` | 1,423 | `6d969ef6325101a4038d7904cfea70728641724b6f7290a1e8d574f1ce424aa1` |

首次构建缺少显式 `<string>` 而失败；补头后成功编译，首次日志只记块计数且命名易误读，已改成块/累计请求口径并重新构建和运行。最终日志为 UTF-8/LF；临时 obj 已删，失败的中间输出不是交付证据。

## Round113 候选扩展：Timed 流及进程句柄/线程观察

新增独立工具 [benchmark_resources.cpp](tools/benchmark_resources.cpp)，保留 Round112 工具、可执行文件和日志不变。新工具仍替换本程序常规 `new/delete` 并读取 `GetProcessMemoryInfo`，另在每个观察点通过 `GetProcessHandleCount`、`CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD)` 统计进程句柄与本进程线程；快照在读取线程数后关闭，句柄读取在创建快照之前。它们是采样点值，不是内核句柄分配追踪、峰值、线程创建记录或泄漏检测。主线程依次运行一个 `DefaultStreamAnalyzer`，析构并核对返回净块数为 0 后重置计数器，再运行一个 `TimedDefaultStreamAnalyzer`；不并行运行两者。

Timed 参数为计数器频率 `10,000,000`、baseline `0`，`start_engine(0, 0.0)`，每帧整数 ticks 为 `(i+1)*400000`、浮点时间戳为 `0.04*(i+1)`，只验证返回值和接受帧数，不把此页当作 Timed 数值金标测试。每规模总输出 8 条 `R14_RESOURCE geometry=` 行（每流 construct、frames、reset、destroy），2 条 reset 行和 1 条总结；两流在各自测量窗口内都接受全部帧、reset 后计数归零、在册净块保持 1、峰值未释放块 3、析构后返回 0。

| 几何／每流接受帧 | 流 | 构造请求字节 | 每流分配／释放总数 | reset 保留净增 | 返回净块增量 |
|---|---|---:|---:|---:|---:|
| 640×480／512 | Default | 1,228,839 | 1,025／1,025 | 0 | 0 |
| 640×480／512 | Timed | 1,228,839 | 1,025／1,025 | 0 | 0 |
| 160×120／1024 | Default | 76,839 | 2,049／2,049 | 0 | 0 |
| 160×120／1024 | Timed | 76,839 | 2,049／2,049 | 0 | 0 |

Timed 包含时钟、流与每帧发布返回值的构造/销毁；其接受帧期间的内部分配计数未单独在工具记录，不能用总计数反推所有权或精准峰值字节。两次运行整个进程采样均为 handles=46、threads=4，各观察点 handles/threads 不变、结束相对开始 delta 为 0；句柄数受重定向捕获环境等影响，不应当作库固定消耗，也不能证明不存在暂时句柄或线程竞争。工作集/私有字节仍为整进程采样，根目录日志保存原始值；不证明无泄漏、跨平台内存行为或 R14.3 完成。

Round113 使用已安装的 Round99 Release 静态库，未改库源或公开头。编译命令在同等工作区根、已配置 VS x64 的工具环境执行，退出 0，`/W4 /WX` 零诊断：

```bat
cl /nologo /std:c++17 /O2 /MD /EHsc /sdl /W4 /WX /permissive- /I portable\include portable\tools\benchmark_resources.cpp unified\explore\c_round99\install_static\lib\vibra_portable.lib psapi.lib /Fe:unified\explore\c_round113\benchmark_resources.exe /Fo:unified\explore\c_round113\benchmark_resources.obj
```

运行参数分别为 `640 480 512` 与 `160 120 1024`，均退出 0、标准错误为空。首次 `/W4 /WX` 因 report 保留未用宽高参数报 C4100；显式 `(void)` 后重编并重跑，最终编译日志成功。输出经独立的逐行不变式审计：两规模各 8 条资源行、2 条 reset、1 条 OK，两个 scenario 对应构造/帧/reset/销毁阶段、相同计数器汇总和采样 handles/threads；该一次性审计不是新增持续门禁。临时 obj 已删除，最终日志 UTF-8/LF。

| Round113 证据 | 字节 | SHA-256 |
|---|---:|---|
| `tools/benchmark_resources.cpp` | 10,941 | `d7f0d8c1a8c1e378b5cb4e10db20c4749424a2d81aa128ad8af14236fc1b38f4` |
| `benchmark_resources.exe` | 43,520 | `befe035d84935128bc3398e3e15727e4265566ab38780faac498770787c6c8aa` |
| `compile.log` | 24 | `d1930ce448a7348ba72a09a5a1e9b4f2e3ca42b1aac4b194a558bfd5cf07cb98` |
| `resources_640x480.log` | 2,810 | `734309d9c0bde73e893699407bf60422b52e5c42df03cbffbb9a5202ea453f4a` |
| `resources_160x120.log` | 2,801 | `a4d58ed9ecfe4997ba5e6afe71b5f91be1f3304e3e64ce4c81f2eba152188aab` |

## Round114：100 次独立进程重复与逐次审计（R14.3／R14.4 仍为候选）

新增标准库驱动 [run_resource_repeat.py](tools/run_resource_repeat.py)，固定调用 Round113 的 `benchmark_resources.exe`，不改工具或库。每个几何重复 100 次，每次都是全新独立进程并完整运行默认流和 Timed 流；逐次捕获 stdout/stderr、检查返回码 0 和空 stderr，再解析全部 8 条资源行、2 条 reset 与末尾 `R14_RESOURCE_OK`。审计要求阶段顺序、几何及帧数、default/timed 同口径计数、观察点 handles/threads 恒定、返回净块 0、reset 保留净增 0 且帧计数归零、最终句柄及线程 delta 均 0。任一失败或超时（默认 30 秒）即退出 1，不写成功报告；参数或缺失可执行文件退出 2。

实际运行 `--iterations 100 --timeout 30` 退出 0：**200 次独立进程执行、307,200 个已接受流帧，失败 0，总耗时 341.823 秒**。640×480 条件为 100 次进程、102,400 接受流帧、205,000 次分配调用和 205,000 次释放调用；160×120 条件为 100 次进程、204,800 接受流帧、409,800 次分配与 409,800 次释放。合计 614,800 对分配/释放；这些是两流工具测量的调用总数，不是唯一分配地址、峰值内存或热点。每次进程结束句柄、线程增量均为 0，未观察到返回块或 reset 保留块漂移、进程失败或超时。该结果是重复全新进程的有限稳定性旁证：**未在同一对象上长时间连续运行，未做配置切换、设备故障恢复、并发、共享 DLL、失败注入或跨平台检查，R14.3、R14.4 均不据此验收**；驱动未接入 CTest／CI，不作为数据竞争或泄漏证明。

| Round114 证据 | 字节 | SHA-256 |
|---|---:|---|
| `tools/run_resource_repeat.py` | 5,763 | `330e66acc2560e534ae30d60864d7c5261f81cc1e65efa9e132e63e36d76711c` |
| `unified/explore/c_round114_resource_repeat.log` | 107 | `f14aa61a056c77b7cead74c1d5a4bd474dd1f8af1d26e66899f66a4b78af5d1b` |
| `unified/explore/c_round114_resource_repeat.json` | 768 | `e97d7e747521431334cd251fd27961ab8fce2f07eb4bbf082ba7789430af022a` |

## Round115：同一对象连续多周期清空复用（R14.4 仍为候选）

新增独立 [soak_streams.cpp](tools/soak_streams.cpp)，复制 Round113 的统计命名空间但改用独立 `main`，保留旧工具及证据。只创建一个 Default 和一个 Timed 实例（频率 10,000,000、baseline 0、`start_engine(0,0.0)`）；每周期两流各接受 512／1024 帧，时间戳与 ticks 跨周期单调递增，随即分别 `reset` 并核对帧数归零。测量开关包含构造至析构，周期行记录两实例在 reset 后仍各保留 1 个在册块，故行内 live=2、peak=4；析构后返回净增 0。输出同时记录整进程工作集／私有字节、句柄及线程快照；**退出判定只要求全部周期成功、reset 归零和返回分配块净增 0，线程/句柄仅诊断，不当作无泄漏或无竞争判定**。

初次长时间实跑发现线程快照从 4 变 1（640×480 周期中期），导致初版以线程 delta 判失败退出 1、却已写出全部周期和析构后分配平衡。该现象说明整进程线程计数可随运行库工作线程启动/退出变化，不能作为库线程泄漏门槛；最终工具保留证据字段、将退出条件限定为分配／周期契约，并重编重跑两规模。以下均为最终结果，两次退出 0、stderr 空、编译 `/W4 /WX` 零诊断：

| 规模 | 周期×每流帧 | 接受流帧合计 | 累计分配／释放调用 | 累计请求字节 | reset 行 live／peak | 返回净块 |
|---|---:|---:|---:|---:|---:|---:|
| 640×480 | 30×512 | 30,720 | 61,442／61,442 | 47,190,773,838 | 2／4 | 0 |
| 160×120 | 20×1024 | 40,960 | 81,922／81,922 | 3,935,508,558 | 2／4 | 0 |

总接受流帧 71,680、分配与释放各 143,364 次。640 条件观察到的线程采样集合 {1,4}，160 条件 {4}；handles 恒为 46。640 工作集在周期行 8,974,336–9,027,584 B、私有字节 5,226,496–5,337,088 B；160 工作集 4,751,360–4,763,648 B、私有字节恒 1,036,288 B。这些整进程采样范围不能当作库独占峰值；分配调用增长是每周期新分配，不是驻留泄漏，累计请求字节也不是峰值。该试验只在同一主线程串行复用两对象约 7.2 万帧、未覆盖配置变化、设备异常恢复、长期时长、共享 DLL、并发或故障注入，R14.4 与 R14.3 均保持候选。

| Round115 证据 | 字节 | SHA-256 |
|---|---:|---|
| `tools/soak_streams.cpp` | 8,844 | `182362c6ae45c8e723be8df0fbfccf7ef4462a2af19ab54a801e2f766597e0f5` |
| `unified/explore/c_round115_soak.exe` | 36,864 | `9931426537969f0ceff82cc079ba5e8f4d51e2f23ebcd34b678e73896c77eef6` |
| `unified/explore/c_round115_compile.log` | 17 | `2ba63e8a480f478f4dac623295c53b3cdeadd9b16a8d334ac1ba3501a80d60d4` |
| `unified/explore/c_round115_soak_640x480.log` | 7,980 | `3847e194a7b70b45cb1942dd5d38933177b8eaae8fcb1d7a1a534ab1d0f6d0e8` |
| `unified/explore/c_round115_soak_160x120.log` | 5,453 | `ddfebc678d324e5a3969d636242e3ad726d50a21689f03cd9379938229a8e708` |

## Round116：自动重放并审计同对象 soak 矩阵（仍为 R14.4 候选）

新增标准库驱动 [run_soak_matrix.py](tools/run_soak_matrix.py)，自动运行 Round115 可执行文件的两种固定条件，保存规范化 UTF-8/LF 原始日志并生成机器报告。驱动逐行校验周期数量、两流接受及重置、各周期 live=2、分配/释放累计公式、返回块平衡、handles 稳定和末尾诊断标记；失败退出 1，参数/缺失可执行文件退出 2。实际 `--log-dir unified/explore/c_round116_soak --report unified/explore/c_round116_soak_report.json --timeout 180` 退出 0：`SOAK_MATRIX_OK conditions=2 cycles=50 accepted_stream_frames=71680 allocations=143364 failures=0 elapsed_s=93.035`。640×480 本次观察到线程采样 {1,4}，再次说明仅诊断；两规模 handles=46、返回净块 0，分配累计与 Round115 一致。工作集范围可与 Round115 不同，是独立进程采样，不作固定内存承诺。缺失可执行文件实测退出 2、无报告。该驱动仍未接入 CTest/CI，不改变 R14.4 候选边界。

| Round116 证据 | 字节 | SHA-256 |
|---|---:|---|
| `tools/run_soak_matrix.py` | 4,260 | `0092ceb7bec689f4993554caa08f3a9e815d40c158ba8b8bc6e2897fb455749a` |
| `unified/explore/c_round116_soak_report.json` | 1,181 | `0bc01b07a9b8663f215d8aa3b61b320dbd9a664403a1a356c50fa10494d5dbde` |
| `unified/explore/c_round116_soak/soak_640x480.log` | 7,980 | `d89d23d880d226b6dd652b20fc8d61726645fc56a27f099cb460b5841512d0d5` |
| `unified/explore/c_round116_soak/soak_160x120.log` | 5,453 | `dd07dac89c2e0181afeda85161183e5c72bbd09501193f2cb1cc68e802b8ace0` |

## Round117：资源采样与验收判定解耦

自查发现 Round116 驱动仍把进程级 handles 采样当作通过门槛，且终行只核对固定标记，未核对终行分配/释放计数与周期日志的余额关系。这会把诊断快照误作资源验收，也漏检终行计数损坏。现驱动改为线程和 handles 仅收集样本；周期计数、重置、返回净块、终行分配/释放平衡独立校验。报告升为 `vibra-portable.soak-matrix.v2`，以 `observed_handle_samples` 记录样本范围。

对真实日志做内存变异自测：改变 handles/threads 后仍接受并报告新样本；破坏接受帧数或终行释放累计后分别报 `cycle acceptance`、`terminal accounting` 拒绝，三例通过；未改原始日志。最终驱动 92.235 秒实跑退出 0，仍是 50 周期、71,680 流帧、143,364 次分配、失败 0。仅修正实验审计器，不是库缺陷修复、长期稳定性证明或 R14.4 验收；不接入 CTest，进度不变。Round116 报告保留为历史 v1。

## Round118：驱动审计的可重复合成自测

新增 [selftest_soak_matrix.py](tools/selftest_soak_matrix.py)，只导入 Round117 驱动并构造内存合成日志，不读原始证据或执行被测程序。3 周期×每流 4 帧的规范日志被接受；只改 handles/threads 后接受并记录新样本；破坏每周期接受帧数或终行释放累计分别被 `cycle acceptance`、`terminal accounting` 拒绝。实际退出 0，输出 `SOAK_AUDIT_SELFTEST_OK unchanged_accepted=true diagnostic_samples_changed_accepted=true corruptions_rejected=2 names=accepted_frames,terminal_release`。脚本 2,410 B／`075db6ca1b21625dbef1d91f5c6b72f57eed7d7aa0affda1ea2fd3db680d3e2f`，规范化日志 151 B／`54aeb093c3a6bff7fabdd363dbef51424f85f3f116fd654131ee43b6c6ee87f2`。合成测试只验证审计器的判定，不是库功能测试、vanilla探针或 R14.4 验收；不计 C 进度。
