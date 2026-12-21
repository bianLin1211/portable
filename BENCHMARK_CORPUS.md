# 基准语料与配置清单（R11.1 候选，Round108 扩充）

这份清单固定后续基准和整链金标所用输入的**字节、内容、角色和配置意图**。Round108 增加了受控派生媒体及两个配置条目，使验证从单一 MJPEG/30 fps 真实工作区材料扩展到多种分辨率、编码、像素格式和帧率。但派生材料不是独立原厂采集，也不能替代完整支持矩阵；**R11.1 仍未验收、未勾选**。当前 C 为 **19/83**、余 **64**，R11 为 **0/5**。清单不运行原厂 SDK 或 portable 数值库，不交付新金标、差异修复、性能数据或发行包。

## 固定产物

| 产物 | 字节 | 行数 | SHA-256 |
|---|---:|---:|---|
| [机器清单](benchmarks/corpus_v1.json) | 34,027 | 1001 LF | `f0bb8cc63815fe2b6e2e5c10e3eb743fb07089d1c466ed02560c6eece23a245b` |
| [受控媒体生成器](benchmarks/make_media_v1.py) | 2,308 | 50 LF | `73e6df2344a9105eb2d86fe108fa6472337cf75a44151574804680c7dc79895f` |
| [标准库检查器](tools/check_benchmark_corpus.py) | 14,206 | 200 LF | `fb40a1b88fe33bbc7a1ab9980961b6fa9434d2e30da38b1698a10cb411ba5276` |

schema 为 `vibra-benchmark-corpus-v1`，版本仍为 `1.0.0`。资产路径相对仓库根，固定 POSIX 路径；检查器实际读取每个文件，校验存在性、常规文件、字节数、完整 SHA-256、分组计数、顺序、配置分组引用和摘要别名。成功不表示文件系统被强制只读；改动字节会被门禁拒绝。本清单版本扩充前是 45 条／42 份唯一内容、227,533,084 B、3 个配置；不是对旧证据的追溯改写。

## 固定输入：49 条路径，46 份唯一内容

**总计 228,629,344 B；49 条路径中 3 条是同一内容的别名，因此唯一摘要为 46。** 初始 45 条／42 份的内容和字节未改，新增四条均为 `<repo>/portable/benchmarks/media_v1/` 下的常规文件。

| 组 | 条目 | 原始字节特征 | 角色和边界 |
|---|---:|---|---|
| `offline_video` | 4 | 196,191,516 B；AVI／MJPEG Baseline／`yuvj420p` 640×480、30 fps | 四段真实工作区视频 `sxt_640x480.avi`、`kjw.avi`、`lin_640x480_mjpeg.avi`、`zlx.avi`；既测不同真实内容、长度，也保留单一原厂输入维度这一事实。 |
| `derived_media_variants` | 4 | 合计 1,096,260 B | 从 `sxt_640x480.avi` 前五秒独立编码生成，不冒充原厂采集。元数据及解码结果见下。 |
| `frozen_native_frames` | 4 | 每个 921,600 B；640×480×3 packed BGR24 | 冻结原厂／上游单帧，用于直接字节和单帧结果对照。 |
| `stateful_raw_sequence` | 30 | 每个 921,600 B；`f0.000` 至 `f2.900` 按序 | 已冻结的有序 BGR24 帧，保留预热、状态依赖和历史；不按文件系统顺序消费。 |
| `numeric_boundary_arrays` | 7 | 每个 1,024 B；256 个 little-endian binary32 | `f1x_synth_{a,b,c}.f32` 与 `f1x_sink_{110p5,111p5,112p5,116}.f32`；低层边界输入，不是视频或整链工作负载。 |

旧别名保留：`raw.native_source_snapshot`、`raw.input_f2_900` 与 `stream.f2.900` 是同一摘要的三条路径；`raw.input_gray_f0` 与 `stream.f0.000` 是同一内容的两个路径。其余原条目仍由清单逐项固定散列。

### 受控派生媒体的字节与编解码属性

