# CVIEngineProcDT 恢复索引（研究状态，不是生产实现）

此前只查老版本重建源码时没有找到类实现；本次在当前版本的既有反编译资料 `unified/` 中找到了 ProcDT 的方法体。下面记录可复核的入口，避免把“未找到”误写成“原厂没有”。尚未接入 `portable/src`，不能计为 M 或 histH 产出。

## 已存在的资料

- `unified/proc_symbols.txt`：含 `CVIEngineProcDT` 的 vftable/RTTI 标签；只列了标签，不是完整方法符号表。
- `unified/procdt_methods.c`：多个成员函数的 Ghidra 反编译，含 `FUN_180383260`、`FUN_180383320`、`FUN_180383670`、`FUN_1803837c0`、`FUN_1803839d0`、`FUN_180383ae0`、`FUN_180383d40` 等。
- `unified/procdt_add.c`：单独保存的 `FUN_180383320`。
- `unified/procdt_stat_a.c`、`unified/procdt_stat_b.c`、`unified/procdt_array_helpers.c`、`unified/procdt_ctor_ctors.c`：相关统计/数组/构造片段。
- `unified/procdt_add_xrefs.txt`、`unified/procdt_ctor_xrefs.txt`、`unified/procdt_caller_180360800.c`：调用关系线索。`unified/vtable_procdt.txt` 的多数条目看起来不是有效函数指针，不能直接用于签名恢复。

## 可直接定位的两段

`FUN_180383320(longlong self, undefined4 value, int slot)`（`unified/procdt_add.c`）：

- 以 `slot * 0x118 + self` 寻址一槽状态，调用 `FUN_1802d5430`、`FUN_1802d5570` 等辅助函数。
- 读取配置对象指针 `self+0xc30` 的若干索引偏移，并区分浮点输入为零的情况。
- 非零分支对相邻输入及状态成员做差分/混合后，调用 `FUN_180371ea0` 发布多个结果，并更新槽内寄存器。这里只是数据结构层面的描述，不应把局部常数或公式提前当成 F1X/F6 的完整语义。

`FUN_180383ae0(longlong self, void *counts, float *output, longlong state, int slot)`（`unified/procdt_methods.c:395`）：

- 先 `memset(counts, 0, 0x400)`，即输出 256 个 32 位整数的计数缓冲。
- 在 `state+0x20` 指向的 float 数组中先求正值最大值，过滤零和哨兵值；再由该值确定量化和缩放，把样本映射到 0..255 并累加计数，超界截到 0 或 255。
- 如提供 `output`，写入所选 scale；返回 `slot*0x118 + 0xd8 + self` 处的一个值。
- 这是**候选的 256 桶直方图构造叶**，但还没有证明它就是旧报告 `BLOCK`/`ALIGNED`/`UNALIGNED` 的同一个上游，也没有还原其数据源、缩放语义或两个系列如何分离。
- 从只读原厂 DLL `Vibraimage_SDK/run/ViEngine.dll` 按 PE ImageBase `0x180000000` 和节表读取初始化常量：`0x1804a0344 = +FLT_MAX (0x7f7fffff)`，不是 NaN；`0x1804a0348 = -FLT_MAX (0xff7fffff)`；`0x1804a52f0 = 1e-4f (0x38d1b717)`；`0x1804a5348 = 255.0f (0x437f0000)`；`0x1804a532c = 10.0f (0x41200000)`；`0x1803a221c = 1.0f (0x3f800000)`。这些常量确认有效。
- 从固定 DLL 只读反汇编 `unified/procdt_histogram_asm.txt` 已消除歧义：峰值下限后取最小十进制 `d=10^k` 使 `roundf(float(d)*peak) != 0`；`scale = ceilf(float(d)*peak) / float(d)`。对每个非哨兵、非零样本（含负数/NaN），计算 `roundf(sample*255/scale)`（乘除分别是 binary32），再按 `cvttss2si` 转整数；超过 255 截到 255，负数或转换溢出（INT_MIN）落在 0；计数为 uint32 回绕。已确认调用为导入的 `roundf` 与 `ceilf`，依赖默认舍入模式。
- 新的便携纯函数 `vibra::portable::procdt_quantize_histogram`（`portable/include/vibra/procdt_histogram.hpp`、`portable/src/procdt_histogram.cpp`）实现该量化叶。独立 `validate_procdt_histogram` 自检通过；`portable/tools/compare_procdt_histogram_native.py` 在固定 SHA 的 DLL 上用调用方自备缓冲直接核验 63 组（含空、哨兵、NaN、正负无穷、极小值、舍入边界及确定性随机）**scale 位模式与全部 256 桶计数逐位一致**。原生比较器仅 Windows 可用；核心叶无系统专属依赖。该叶仍未接入实时/离线测量流，不能据此声称产出 `_histH.xml`。

`FUN_1803837c0`（`FUN_1803839d0` 的输入来源之一，见 `unified/procdt_stat_a.c`、`procdt_stat_b.c`）：

- `FUN_1803837c0` 对 `state+0x20` 指向的浮点数组做单遍求和（过滤 `+FLT_MAX` 哨兵），再以同一批样本按均值求平方差，返回总体标准差形式 `sqrt(sum((x-mean)^2)/n)`；空数组或无有效样本返回 0。它不同于已有便携实现的样本标准差，也尚未证明对应旧报告的哪一个 `S`。
- `FUN_1803839d0(self, state, value, slot)` 是定长环形缓冲更新：更新总和、有效计数和槽内下一位置，返回当前均值；替换旧元素时先移除旧值再求和。槽结构 `slot*0x118`、环长度来自配置。该函数目前可作为候选统计叶，不等于整个 `_M.xml` 的 M1/M2 已恢复。

## 后续实现门槛

1. 检查 `procdt_methods.c` 余下函数与 `procdt_stat_a/b.c`，确定最终 M/S/D 等分布统计计算及调用的入口。
2. 依据当前 DLL 样本的运行轨迹核对 `FUN_180383ae0` 的输入来源与 `_histH.xml` 的关系，先做独立 C++/测试向量，不拿原厂 XML 回填。
3. 只有与原厂真实运行输入关联并验证后，才接入默认分析链路、两条路线、页面和 HTTP API。当前真实 `_M.xml`/`_histH.xml` 产出仍为 0/2 类。
