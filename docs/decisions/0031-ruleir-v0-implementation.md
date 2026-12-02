# 0031：RuleIR 首版实现

状态：已实现。日期：2026-12-02。

## 实现范围

落实 [0030](0030-ruleir-guard-design.md) 的分层 guard/body 方案，优先打通
RuleIR → GFIR → C++11 仿真。只增加三个手写 MLIR operation 与一个直接 lowering，
复用现有 GFIR 结构、类型、调用、return、arith 和 scf.if，不增加另一套对象模型、
运行时调度器、通用 pass 管线或事务包装对象。

`ruleir.method` 和 `ruleir.rule` 沿用 GFIR 方法签名的解析方式；首项可包含
`ruleir.guard` region，以返回 i1 的 gfir.return 结束。guard 缺省为 true。
本地调用增加 `gfir.call @self::@Name(...)`，生成普通 this 成员调用。

method 生成 Name_guard 与 Name_body；rule 额外生成返回 fired 的 Name 入口。
guard 只调用直接子 method 的 guard，body 只调用直接子 method 的 body。
检查阶段提取条件所需的 SSA 值，通过带结果的 scf.if 保护队列读取和子 guard
调用。失败路径使用内部零值占位，并保持 fire=false；这些值不会进入执行体。
允许安全重读的 current state 和队首在 body 中重新读取，不引入持久化执行计划。

## 轻量检查的边界

按功能优先的首版要求，0030 中全系统资源证明的设想没有全部实现。保留方法
签名、guard 无副作用、调用环、生成名字冲突，以及调用路径上明显的重复写入、
重复消费和写后 Full 查询检查。不增加通用绑定别名求解、跨 rule 调度分析、
自动占用标记、锁或回滚。复杂别名、跨 rule 重复消费和并发冲突是模型约束，
不能把这一转换器描述为任意程序事务安全的证明器。

每条路径对同一物理队列最多一次写入和消费，多次只读观察允许；独立布尔 guard
不提供多写额度合并。动作 method 的业务返回值可用于执行体；用于后续 method
参数或分支条件时，首版要求改为 const 查询，不尝试对任意动作提取纯计算结果。
首版不支持 queue.read、一般循环、递归、rule 嵌套及 rule 的业务返回值。

## 验证与接入

独立工具工程增加一个 RuleIR 端到端 CTest，覆盖解析打印重读、GFIR 输出、
生成 C++11 编译和单线程仿真。流水线通过四层 guard 调用将 1/2/3 累加为 1/3/6，
有数据相关显式 guard、未选中的阻塞分支、带返回值的动作、满队列保持输入和
状态、Reset 重放、进展与死锁、完整 queue trace 和 DOT。附带两个 Cell 实例的
数组用例，验证动态索引、带参数 rule、分支结果及 state 更新。

原有 GFIR 端到端测试继续作为兼容性检查；运行库沿用根工程的 C++11 构建和
CTest。不为每个操作重复增加运行库测试。实际接口和运行命令见
[RuleIR API](../API/RuleIR.md)。
