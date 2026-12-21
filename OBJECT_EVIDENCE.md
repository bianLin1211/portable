# 原生对象证据状态：R01.2 验收记录（Round106 v2 修订）

日期：2026-12-18。R01.2 在 Round105 首次验收；Round106 把发现的三个
直接原生捕获但未进入 Ghidra v1 函数表的 RVA 纳入 **v2 有指纹锚点的 partial**。
本项是覆盖台账和缺口披露，**不是实现完成率、运行覆盖率或产品支持声明**。
两轮均未改 portable 库源、公开头、算法、验证器、测试向量或 CTest 注册。

## 当前权威输入、输出和职责

| 层 | 文件 | 作用 |
|---|---|---|
| 固定分母（当前） | [viengine_x64_v2.json](native_inventory/viengine_x64_v2.json) | R01.1 原始 Ghidra 事实 + 3 个直接原生证据锚点；9,300,058 B，SHA-256 `211038f564aec14ad8b00bd27565f304d8c78b3f878feeef282a9dd68938bda2` |
| 证据锚点输入 | [oracle_anchors_v1.json](native_inventory/oracle_anchors_v1.json) | `vibra-native-oracle-anchors-v1`；固定 DLL 标识、三个入口名/RVA/来源限定，及每个入口 README、验证器源码、原生向量 TSV 的路径/字节数/SHA-256 |
| 已有叶证据注册表 | [native_object_evidence_v2.json](coverage/native_object_evidence_v2.json) | `vibra-native-object-evidence-input-v2`；固定 v2 输入摘要，声明规则、23 条原有 partial 及并入的 3 条锚定 partial；`unanchored_native_evidence=[]` |
| 规范化状态 | [object_states_v2.json](native_inventory/object_states_v2.json) | `vibra-native-object-states-v2`；生成后 32,248 个对象每个恰有一种状态 |
| 清单工具 | [check_native_inventory.py](tools/check_native_inventory.py) | v1 原样保留，`--anchors` 生成 v2；验证锚点证据指纹、地址/块归属及不碰撞，提供规范化、verify、diff、selftest |
| 状态工具 | [check_native_object_states.py](tools/check_native_object_states.py) | 校验 v2 输入、规则、ID/RVA/类型、每条绑定证据及全文散列；v2 中未提供原生绑定证据的锚点会报错，不会静默继承 basis |

[viengine_x64_v1.json](native_inventory/viengine_x64_v1.json)（9,296,841 B，SHA-256
`f46a3ef2590ee4eec9639e610fd7d343c7d0ed33b1751c7cc76ea5f3d0462b1f`）及
[Round105 的 v1 注册表/状态](native_inventory/object_states_v1.json)继续作为历史冻结
证据保留；v1 文件未改写。R106 的新工具默认只读写 v2。旧清单的原始只读复算
`NATIVE_INVENTORY_OK functions=3863 address_entities=27805 pointer_slots=577
sha256=f46a3ef2…` 仍通过。v1↔v2 schema 不可直接混比；v2 是在同一固定原始事实
上显式新增证据锚点，不是重新运行 Ghidra 分析、不是篡改 v1。

## 三个带指纹的原生锚点

v1 静态盘点后有 3 个真实叶在历史 README/oracle 中有直接原生 RVA 调用记录，但
既不是 Ghidra Function，也不是符号地址实体。它们不是猜测地址；R106 把既有
证据以只读绑定方式纳入 v2，不伪造反编译结果：

