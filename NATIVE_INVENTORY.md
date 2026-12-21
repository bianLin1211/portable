# 原生二进制对象清单：R01.1 验收记录

日期：2026-12-18（Round 104 首次验收；Round 106 v2 锚点修订）。本项只读取固定
`ViEngine.dll` 的静态分析事实，建立可重复、可增删比较的分母；**不执行原生函数、
不扩大数值金标覆盖，也不改变 portable 库、公开头、验证器或 CTest 数量。**

**当前权威清单是 Round106 的 [v2](native_inventory/viengine_x64_v2.json)。**
Round104 的 v1 保持冻结；Round105 做对象证据状态时发现三个历史直接原生捕获的
RVA 未进入 Ghidra 函数表。Round106 在相同原始事实之上通过显式、带文件指纹的
[证据锚点](native_inventory/oracle_anchors_v1.json) 接纳三项为有界 partial；不重写
v1、不修改 Ghidra 分析、不伪造原型或函数体边界。对象账详见
[OBJECT_EVIDENCE.md](OBJECT_EVIDENCE.md)。

## 固定样本与工具链

| 对象 | 固定事实 |
|---|---|
| 样本 | `Vibraimage_SDK/run/ViEngine.dll`，5,109,760 B |
| SHA-256 | `5b58bde149b27d0d48acae17304d8cd98d67d09cbea929e8b81b6635c3de977f` |
| MD5 | `669fd5fc8355e644c17e6e07eeb39d31`，与 Ghidra `Program.getExecutableMD5()` 一致 |
| 分析事实 | Ghidra 11.0.3 PUBLIC 的既有 `unified/ghidra_proj` / `VibraV10` 项目，PE、`x86:LE:64:default`、基址 `0x180000000` |
| 读取方式 | `-process ViEngine.dll -noanalysis -readOnly -postScript NativeInventoryExport.java` |

导出器是 [NativeInventoryExport.java](tools/NativeInventoryExport.java)。它仅读内存块、函数、
符号与初始化数据；不保存项目、不将原始字节改写成代码、不推断“安全”或“已实现”。
固定数据库和工具版本下两次只读导出逐字节相同；从零重新导入/重新分析是否得到相同
名称与函数边界没有测试，因此发布基线锁定的是该固定分析状态，而不是对 Ghidra
任意版本的跨版本承诺。

## 事实表

当前规范清单 [viengine_x64_v2.json](native_inventory/viengine_x64_v2.json) 为单行 UTF-8 JSON，
9,300,058 B，SHA-256 `211038f564aec14ad8b00bd27565f304d8c78b3f878feeef282a9dd68938bda2`。
历史冻结 [viengine_x64_v1.json](native_inventory/viengine_x64_v1.json) 为 9,296,841 B，
SHA-256 `f46a3ef2590ee4eec9639e610fd7d343c7d0ed33b1751c7cc76ea5f3d0462b1f`。
地址同时保存 VA 与相对基址的 RVA；原始 TSV 计数由规范化校验，v2 仅额外加入下列
三条指纹锚点，Ghidra 原始事实与 v1 完全一致。