生成器只读真实源，以固定 FFmpeg 参数写新文件；`-map_metadata -1`、`-fflags +bitexact` 和视频 bitexact 标志排除随机元数据。清单明确记录 `derived: true`、`role_tag: controlled_derived_not_native_capture`、统一派生 recipe、编解码器、容器、宽高、帧率、像素格式和解码帧字节数。像素格式是**解码器输出**；转换到分析器用的 packed BGR24 是外部 FFmpeg 预处理，不能据此宣称色彩转换已被原厂认证。

| 文件（位于 `portable/benchmarks/media_v1/`） | 字节 | SHA-256 | 解码器输出及受控变化 |
|---|---:|---|---|
| `sxt_1280x720_mjpeg_15fps.avi` | 436,928 | `245efae79289697571faa2964c8cddd9fb8928c2e8ec4a56177753298ee9899f` | MJPEG Baseline／AVI，`yuvj420p`，1280×720，15 fps，16 帧；向上缩放不增加场景细节。 |
| `sxt_160x120_h264_25fps.mp4` | 8,972 | `a560ade002da3d1be6f960efc13069779ae5bd284214bec2388b15e323cbfcfb` | libx264 Constrained Baseline／MP4，`yuv420p`，160×120，25 fps，50 帧；更小画面和时间抽样。 |
| `sxt_320x240_gray8_rawvideo_5fps.avi` | 620,320 | `44ab352a0c0542d468c376210b4d5878c12c2eff9e4675175b66ff4aefbd24dd` | rawvideo／AVI，单通道 `gray` 8 位，320×240，5 fps，8 帧；只是受控灰阶来源。 |
| `sxt_320x240_mpeg4_10fps.avi` | 30,040 | `ef468d1400a30895058663b84f9167232dbf5eb4d8be32dad0a469b2879008ea` | MPEG-4 Part 2 Simple／AVI，`yuv420p`，320×240，10 fps，32 帧。 |

两次生成到不同新目录得到逐字节相同的四文件，`reproduce_equal=true`。四文件均另行用无输出解码器完整解码，返回 0 且错误输出为空；附带 FFmpeg 的只读信息查询返回 1 仅因未指定输出，不当作成功解码证据。见[派生记录](<../unified/explore/c_round108/derive.log>)与[逐文件校验记录](<../unified/explore/c_round108/validate.log>)。

## 五个配置意图

配置条目只固定输入角色、调用路径和参数意图，尚不是原厂整链金标或新的运行结果。四条迁移配置分别覆盖常规离线切片、直接原始输入、数值低层边界、受控派生几何，以及一个显式计时包装器配置。

| 配置 ID | 固定输入与路径 | 参数／范围限制 |
|---|---|---|
| `offline_video.default_migrated_slice` | 四段原始 AVI → FFmpeg 解码／转 BGR24 640×480 → 新建 `DefaultStreamAnalyzer(640,480)` 默认 F1X／128 点频谱／ProcDT | 无 ROI、阈值或 LUT 覆盖；时间用 `frame_index/30` 合成均匀值，不是容器 PTS；保留单一真实维度限制。 |
| `offline_video.derived_controlled_slice` | 四段派生媒体各按登记宽高解码；对 gray 或平面 YUV 明确先转 packed BGR24（行跨距 `3×width`），再建 `DefaultStreamAnalyzer(width,height)` | 使用各资产几何；默认 F1X、128 点频谱、rotation 0、默认 ProcDT；每段新实例，无中途重置；合成时间 `frame_index/nominal fps`。仅声明受控覆盖，不是颜色精度或 native 等价证明。 |
| `native_raw.default_stream` | 冻结单帧或严格按序的原始 640×480 BGR24 → 默认 `DefaultStreamAnalyzer`／调用者 binary64 时间 | 无额外解码、无外部预处理误差；有序流新实例，预热和历史不被重置。 |
| `native_raw.timed_default_stream` | 相同原始 BGR24 → `TimedDefaultStreamAnalyzer(640,480,10000000.0,1.0)` → `start_engine(0,0.0)` → 有序 `push` | QPC 域整数 tick 建议 `333333,666666,…` 以合成名义 30 Hz 节奏；binary64 timestamp 建议 `frame_index/30.0`。这是新声明的计时包装器意图，不是新原生结果。 |
| `numeric_boundary.low_level_only` | 七个 float32 数组由各自已登记低层验证器消费时固定字节与数量 | 无视频几何、无时钟／状态机、无端到端配置语义；结论仍归原验证器，不由清单升级为整链覆盖。 |