| v2 ID / 原生叶 | RVA | 验证器源码 | 原生冻结 TSV |
|---|---:|---|---|
| `viengine-x64.fn.0x386220` / `threshold_f32_gt_mask255_in_place` | `0x386220` | [validate_upstream_float_threshold_mask.cpp](tests/validate_upstream_float_threshold_mask.cpp)，10,851 B，`7e002a48159154ea038ffd65d47e9eda9d3b9dcd782aa99328f52a13fdea285c` | `portable/testdata/native_upstream_float_threshold_mask_vectors.tsv`，4,959,362 B，`8ffc0d5d23aef28e4a52eb48e2b2a6880a55b63d1421ac632cfbafcfbd907c1e` |
| `viengine-x64.fn.0x386390` / `accumulate_nonzero_rows_u32` | `0x386390` | [validate_upstream_nonzero_rows.cpp](tests/validate_upstream_nonzero_rows.cpp)，11,185 B，`3cc84c35f6c0fa24c39acdd15a6bfe7e8997edb692ff0a5c041a944e353a9baa` | `portable/testdata/native_upstream_nonzero_row_vectors.tsv`，5,029,669 B，`b6e407cc93f9446468a822831375e6ef40fa62c62eb066aed76d377ef4fce335` |
| `viengine-x64.fn.0x3874d0` / `round_f32_to_i32_nearest_even` | `0x3874d0` | [validate_upstream_numeric.cpp](tests/validate_upstream_numeric.cpp)，12,647 B，`aba2d9f789be3ba94277c60922b0596c53794456da0332a5c1afa360c2a5a595` | `portable/testdata/native_upstream_numeric_vectors.tsv`，151,568 B，`d9cffb0e9a3e34d5aa25b69530e3d1a4427aca83b9d17c966a657062ee3054e6` |

每项锚点还包含历史 README 证据说明路径及其散列，共三个证据引用。`provenance`
写明直接原生捕获轮次（分别 Round56、58、45）和“Ghidra v1 没有定义该函数入口”
的限制。规范化函数记录为 `ghidra_defined=false, prototype=null, body_bytes=null`，
仅以名称/RVA/证据定位为清单成员；**不声称恢复原生函数原型、体边界或全部控制流。**

清单工具每次 `snapshot`/`verify --anchors …` 都重读锚点及每个证据文件，核对声明
字节数、SHA-256、模块标识、ID/RVA、初始化可执行块地址、不落在现有函数体且不
碰撞已有对象。三个实测错误输入均使真实 CLI 退出 2：改坏测试源证据散列报
`evidence fingerprint mismatch`；重复锚点报 `duplicate id or name`；把锚点移到
已有函数地址报 `address already represented`。临时错误输入删除，发布锚点未改。

## 状态词表与判定

| 状态 | 含义 |
|---|---|
| `verified` 已验证 | 整个原生对象有足够实现、直接原生/portable 对照及边界证据；**当前仍为 0** |
| `partial` 部分验证 | 有直接原生捕获及 portable 值级／支持域对照，仅限已链接入口和已测输入；不外推全部输入、分支、内存或上层配置 |
| `not_started` 未开始 | 尚未建立该对象到 portable 实现、测试或冻结数据的逐项对应；不推断功能不支持 |
| `excluded` 明确排除 | 跳板、布局元数据、分析标签或静态指针槽，不作为独立待实现叶重复计数；每项保留规则、理由和关系 |

状态工具从固定的 v2 摘要、锚点绑定和证据注册表生成，不接受过期输入或仅有文字的
“已验证”。原有 23 条依据 Round105 可复核注册保留；新增 3 个锚点在注册表
`partial` 列表，明确 `mapped_to` 和原来的 README/测试/TSV 引用。对 v2 中
`ghidra_defined=false` 的对象，工具还要求注册表含匹配摘要的绑定证据，并将
`native_provenance` 与 `native_anchor_evidence` 写入最终状态。把任一锚点改成
`verified` 或删除其绑定字段，真实 CLI 均退出 1 并报
`OBJECT_STATE_CHANGED viengine-x64.fn.0x386220`；不是把新行默认算验证。

## 当前完整分布

| 对象类型 | verified | partial | not_started | excluded | 合计 |
|---|---:|---:|---:|---:|---:|
| 函数（3,863 Ghidra + 3 指纹锚点） | 0 | 24 | 3,690 | 152 | 3,866 |
| 非入口地址实体 | 0 | 2 | 6,452 | 21,351 | 27,805 |
| 函数指针值槽 | 0 | 0 | 0 | 577 | 577 |
| **合计** | **0** | **26** | **10,142** | **22,080** | **32,248** |

规则计数：`R-PARTIAL-DOMAIN` 26、`R-NOT-STARTED-FUNCTION` 3,690、
`R-NOT-STARTED-DATA` 6,452、`R-EXCLUDED-THUNK` 152、`R-EXCLUDED-VTABLE` 215、
`R-EXCLUDED-CODE-LABEL` 21,027、`R-EXCLUDED-METADATA` 109、
`R-EXCLUDED-FNPTR-SLOT` 577；总计 32,248。相对 v1 仅多 3 个有锚定证据的
partial 函数；`verified` 不变，`not_started` 不减少，未把缺口消失说成已实现。
`unanchored_evidence_sites=0` 只表示 R105 的三条已知未锚定证据已显式绑定，不
证明 Ghidra 已识别 DLL 中全部间接入口、全部机器码或全部原生行为。