| 类别 | 数量 | 含义及边界 |
|---|---:|---|
| 初始化内存块 | 9 | PE 的 Headers/.text/.rdata/.data/.pdata/.rsrc/.reloc 及 Ghidra `tdb`；另有一个未初始化 `.data` 块留作分析上下文，不冒充初始化数据 |
| Ghidra 函数 | 3,863 | `getFunctions(loaded, true)` 在已加载且初始化地址集合中的函数对象；不是全部潜在代码或未识别间接入口的证明 |
| 直接原生指纹锚点函数 | 3 | v2 新增 `0x386220 threshold_f32_gt_mask255_in_place`、`0x386390 accumulate_nonzero_rows_u32`、`0x3874d0 round_f32_to_i32_nearest_even`；历史直接原生捕获且哈希绑定 README/测试/TSV，非 Ghidra 反编译定义 |
| v2 函数对象合计 | 3,866 | 3,863 Ghidra 函数 + 3 指纹锚点；锚点原型和体边界为空，不计入入口别名、thunk、方法或指针槽目标 |
| 入口标记函数 | 117 | 函数入口处有 `isExternalEntryPoint` 符号的地址；116 个地址带 PE 修饰导出名，另 1 个是 CRT 的 `entry`，不能算 117 个 SDK 方法 |
| PE 修饰导出名 | 121 | 固定 `exports.tsv` 的 121 个名称按 RVA 归并到 116 个函数入口；`GetProfileBinEx`/`GetProfileStringEx`/`ReadURL`/`md5` 共址，三个 `Write*` 共址；函数对象保留别名集合而非重复计数 |
| C++ 方法名函数 | 266 | 入口关联符号中有 `::` 限定名；包含编译器/CRT/ATL 与内部类，不等于 266 个已迁 portable 方法，也不以名称猜测语义 |
| thunk 函数 | 152 | Ghidra 的 `isThunk`；4 个指向清单内函数，148 个指向外部导入目标。外部目标只保留原始目标标记，不伪装成模块内函数 |
| 原始符号行 | 32,198 | 3,863 个 Function 符号 + 28,335 个别名/标签等；后者按地址合并为 27,805 个地址实体 |
| 非入口地址实体 | 27,805 | 同址全部名称、primary、标签/函数符号类型、来源和 block 保留；其中 21,029 个在可执行 block（代码内标签等），6,776 个在非执行 block（数据、节头标签、RTTI 标注等）；后者不是一个已验证语义常量数 |
| `::vftable` 标签 | 107 | 名称精确以 `::vftable` 结尾的地址实体 |
| `::vftable_meta_ptr` 标签 | 108 | 与 vftable 元数据指针有关，单列而不与 vftable 基址混淆 |
| 函数指针值槽 | 577 | 初始化、非执行 block 内自然 8 字节对齐的指针长度字，其值恰好等于清单内函数入口；.rdata 568 个、.data 9 个，指向 353 个不同入口 |

指针值槽是**静态候选位置**：它覆盖固定 DLL 中可观察的 vtable/回调/派发型直接函数
指针材料，包括重复槽位，但不证明运行时一定经该槽调用。相对偏移、压缩编码、非 8
字节对齐、可执行节内指针、指向函数中间或未识别入口的值不在这个集合内；不得将
577 解读为运行时实际调用的回调总数或全部间接调用图。

## 稳定 ID 与规范格式

当前 `schema=vibra-native-inventory-v2`；v1 schema 仍由工具识别用于历史复核，
不允许把 v1 与 v2 直接混比。稳定 ID 对 v1/v2 同址保持相同：

```text
viengine-x64.fn.0x<RVA>
viengine-x64.addr.0x<RVA>
viengine-x64.fnptr.0x<槽所在RVA>
```

RVA 为小写无前导零十六进制；指针槽用 `target_function_id` 引用函数，避免另造
不稳定索引。对象按模块名 + 类别 + RVA 定位，新增/删除其他对象不重新编号。
Ghidra 函数保存原始修饰/反修饰名称集合、`prototype`、入口别名、体字节数、
thunk 目标等；原型均取得，无一占位错误。v2 的三个锚点显式有
`ghidra_defined=false, prototype=null, body_bytes=null, provenance=…, evidence=[…]`；
它们的 ID 不表示已恢复原型。对 Ghidra 函数，签名变化仍是固定地址对象的
`FN_CHANGED fields=prototype`，不是靠数组序号或名称猜身份；锚点仅以 RVA/名称和
原生证据身份加入其 partial 状态，不声称全函数语义已验证。模块大小、SHA-256、
MD5、基址等单列为 `module`。

## 复算、验证与差异

标准库工具 [check_native_inventory.py](tools/check_native_inventory.py) 不依赖第三方包：

```powershell
# 当前 v2：原始事实 + 指纹锚点；逐步重读所有锚点证据散列
python -X utf8 portable/tools/check_native_inventory.py verify `
  --raw unified/explore/c_round104/raw_a `
  --binary Vibraimage_SDK/run/ViEngine.dll `
  --anchors portable/native_inventory/oracle_anchors_v1.json `
  --baseline portable/native_inventory/viengine_x64_v2.json

# 历史 v1：不传 --anchors，仍须匹配原冻结散列
python -X utf8 portable/tools/check_native_inventory.py verify `
  --raw unified/explore/c_round104/raw_a `
  --binary Vibraimage_SDK/run/ViEngine.dll `
  --baseline portable/native_inventory/viengine_x64_v1.json

# 自测，或将另一次导出写为候选；不要将 --output 指向冻结基线
python -X utf8 portable/tools/check_native_inventory.py selftest
python -X utf8 portable/tools/check_native_inventory.py snapshot `
  --raw unified/explore/c_round104/raw_check `
  --binary Vibraimage_SDK/run/ViEngine.dll `
  --anchors portable/native_inventory/oracle_anchors_v1.json `
  --output unified/explore/inventory_v2_candidate.json
