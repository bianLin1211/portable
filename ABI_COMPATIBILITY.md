# API 与二进制接口边界

本库是自有可移植实现，不是原厂 `ViEngineExAPI.dll` 的二进制替换层，也不承诺稳定 C++ ABI。当前接口以 [API_SURFACE.md](API_SURFACE.md)、[C_API.md](C_API.md) 和公开头文件为准。

- **默认 C++ 接口**：只保留默认检测链路及经核验的基础函数。已退场的实验 F1X 配置、ROI、阈值缩放、任意系数、关闭局部对比及蓝红中心化入口不再公开。
- **Windows 共享库**：`abi/vibra_portable_v0_1.def` 是保留符号的显式导出清单；23 个版本化 `vibra_c_*` 导出由 C 头单独声明。清单不构成跨编译器或跨平台布局承诺。
- **布局诊断**：[tools/abi_layout_probe.cpp](tools/abi_layout_probe.cpp) 仅保留对齐、大小和字段偏移的诊断用途，不是安装验收或发布门禁。
- **历史材料**：旧机器快照、检查脚本和调用矩阵随实验接口退场，不再作为当前接口或验收依据。保留的 Windows 定向回归以本轮报告列出的目标和结果为准。

Linux 与国产化 Linux 的编译、运行和部署尚未验收。
