# 0027: Calendar GFIR 功能级表达与热路径优化

## 测量依据

初版 Calendar mesh 每秒约 12 万个逻辑周期。CPU 采样显示热点位于成功断言创建和销毁的 `ostringstream`、locale 操作，尤其来自 24 条队列每拍的 Xfer；无状态叶子模块还反复调用空遍历 helper 和 GetSim。

## 决策

保持逐拍功能、24 条原生队列、不变量检查以及两阶段调度，进行以下修改：

1. `AssertStream` 只在失败时初始化诊断元数据并构造流。成功路径保留条件与 `<<` 操作数求值，失败的异常类型、源码位置、格式和 Release 检查均不变。
2. GFIR emitter 根据固定声明省略 Work/Xfer 对空 children/queues 的 helper 调用，保留生命周期方法及计数。progress 始终调用 MarkProgress，只在 Debug 级别构造日志。纯标量 const 方法标记为空宏 PURE，不增加 IR pass。
3. GFIR 模型只有一份无状态 Router 定义、九个实例，参数通过同步方法传入。Calendar 按预约调用 Evaluate，统一访问链路并完成汇总后的写入/消费；空闲节点不再调用 Evaluate/Commit/Readable 三个独立方法。一次有用传输周期只标记一次模型进展。
4. 队列 Xfer 对无 staged/visible 数据且无 pending pop 的情况直接刷新零占用并检查延迟元数据；保留 stall 语义。非空路径复用一次 occupancy 计算。队列仍每拍正常调用 Xfer，不引入活跃队列调度。

不引入模板参数、动态连接或新 dialect 操作。所有正常计算均由 GFIR 生成 C++，未手改生成的模型文件。

## 功能与拓扑

功能级 Calendar 绑定全部 24 条队列的生产和消费端，每条队列仍由 Mesh 拥有且端点唯一。逻辑 Router 是组合方法模块，节点编号、邻居关系和时隙留在 GFIR 的静态配置中。原生 DOT 展示执行结构中的 Calendar 自环队列及 Router 方法关系，逻辑边仍由 `link_a_b` 表达。此结构针对单线程功能仿真；没有保留逐 Router 分区的物理执行拓扑。

预约检查在写入和消费之前全部完成；一次违约仍取消全网当拍事务。21 位头部、在途占用、延迟、队列顺序、本地交付、时间饱和、故障锁存和 Reset 均保持不变。没有跳过周期、硬编码输出轨迹、缩减活动队列或关闭 runtime check。

## 验证与测量

保留固定正常/故障 oracle，用 `examples/calendar_mesh/compare.py` 对优化前后二进制进行 137 组输入对照：32 组交付位、96 组合法随机路由树、5 组错误 opcode、4 组缺失/失败预约。对照退出码、六列 CSV 和完整 native queue trace JSON。断言测试覆盖求值次数与诊断格式；队列测试检查空路径的预算刷新、stall、损坏元数据及 pending pop 拒绝；核心 CTest、GFIR 端到端和 Calendar CTest 覆盖其他行为。

最终对照在深度 4 和深度 1 两种模型各执行一次，共 274 组全部一致。

测速复用原驱动，包含 Reset、实际 Step、逐拍输出读取与检查。相同 Clang 22/GCC 14 工具链、-O2、CPU 15、单线程、预热后交错测 17／256 拍窗口，记录 7 次中位数。采样结果与正式速度分开；数字见 [性能记录](../../examples/calendar_mesh/results/README.md)。