```

`verify` 先核对原始 TSV 头、RVA/block 一致、计数、唯一性、thunk 引用、指针槽
目标与实际 DLL 的 MD5；v2 还验锚点模块 SHA、唯一名称/ID、非空 provenance、
每个证据路径的字节数与 SHA-256、可执行块/函数体/已有对象不碰撞。再从事实重新
生成规范对象并严格比较（v1/v2 不可混比）。相同退出 0；任何
module/summary/block、函数、地址实体或指针槽的增、删、改输出确定性
`NATIVE_INVENTORY_DIFF` 和 `NATIVE_INVENTORY_FAIL differences=N`，退出 1；
输入或工具错误退出 2。`snapshot` 用同样验证写候选，便于受控建立新版本；
`diff --before OLD --after NEW --report FILE` 只比较两份规范清单。

重新取得原始事实时，在已固定分析项目上执行只读 Ghidra 导出（输出到新目录）：

```powershell
$root = (Get-Location).Path
$gh = "$root\unified\tools\ghidra_11.0.3_PUBLIC"
$java = "$root\unified\tools\jdk-21.0.13.1+2\bin\java.exe"
$ghHome = (($root + "\unified\ghidra_home") -replace '\\','/')
& $java "-Duser.home=$ghHome" "-Dapplication.cachedir=$ghHome/cache" `
  '-Djava.system.class.loader=ghidra.GhidraClassLoader' '-Dfile.encoding=UTF8' `
  '-Duser.language=en' -Xmx2G -cp "$gh\Ghidra\Framework\Utility\lib\Utility.jar" `
  ghidra.Ghidra ghidra.app.util.headless.AnalyzeHeadless `
  "$root\unified\ghidra_proj" VibraV10 -process ViEngine.dll -noanalysis -readOnly `
  -scriptPath "$root\portable\tools" -postScript NativeInventoryExport.java `
  "$root\unified\explore\inventory_raw_check"