## 为何仍不验收 R11.1

- **改善是真实的，但样本来源仍单一。** 四个新视频几何／编码／帧率来自同一个真实片段的五秒派生；它们能验证多格式解码、几何分支和帧率处理，却不是四个独立采集场景。只有原四段 AVI 是独立真实内容，而且这四段本身仍同为 640×480／MJPEG／30 fps。清单不把同源派生说成原厂声明矩阵。
- **声明支持范围仍广于固定输入。** 库接受大量合法几何、系数与输入开关；四个新增尺寸和七个低层数组不是极值几何、全部阈值／增益系数、全部 ROI 布局、异常恢复或全流程参数组合证据。五配置已加入计时包装器与派生离线分支，但仍没有系统枚举所有公开配置，也未证明每个配置有原生整链金标。
- **本阶段只固定语料与配置意图。** 仍未产生 R11.2 原厂整链调用序列及中间量、R11.3 portable 整链运行器、R11.4 容差／根因分析或 R11.5 独立重放签署。未执行或更改库算法、公开头、安装包、CTest；不宣称符合完整原厂数值、性能或实体硬件结论。

因此 R11.1 保持 `[ ]`，总 C 仍 **19/83、余64**。本扩充提供更可复现的输入基线和配置轮廓，可供后续整链金标选择，但不能用候选数量替换验收条件。

## 复算与实测

```powershell
python -X utf8 portable/tools/check_benchmark_corpus.py
python -X utf8 portable/tools/check_benchmark_corpus.py --selftest
# 可选 --root ROOT 或 --manifest MANIFEST；无 check/selftest 位置参数，--log 不存在。
```

实际检查退出 0：

```text
BENCHMARK_CORPUS_OK version=1.0.0 assets=49 unique_sha256=46 configs=5 bytes=228629344 groups=offline_video=4;derived_media_variants=4;frozen_native_frames=4;stateful_raw_sequence=30;numeric_boundary_arrays=7 manifest_sha256=f0bb8cc63815fe2b6e2e5c10e3eb743fb07089d1c466ed02560c6eece23a245b
```

`--selftest` 退出 0：`BENCHMARK_CORPUS_SELFTEST_OK unchanged_accepted=true rejected_mutations=12`。十二类合成破坏覆盖重复 ID、重复路径、摘要格式、计数、删除资产、路径越界、未知配置组、顺序、数组长度、额外顶层字段、派生标记丢失及派生帧率错误。完整 CLI 对隔离副本只篡改一个派生文件摘要的实际运行退出 1，报告 `SHA_MISMATCH derived.sxt_160x120_h264_25fps`、`differences=1`；临时副本已删除。结构错误应退出 2，字节／摘要不一致退出 1。

Round108 原始证据位于 `unified/explore/c_round108/`：[derive.log](<../unified/explore/c_round108/derive.log>) 222 B／5 LF／`9583f1bb59ac86b7e8d07233a0b41224456cb78608f88e35a892aa325b0c1c8d`；[validate.log](<../unified/explore/c_round108/validate.log>) 1,926 B／25 LF／`f3f1bbec5c68e39ff68df550d39f7d68bb185f28651837c122bf20265e71920f`；[check.log](<../unified/explore/c_round108/check.log>) 290 B／1 LF／`11572218b70fdb384179ae61d8251b02e8eaadaa3beb0410f51987f4d62b4281`；[selftest.log](<../unified/explore/c_round108/selftest.log>) 75 B／1 LF／`3e75a79e7d029b8ea3ea6c6e1f2e572a09657775fd96142af65aca0b8eba9b4c`；[rejected.log](<../unified/explore/c_round108/rejected.log>) 248 B／2 LF／`f209ed90b9bf9bbcb4beb0a766294d159f14f442490992174c3d24893cc70f73`。日志 UTF-8／LF；诊断均来自实际运行，不改写为托管证据。检查器是独立入口，未接入 CTest、`ci_gate.py` 或托管必需检查。
