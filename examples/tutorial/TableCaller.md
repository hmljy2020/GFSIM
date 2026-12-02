# TableCaller

由 SimModule 模板展开，无 queue 端口或 owned child，容量 0。构造接收 `const BankTable*`，数组由 TableBench 长期持有；逐个 BindModule 登记两个不同 bank，不取得所有权。连接在 Build 后固定。

前四拍动态选择索引 `(cycle-1)%2`，Query 自己负责的 field，通过 PURE static Increment 计算新值，再 Propose，随后再次 Query 验证同拍仍为旧值。field 是构造参数：caller_0 写 field 0，caller_1 写 field 1，即使两者选择同一个 bank，也不竞争同一 state 实例。

成功 proposal 才 MarkProgress 并增加独占诊断 updates_；propose 日志包含 bank/field/current/pending。报告自 Reset 起的 proposal 写入次数。第五拍及 disabled 模式不做更新，不制造进展。

Work 调用局部 helper 后执行 WorkChildren；Xfer 不提交或查询 bank，只有标准 helper。Reset 清零计数但不重绑数组。没有内部 queue 或额外 trace；DOT 为两个可能目标各输出一条 method 边，不记录动态索引。

tutorial_contract 比较每拍结果、Reset、终止、禁用刺激死锁和日志报告；第三课入口支持 0/1/2/4 worker，method 始终在 caller 的执行线程发生。