```

正式取证通过 Python `subprocess` 以同一参数调用 Java、二进制捕获 UTF-8 日志，
避免 Windows PowerShell 重定向的 UTF-16 包装。上面的 PowerShell 形式也已对新的
临时输出目录实际运行、用本检查器复核得到基线同一 SHA-256 后清理；变量使用
`$ghHome`，以免与 PowerShell 的只读自动变量 `$HOME` 冲突。
`unified/run_ghidra.ps1` 的自动执行策略检查未作为取证路径。

## 本轮实测证据

Round104 初始工具 SHA-256：Java `61f346f8d4184a6d1091b6b0ef1d3e08f72fb42dba4df96205f99139915c2375`
（6,856 B，147 行）；当时 Python `1075b095…`（19,053 B，374 行，历史证据
由当次日志记录）。Round106 当前 Java 不变；Python 23,424 B／442 行，SHA-256
`a56c3097f2cdd9b159554a3818533c4caf0f02241dfd7ed6f73f0ab8df286859`。
原始导出 `a`、`b` 各自实际退出 0，并报告
`NATIVE_INVENTORY_RAW_OK functions=3863 symbols=32198 pointer_slots=577`。

| 原始 TSV（`unified/explore/c_round104/raw_a`） | 字节 | SHA-256 |
|---|---:|---|
| `meta.tsv` | 349 | `4727c38b7e0121f28e2f6d96ea5e2dfa76d1e95a7c2e0eb6088f6bc22ec27cfc` |
| `memory_blocks.tsv` | 593 | `ff1b9dd6a8f81f050f5a04d6a4e98061d9b3a0d0a4098afc05a7b92945b99add` |
| `functions.tsv` | 360,296 | `675d448a1b8f39e28cba6a0b31916600a17d4dd798cad32f338f61ea93a08082` |
| `symbols.tsv` | 2,192,349 | `49d5e7bc690a95ac2f46c157be81d41d42e99907668f58ea14de5d1d077a13de` |
| `function_pointer_slots.tsv` | 26,007 | `1b47a96f7e9b70f1cf0ea3192c438151400c29398708b3e286c91a5bdca2adea` |

两次独立只读导出五个 TSV 均逐字节相同。`snapshot.log`（158 B）与两次
`verify_a.log`、`verify_b.log`（各 149 B）均退出 0 且报告同一清单散列；两份
`verify-*-report.json`（各 304 B）同为 `compatible=true, differences=[]`。
`selftest.log`（98 B）退出 0：
`NATIVE_INVENTORY_SELFTEST_OK unchanged_accepted=true mutation_kinds=9 duplicate_id_rejected=true`。

真实基线的四份**隔离、人工**变异只在本次差异测试临时存在，均非发布清单：

| 变异及实际拒绝结果（exit 1） | 原始日志字节 / SHA-256 |
|---|---|
| 删除一个真实函数，`FN_REMOVED … fn.0x3a1190`，差异 1 | 105 / `bf75036073e893a37de5c4e217898edeba5b9d4d0f02cc5e5c73f0c69b555c25` |
| 追加一个合成函数，`FN_ADDED … fn.0x3a1290`，差异 1 | 103 / `24ba26091844d408ed72e8386ee2b551f7be9533f8b02af7ca82683a2b2d83bd` |
| 删除 RVA 0 的一个地址实体，`ADDR_REMOVED … addr.0x0`，差异 1 | 110 / `aaae4c50ad5f3b47222869b03b099cd43656987736b5069903a22bc636e90f3e` |
| 改写首个函数原型，`FN_CHANGED … fn.0x12404 fields=prototype`，差异 1 | 121 / `187dd188d6c1e32635036b35a801e503109a118baaf6b530c50acccc082874cd` |

导出 A/B 日志各 3,747 B，SHA-256 分别为
`9959b69d5f30d3d0557018ee34170ba33f488f91240e5ac4800b7daa2a0088be` /
`f6a7430599a9cee367a6292d1293e1544d5cd36b8a412ed2346b46ad894ab041`。
最终证据目录保留原始导出 `raw_a`、两次导出日志、快照/自测/复核日志、两份复核
报告及四份差异日志/JSON，共 **2,590,433 B**。已删除第二份原始导出 `raw_b`、
第一份候选清单及四个大型人工变异 JSON；它们可从保留的固定项目、工具和日志重建。

## Round106：受控 v2 升级与证据

- [oracle_anchors_v1.json](native_inventory/oracle_anchors_v1.json) 为 2,885 B／64 行，SHA-256 `59b5a87726dff16358b2bc71a94113fef1dbd95ae50a88291e5ef0d7a7102360`。三个锚点具有固定 DLL SHA、历史直接原生捕获的来源说明，并各绑定 README、验证器源码、原生 TSV 的路径/字节数/SHA-256。它们是证据索引，不是 Ghidra 恢复的原型。
- v2 清单包含 3,866 个函数、27,805 个地址实体、577 个指针槽。`NATIVE_INVENTORY_OK functions=3866 address_entities=27805 pointer_slots=577 sha256=211038…` 由 `snapshot`/`verify` 实际退出 0；原 v1 `verify` 仍输出 `functions=3863 … sha256=f46a3ef2…`。selftest 仍接受未变输入，拒 9 类损坏及重复 ID。
- 三个负向锚点测试均退出 2：改坏验证器证据一个字节报 `evidence fingerprint mismatch`；重复锚点报 `duplicate id or name`；将锚点改为既有函数入口报 `address already represented`。没有更新真实锚点或候选基线。
- 同一 v2 清单被 [对象证据状态账](OBJECT_EVIDENCE.md) 的 v2 规则逐项赋值：32,248 个对象，`verified=0, partial=26, not_started=10142, excluded=22080`，`unanchored_evidence=0`；三锚点由 v1 的未锚定缺口变成 **有界部分验证**，不是已验证。将锚点状态改成 verified 或删除其绑定证据的篡改副本都退出 1。
- Round106 stdout 在该证据目录 `unified/explore/c_round106/`，共 12 文件；关键散列、工具/注册表/状态文件指纹见 [OBJECT_EVIDENCE.md](OBJECT_EVIDENCE.md)。旧 `unified/explore/c_round104/` 原始 TSV、日志、拒绝报告保留；仅清理重复的早期运行日志与临时坏输入。原始 Ghidra 项目、native DLL 和 portable 库/测试均未修改。

本项完成“有稳定分母并能量化增删”的 R01.1；[对象证据账](OBJECT_EVIDENCE.md) 在
v2 为每个对象赋状态并保留限制。v2 三个锚点只修复既有证据到固定清单的绑定，
**不宣称已穷尽全部机器码入口、恢复锚点原型/边界或完成全部行为验证**；R01.3、
实时/报告/硬件/托管 CI/许可证与整 SDK 目标仍未完成。
