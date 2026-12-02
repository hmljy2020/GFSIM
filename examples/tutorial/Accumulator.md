# Accumulator

由 SimModule 三份模板展开的第一课计算模块。输入和输出均为 `SimQueue<int>*`，借用 ScalarBench 的 requests/results；各 queue 恰好一个生产者和消费者。本模块没有 owned child/queue，容量为 0。

私有 `total_` 是初值 0 的 SimState<int>。Work 在输入非空、输出有空间时，用 PURE static Add 计算前缀和，按 Write 输出、Pop 输入、Write state 的次序提出修改；同拍读取 total 仍为旧值。阻塞时没有任何消费或状态写入，局部函数返回后仍执行 WorkChildren。

Xfer 提交 total，再执行标准 helper；Reset 恢复初值；ReportStat 报告自 Reset 以来的输入值累计和，单位为 value units，而非事务次数。每次成功事务 MarkProgress，日志 stage 为 accumulate，输出阻塞记录 blocked。完成与死锁由测试台负责：输入 1/2/3，输出 1/3/6，第 7 拍结束，正常阈值 8。

不自行创建 trace 事件；两条物理 queue 的默认标量快照由父层注册。并行时它是一个完整 child 任务；state 只由它提交。tutorial_contract 验证逐拍结果、背压、Reset、上下文、日志报告和禁用刺激时的死锁。
