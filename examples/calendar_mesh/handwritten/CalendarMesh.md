# Handwritten CalendarMesh

基于 `templates/SimModule.h.in`、`SimModule.cpp.in`、`SimModule.md.in` 的父模块。
无边界端口。对象容量固定为 34：24 条有向队列、九个 Router 和一个 Calendar。
Prepare 是幂等的构建准备方法，供测试台在子模块 Build 前获取 Calendar 并注册
方法引用。Build 首先 Prepare，再 BuildInnerQueues 和 BuildChildren。

队列名为 link_a_b，顺序为源/目的字典序。所有队列由 AddInnerQueue 拥有，
延迟为 2，仅 1→4 为 3。编译时容量默认 4，可在 1..512 内选择。
Calendar 同时绑定各队列的输入/输出；物理 DOT 是 Calendar 的队列自环，
逻辑节点由队列名及 Topology.h 描述，与 GFIR 版相同。
Router 实例名为 routers[0]..routers[8]，没有 dummy 端口。

Work 统计周期再 WorkChildren；Xfer 调用 AdvanceInnerQueues 后 XferChildren。
Reset 清零计数、ResetInnerQueues 再 ResetChildren；ReportStat 报告自 Reset
起的 Work 周期数后 ReportChildren。Mesh 不独立标记进展或终止。
构建后固定拓扑，不在 Work/Xfer 中动态分配对象。

队列 trace 使用 uint32_t 默认格式，保留全部 24 条队列的逐拍 staged、visible
及 delay 信息；退出和 Reset 前由共享驱动关闭 trace。DOT 渲染及测试覆盖对象
数量、队列所有权、方法引用和复位后的完整重放。本例用于单线程功能仿真比较。
