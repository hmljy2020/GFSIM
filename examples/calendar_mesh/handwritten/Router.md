# Handwritten Router

基于 `templates/SimModule.h.in`、`SimModule.cpp.in`、`SimModule.md.in` 的叶模块。
一个类型实例化九次，无端口、队列、状态或子模块，对象容量为 0。

`PURE Accept(header, available, node, room) const` 是同步组合方法，只读取参数，
检查 opcode=1、当前节点 P 位、入口就绪和出口容量。Calendar 在 Work 中通过
`BindModule` 保存的 const 指针调用它；方法不访问队列，不写模块状态。
定义在头文件中允许普通 C++ 内联，不需要 LTO。

Build 调用标准构建助手。Work 统计调用次数，Xfer 为空，Reset 清零计数，
ReportStat 报告自 Reset 起的 Work 周期数。叶模块省略空 Work/Xfer 遍历，
与生成版一致。该模块不独立标记进展或终止，无额外 trace 事件。
共享测试覆盖九个实例、十条方法引用和整个网络的预约行为。