## 复算命令与实测结果

```powershell
# v2 原始事实 + 指纹锚点；不要直接覆盖冻结基线
python -X utf8 portable/tools/check_native_inventory.py verify `
  --raw unified/explore/c_round104/raw_a `
  --binary Vibraimage_SDK/run/ViEngine.dll `
  --anchors portable/native_inventory/oracle_anchors_v1.json `
  --baseline portable/native_inventory/viengine_x64_v2.json

# 独立自测；重算并核对每个对象的 v2 状态
python -X utf8 portable/tools/check_native_inventory.py selftest
python -X utf8 portable/tools/check_native_object_states.py --selftest
python -X utf8 portable/tools/check_native_object_states.py
```

实测：v2 清单 selftest 接受未变输入并拒 9 类损坏和重复 ID；`snapshot`/`verify`
均输出 `NATIVE_INVENTORY_OK functions=3866 address_entities=27805
pointer_slots=577 sha256=211038…`。状态 selftest 退出 0：
`NATIVE_OBJECT_STATES_SELFTEST_OK unchanged_accepted=true
rejected_mutations=7 status_vocabulary=4 invalid_status_rejected=true`；`--write`
生成 `NATIVE_OBJECT_STATES_WRITTEN objects=32248 verified=0 partial=26
not_started=10142 excluded=22080 unanchored_evidence=0
sha256=a6d21a5296d7e67b411a03f028c13afff62618ac9bdaaaf83243b12be26c1e2a`；
普通检查报 `NATIVE_OBJECT_STATES_OK` 同计数同摘要。R105 原有的四类状态文档
篡改、删项、增项、改 basis 和删 unanchored 元数据的负向测试保留在
`unified/explore/c_round105/`；R106 另实测坏锚点散列、重复和地址碰撞均退出 2，
以及锚点升格 verified／删除指纹绑定均退出 1。临时篡改文件全部删除。

## 产物指纹与证据

| 产物 | 字节 | SHA-256 |
|---|---:|---|
| `portable/tools/check_native_inventory.py` | 23,424 | `a56c3097f2cdd9b159554a3818533c4caf0f02241dfd7ed6f73f0ab8df286859` |
| `portable/native_inventory/oracle_anchors_v1.json` | 2,885 | `59b5a87726dff16358b2bc71a94113fef1dbd95ae50a88291e5ef0d7a7102360` |
| `portable/native_inventory/viengine_x64_v2.json` | 9,300,058 | `211038f564aec14ad8b00bd27565f304d8c78b3f878feeef282a9dd68938bda2` |
| `portable/tools/check_native_object_states.py` | 15,872 | `b25f7aedfe2fb0a1b2a7c601ea6197b8f4e3b06d55424cb6e7ededcb9962c343` |
| `portable/coverage/native_object_evidence_v2.json` | 12,157 | `7efcc6f17756a82ce70b291b992e94433a43f710e54e50810bc382bdb3f0de58` |
| `portable/native_inventory/object_states_v2.json` | 3,606,685 | `a6d21a5296d7e67b411a03f028c13afff62618ac9bdaaaf83243b12be26c1e2a` |

R106 原始 stdout 均在 `unified/explore/c_round106/`：v1 原样复核 149 B／
`70cae9d9…`；v2 selftest 98 B／`12040e34…`；snapshot 158 B／
`a59596d3…`；verify 149 B／`8bfb1a16…`；三个坏锚点拒绝日志 121/54/60 B；
状态 selftest 128 B、write 193 B、check 188 B，两个状态篡改拒绝各 114 B。
完整散列记入该目录文件与 README Round106 证据表。R105 历史证据保留；
删除了首轮重复日志及所有临时坏输入，未新增构建目录或向量。验证只证明固定
静态清单与状态账的可重复性和拒绝行为；不等于完整原生函数语义、完整 SDK、
实体硬件或目标平台交付。R01.3、对全部原 SDK 入口的覆盖和上层迁移、
完整目标仍未完成；R01.1 固定可复算事实的范围不等同于穷尽 DLL 全部机器码。
